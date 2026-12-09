// Native llama.cpp decision throughput: N sequences share one llama_decode per step, each sampled under its own
// grammar. Reads compare.py's jobs .bin, writes a JSON result for `compare.py score`.
#include "llama.h"
#include "ggml-backend.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <execution>
#include <fstream>
#include <numeric>
#include <string>
#include <vector>

namespace {

struct Job {
    std::string prompt;
    std::string grammar;
};

std::vector<Job> read_jobs(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<Job> jobs;
    auto read_block = [&](std::string& out) {
        std::string len;
        if (!std::getline(in, len)) return false;
        out.resize(std::stoul(len));
        in.read(out.data(), static_cast<std::streamsize>(out.size()));
        return static_cast<bool>(in);
    };
    for (Job j; read_block(j.prompt) && read_block(j.grammar);) jobs.push_back(std::move(j));
    return jobs;
}

std::string json_escape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c == '\n') o += "\\n";
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += static_cast<char>(c);
    }
    return o;
}

struct Slot {
    int job = -1;
    std::vector<llama_token> prompt;
    std::size_t fed = 0;
    llama_pos pos = 0;
    int logit_index = -1;
    llama_token next = -1;
    int generated = 0;
    std::string text;
    llama_sampler* chain = nullptr;
    llama_sampler* tail = nullptr;
    llama_sampler* grammar = nullptr;
    std::vector<llama_token_data> cand;
};

struct Result {
    std::string text;
    int gen = 0;
    int prompt = 0;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: native_bench <model.gguf> <jobs.bin> <slots> <out.json> [parallel_sampling 0|1] [grammar_on_top_k 0|1]\n");
        return 2;
    }
    const char* model_path = argv[1];
    const auto jobs = read_jobs(argv[2]);
    const int n_slots = std::atoi(argv[3]);
    if (jobs.empty() || n_slots < 1) { std::fprintf(stderr, "no jobs in %s or no slots\n", argv[2]); return 2; }
    const bool parallel = argc > 5 && std::atoi(argv[5]) != 0;
    const bool grammar_on_top_k = argc > 6 && std::atoi(argv[6]) != 0;
    constexpr int kTopK = 40;
    constexpr int kMaxGen = 96;
    constexpr int kCtxPerSlot = 2048;
    constexpr int kBatch = 2048;

    llama_log_set([](ggml_log_level level, const char* text, void*) { if (level >= GGML_LOG_LEVEL_WARN) std::fputs(text, stderr); }, nullptr);
    ggml_backend_load_all();
    llama_backend_init();
    auto mp = llama_model_default_params();
    mp.n_gpu_layers = 999;
    llama_model* model = llama_model_load_from_file(model_path, mp);
    if (!model) { std::fprintf(stderr, "model load failed\n"); return 1; }
    const llama_vocab* vocab = llama_model_get_vocab(model);
    const int n_vocab = llama_vocab_n_tokens(vocab);

    auto cp = llama_context_default_params();
    cp.n_ctx = static_cast<uint32_t>(n_slots * kCtxPerSlot);
    cp.n_batch = kBatch;
    cp.n_ubatch = 512;
    cp.n_seq_max = static_cast<uint32_t>(n_slots);
    cp.flash_attn_type = LLAMA_FLASH_ATTN_TYPE_ENABLED;
    cp.kv_unified = true;
    cp.no_perf = true;
    llama_context* ctx = llama_init_from_model(model, cp);
    if (!ctx) { std::fprintf(stderr, "context init failed\n"); return 1; }
    llama_memory_t mem = llama_get_memory(ctx);

    std::vector<Slot> slots(static_cast<std::size_t>(n_slots));
    std::vector<Result> results(jobs.size());
    llama_batch batch = llama_batch_init(kBatch + n_slots, 0, 1);

    auto start_job = [&](Slot& s, int j) {
        s.job = j;
        s.prompt.assign(jobs[static_cast<std::size_t>(j)].prompt.size() + 16, 0);
        const int n = llama_tokenize(vocab, jobs[j].prompt.data(), static_cast<int32_t>(jobs[j].prompt.size()),
                                     s.prompt.data(), static_cast<int32_t>(s.prompt.size()), true, true);
        s.prompt.resize(static_cast<std::size_t>(std::max(0, n)));
        s.fed = 0;
        s.pos = 0;
        s.next = -1;
        s.generated = 0;
        s.text.clear();
        llama_memory_seq_rm(mem, static_cast<llama_seq_id>(&s - slots.data()), -1, -1);
        auto sp = llama_sampler_chain_default_params();
        s.chain = llama_sampler_chain_init(sp);
        llama_sampler_chain_add(s.chain, llama_sampler_init_top_k(40));
        llama_sampler_chain_add(s.chain, llama_sampler_init_temp(0.7f));
        llama_sampler_chain_add(s.chain, llama_sampler_init_dist(static_cast<uint32_t>(1000 + j)));
        s.tail = llama_sampler_chain_init(sp);
        llama_sampler_chain_add(s.tail, llama_sampler_init_temp(0.7f));
        llama_sampler_chain_add(s.tail, llama_sampler_init_dist(static_cast<uint32_t>(2000 + j)));
        s.grammar = llama_sampler_init_grammar(vocab, jobs[j].grammar.c_str(), "root");
        if (!s.grammar) { std::fprintf(stderr, "grammar %d failed to parse\n", j); std::exit(1); }
        s.cand.resize(static_cast<std::size_t>(n_vocab));
    };

    // Sample from the plain chain first and fall back to the grammar over the whole vocabulary only when the
    // grammar rejects the token, the same order llama.cpp's common sampler uses.
    auto sample = [&](Slot& s) {
        const float* logits = llama_get_logits_ith(ctx, s.logit_index);
        auto fill = [&] {
            for (int t = 0; t < n_vocab; ++t) s.cand[static_cast<std::size_t>(t)] = {t, logits[t], 0.0f};
            return llama_token_data_array{s.cand.data(), s.cand.size(), -1, false};
        };
        // grammar_on_top_k: the grammar filters only the 40 most likely tokens and sees the whole vocabulary only
        // when none of them is allowed; output stays grammar-valid, the choice is limited to the raw top 40.
        if (grammar_on_top_k) {
            auto worse = [](const llama_token_data& a, const llama_token_data& b) { return a.logit > b.logit; };
            auto heap_end = s.cand.begin();
            for (int t = 0; t < n_vocab; ++t) {
                if (heap_end - s.cand.begin() < kTopK) {
                    *heap_end++ = {t, logits[t], 0.0f};
                    std::push_heap(s.cand.begin(), heap_end, worse);
                } else if (logits[t] > s.cand.front().logit) {
                    std::pop_heap(s.cand.begin(), heap_end, worse);
                    *(heap_end - 1) = {t, logits[t], 0.0f};
                    std::push_heap(s.cand.begin(), heap_end, worse);
                }
            }
            llama_token_data_array top{s.cand.data(), static_cast<std::size_t>(kTopK), -1, false};
            llama_sampler_apply(s.grammar, &top);
            llama_token tok;
            if (std::any_of(s.cand.begin(), s.cand.begin() + kTopK,
                            [](const llama_token_data& d) { return d.logit != -INFINITY; })) {
                llama_sampler_apply(s.tail, &top);
                tok = top.data[top.selected].id;
            } else {
                auto all = fill();
                llama_sampler_apply(s.grammar, &all);
                llama_sampler_apply(s.chain, &all);
                tok = all.data[all.selected].id;
            }
            llama_sampler_accept(s.grammar, tok);
            s.next = tok;
            return;
        }
        auto cur = fill();
        llama_sampler_apply(s.chain, &cur);
        llama_token tok = cur.data[cur.selected].id;
        llama_token_data single{tok, 1.0f, 0.0f};
        llama_token_data_array check{&single, 1, -1, false};
        llama_sampler_apply(s.grammar, &check);
        if (check.data[0].logit == -INFINITY) {
            cur = fill();
            llama_sampler_apply(s.grammar, &cur);
            llama_sampler_apply(s.chain, &cur);
            tok = cur.data[cur.selected].id;
        }
        llama_sampler_accept(s.grammar, tok);
        llama_sampler_accept(s.chain, tok);
        s.next = tok;
    };

    int next_job = 0;
    const int total = static_cast<int>(jobs.size());
    int done = 0;
    long long steps = 0;
    double decode_ms = 0.0;
    double sample_ms = 0.0;
    using clock = std::chrono::steady_clock;
    // Job 0 is the warm-up and runs alone before the clock starts.
    start_job(slots[0], next_job++);
    auto t0 = clock::now();
    bool warm = true;

    while (done < total) {
        if (!warm)
            for (auto& s : slots)
                if (s.job < 0 && next_job < total) start_job(s, next_job++);

        batch.n_tokens = 0;
        auto add = [&](llama_token t, llama_pos p, llama_seq_id seq, bool want) {
            const int i = batch.n_tokens++;
            batch.token[i] = t;
            batch.pos[i] = p;
            batch.n_seq_id[i] = 1;
            batch.seq_id[i][0] = seq;
            batch.logits[i] = want ? 1 : 0;
            return i;
        };
        std::vector<Slot*> to_sample;
        for (auto& s : slots) {
            s.logit_index = -1;
            if (s.job < 0 || s.next < 0) continue;
            s.logit_index = add(s.next, s.pos++, static_cast<llama_seq_id>(&s - slots.data()), true);
            to_sample.push_back(&s);
        }
        for (auto& s : slots) {
            if (s.job < 0 || s.fed >= s.prompt.size()) continue;
            while (s.fed < s.prompt.size() && batch.n_tokens < kBatch) {
                const bool last = s.fed + 1 == s.prompt.size();
                const int i = add(s.prompt[s.fed++], s.pos++, static_cast<llama_seq_id>(&s - slots.data()), last);
                if (last) { s.logit_index = i; to_sample.push_back(&s); }
            }
        }
        if (batch.n_tokens == 0) break;
        auto d0 = clock::now();
        if (llama_decode(ctx, batch) != 0) { std::fprintf(stderr, "decode failed\n"); return 1; }
        auto d1 = clock::now();
        if (parallel)
            std::for_each(std::execution::par, to_sample.begin(), to_sample.end(), [&](Slot* s) { sample(*s); });
        else
            for (Slot* s : to_sample) sample(*s);
        auto d2 = clock::now();
        decode_ms += std::chrono::duration<double, std::milli>(d1 - d0).count();
        sample_ms += std::chrono::duration<double, std::milli>(d2 - d1).count();
        ++steps;

        for (Slot* s : to_sample) {
            const bool eog = llama_vocab_is_eog(vocab, s->next);
            if (!eog) {
                char buf[256];
                const int n = llama_token_to_piece(vocab, s->next, buf, sizeof buf, 0, false);
                if (n > 0) s->text.append(buf, static_cast<std::size_t>(n));
                ++s->generated;
            }
            if (eog || s->generated >= kMaxGen) {
                auto& r = results[static_cast<std::size_t>(s->job)];
                r.text = s->text;
                r.gen = s->generated;
                r.prompt = static_cast<int>(s->prompt.size());
                llama_sampler_free(s->chain);
                llama_sampler_free(s->tail);
                llama_sampler_free(s->grammar);
                s->job = -1;
                s->next = -1;
                ++done;
                if (warm) {
                    warm = false;
                    t0 = clock::now();
                    steps = 0;
                    decode_ms = sample_ms = 0.0;
                }
            }
        }
    }
    const double wall = std::chrono::duration<double>(clock::now() - t0).count();

    std::ofstream out(argv[4], std::ios::binary);
    out << "{\"slots\": " << n_slots << ", \"parallel_sampling\": " << (parallel ? "true" : "false")
        << ", \"grammar_on_top_k\": " << (grammar_on_top_k ? "true" : "false") << ", \"wall_s\": " << wall << ", \"steps\": " << steps << ", \"decode_ms\": " << decode_ms
        << ", \"sample_ms\": " << sample_ms << ", \"results\": [";
    for (std::size_t i = 0; i < results.size(); ++i)
        out << (i ? ", " : "") << "{\"i\": " << i << ", \"gen\": " << results[i].gen << ", \"prompt\": "
            << results[i].prompt << ", \"text\": \"" << json_escape(results[i].text) << "\"}";
    out << "]}\n";
    std::printf("slots=%d parallel=%d wall=%.2fs steps=%lld decode=%.0fms sample=%.0fms\n", n_slots, parallel ? 1 : 0,
                wall, steps, decode_ms, sample_ms);

    llama_batch_free(batch);
    llama_free(ctx);
    llama_model_free(model);
    llama_backend_free();
    return 0;
}
