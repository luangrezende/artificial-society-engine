#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <execution>
#include <filesystem>
#include <format>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "inference/backend.hpp"
#include "inference/native_text.hpp"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "ggml-backend.h"
#include "llama.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

// llama_batch_init is marked deprecated but still exported; it is the batch path measured in PEND-004.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ase {

namespace {

// Every entry point used, resolved from the prebuilt DLLs at run time so the engine builds and runs without them.
#define ASE_LLAMA_FUNCTIONS(X)                                                                                    \
    X(llama_backend_init) X(llama_backend_free) X(llama_log_set) X(llama_model_default_params)                     \
    X(llama_context_default_params) X(llama_model_load_from_file) X(llama_model_free) X(llama_init_from_model)    \
    X(llama_free) X(llama_model_get_vocab) X(llama_vocab_n_tokens) X(llama_model_chat_template) X(llama_model_desc) \
    X(llama_get_memory) X(llama_memory_seq_rm) X(llama_batch_init) X(llama_batch_free) X(llama_decode)            \
    X(llama_get_logits_ith) X(llama_tokenize) X(llama_token_to_piece) X(llama_vocab_is_eog)                         \
    X(llama_sampler_chain_default_params) X(llama_sampler_chain_init) X(llama_sampler_chain_add)                   \
    X(llama_sampler_init_top_k) X(llama_sampler_init_temp) X(llama_sampler_init_dist) X(llama_sampler_init_grammar) \
    X(llama_sampler_apply) X(llama_sampler_accept) X(llama_sampler_free)

struct LlamaApi {
#define ASE_DECLARE(name) decltype(&::name) name = nullptr;
    ASE_LLAMA_FUNCTIONS(ASE_DECLARE)
#undef ASE_DECLARE
    decltype(&::ggml_backend_load_all_from_path) ggml_backend_load_all_from_path = nullptr;
};

#ifdef _WIN32
using LibHandle = HMODULE;
LibHandle open_lib(const std::filesystem::path& p) {
    return LoadLibraryExW(p.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}
void* symbol(LibHandle h, const char* name) { return reinterpret_cast<void*>(GetProcAddress(h, name)); }
constexpr const char* kLlamaLib = "llama.dll";
constexpr const char* kGgmlLib = "ggml.dll";
#else
using LibHandle = void*;
LibHandle open_lib(const std::filesystem::path& p) { return dlopen(p.c_str(), RTLD_NOW | RTLD_LOCAL); }
void* symbol(LibHandle h, const char* name) { return dlsym(h, name); }
constexpr const char* kLlamaLib = "libllama.so";
constexpr const char* kGgmlLib = "libggml.so";
#endif

LlamaApi open_api(const std::filesystem::path& dir) {
    if (!std::filesystem::exists(dir / kLlamaLib))
        throw std::runtime_error("native backend: no " + std::string(kLlamaLib) + " in " + dir.string() +
                                 " (inference.native_lib_dir)");
#ifdef _WIN32
    // The CUDA backend DLL and its runtime are loaded later by ggml from the same folder.
    SetDllDirectoryW(dir.c_str());
#endif
    LibHandle llama = open_lib(dir / kLlamaLib);
    LibHandle ggml = open_lib(dir / kGgmlLib);
    if (!llama || !ggml) throw std::runtime_error("native backend: cannot load llama.cpp libraries from " + dir.string());
    LlamaApi api;
    auto resolve = [&](LibHandle h, const char* name, auto& fn) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(symbol(h, name));
        if (!fn) throw std::runtime_error(std::string("native backend: missing symbol ") + name);
    };
#define ASE_RESOLVE(name) resolve(llama, #name, api.name);
    ASE_LLAMA_FUNCTIONS(ASE_RESOLVE)
#undef ASE_RESOLVE
    resolve(ggml, "ggml_backend_load_all_from_path", api.ggml_backend_load_all_from_path);
    api.llama_log_set([](ggml_log_level level, const char* text, void*) {
        if (level == GGML_LOG_LEVEL_ERROR) std::fputs(text, stderr);
    }, nullptr);
    api.ggml_backend_load_all_from_path(dir.string().c_str());
    api.llama_backend_init();
    return api;
}

// ggml keeps one process-wide device registry, so the libraries and their backends are loaded once per process.
const LlamaApi& load_api(const std::filesystem::path& dir) {
    static std::mutex mu;
    static std::optional<LlamaApi> api;
    static std::filesystem::path loaded_from;
    std::lock_guard lk(mu);
    if (!api) {
        api = open_api(dir);
        loaded_from = dir;
    } else if (loaded_from != dir) {
        throw std::runtime_error("native backend: llama.cpp is already loaded from " + loaded_from.string() +
                                 ", not " + dir.string());
    }
    return *api;
}

using Clock = std::chrono::steady_clock;

struct Pending {
    std::uint64_t id = 0;
    std::string prompt;
    std::string grammar;
    int max_tokens = 96;
    float temperature = 0.7f;
    Clock::time_point submitted;
    std::promise<CompletionResult> done;
};

struct Sequence {
    std::unique_ptr<Pending> job;
    std::vector<llama_token> prompt;
    std::size_t fed = 0;
    llama_pos pos = 0;
    int logit_index = -1;
    const float* logits = nullptr;
    llama_token next = -1;
    int generated = 0;
    std::string text;
    llama_sampler* grammar = nullptr;
    llama_sampler* full_chain = nullptr;
    llama_sampler* top_chain = nullptr;
    std::vector<llama_token_data> cand;
    Clock::time_point started;
    Clock::time_point first_token;
};

// One model and one context shared by every NativeBackend on the same model; all in-flight requests advance
// together in one llama_decode per step and are sampled in parallel, each under its own grammar.
class NativeEngine {
public:
    NativeEngine(const InferenceConfig& cfg)
        : api_(load_api(std::filesystem::absolute(cfg.native_lib_dir))), slots_(std::max(1, cfg.slots)),
          ctx_per_seq_(cfg.context_tokens), grammar_on_top_k_(cfg.native_grammar_top_k) {
        auto mp = api_.llama_model_default_params();
        mp.n_gpu_layers = 999;
        model_ = api_.llama_model_load_from_file(cfg.model.c_str(), mp);
        if (!model_) throw std::runtime_error("native backend: cannot load model " + cfg.model);
        try {
            open(cfg);
        } catch (...) {
            if (batch_.token) api_.llama_batch_free(batch_);
            if (ctx_) api_.llama_free(ctx_);
            api_.llama_model_free(model_);
            throw;
        }
    }

    ~NativeEngine() {
        {
            std::lock_guard lk(mu_);
            stopping_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        for (auto& s : seqs_) finish(s, "native backend stopped");
        for (auto& p : queue_) fail(*p, "native backend stopped");
        api_.llama_batch_free(batch_);
        api_.llama_free(ctx_);
        api_.llama_model_free(model_);
    }

    NativeEngine(const NativeEngine&) = delete;
    NativeEngine& operator=(const NativeEngine&) = delete;

    CompletionResult complete(const CompletionRequest& req, int timeout_ms) {
        CompletionResult r;
        r.id = req.id;
        auto p = std::make_unique<Pending>();
        p->id = req.id;
        p->prompt = render_chat(format_, req.system, req.prompt);
        try {
            auto g = json_schema_to_gbnf(req.schema);
            if (!g) {
                r.error = "schema: " + g.error();
                return r;
            }
            p->grammar = std::move(*g);
        } catch (const std::exception& e) {
            r.error = std::string("schema: ") + e.what();
            return r;
        }
        p->max_tokens = req.max_tokens;
        p->temperature = req.temperature;
        p->submitted = Clock::now();
        auto fut = p->done.get_future();
        {
            std::lock_guard lk(mu_);
            if (stopping_) {
                r.error = "native backend stopped";
                return r;
            }
            queue_.push_back(std::move(p));
        }
        cv_.notify_one();
        if (timeout_ms > 0 && fut.wait_for(std::chrono::milliseconds(timeout_ms)) == std::future_status::timeout) {
            r.error = "native backend: no answer within inference.timeout_ms";
            r.latency_ms = timeout_ms;
            return r;
        }
        return fut.get();
    }

    std::string describe() const { return desc_; }
    int slots() const { return slots_; }
    bool grammar_on_top_k() const { return grammar_on_top_k_; }

private:
    static constexpr int kBatch = 2048;
    static constexpr int kTopK = 40;

    void open(const InferenceConfig& cfg) {
        vocab_ = api_.llama_model_get_vocab(model_);
        n_vocab_ = api_.llama_vocab_n_tokens(vocab_);
        char desc[256] = {};
        api_.llama_model_desc(model_, desc, sizeof desc);
        desc_ = desc;

        if (cfg.native_chat_format == "auto") {
            const char* t = api_.llama_model_chat_template(model_, nullptr);
            auto f = detect_chat_format(t ? t : "");
            if (!f) throw std::runtime_error("native backend: " + f.error());
            format_ = *f;
        } else {
            auto f = parse_chat_format(cfg.native_chat_format);
            if (!f) throw std::invalid_argument(f.error());
            format_ = *f;
        }

        auto cp = api_.llama_context_default_params();
        cp.n_ctx = static_cast<std::uint32_t>(slots_ * ctx_per_seq_);
        cp.n_batch = kBatch;
        cp.n_ubatch = 512;
        cp.n_seq_max = static_cast<std::uint32_t>(slots_);
        cp.flash_attn_type = LLAMA_FLASH_ATTN_TYPE_ENABLED;
        cp.kv_unified = true;
        cp.no_perf = true;
        ctx_ = api_.llama_init_from_model(model_, cp);
        if (!ctx_) throw std::runtime_error("native backend: cannot create a context of " + std::to_string(cp.n_ctx) + " tokens");
        mem_ = api_.llama_get_memory(ctx_);
        batch_ = api_.llama_batch_init(kBatch + slots_, 0, 1);
        seqs_.resize(static_cast<std::size_t>(slots_));
        for (auto& s : seqs_) s.cand.resize(static_cast<std::size_t>(n_vocab_));
        worker_ = std::thread([this] { loop(); });
    }

    void fail(Pending& p, const std::string& why) {
        CompletionResult r;
        r.id = p.id;
        r.error = why;
        r.latency_ms = std::chrono::duration<double, std::milli>(Clock::now() - p.submitted).count();
        p.done.set_value(std::move(r));
    }

    void release_samplers(Sequence& s) {
        for (auto* sm : {s.grammar, s.full_chain, s.top_chain})
            if (sm) api_.llama_sampler_free(sm);
        s.grammar = s.full_chain = s.top_chain = nullptr;
    }

    void finish(Sequence& s, const std::string& error = {}) {
        if (!s.job) return;
        auto& p = *s.job;
        const auto now = Clock::now();
        CompletionResult r;
        r.id = p.id;
        r.ok = error.empty();
        r.error = error;
        r.text = std::move(s.text);
        r.prompt_tokens = static_cast<int>(s.prompt.size());
        r.gen_tokens = s.generated;
        r.latency_ms = std::chrono::duration<double, std::milli>(now - p.submitted).count();
        if (s.first_token != Clock::time_point{}) {
            r.prompt_ms = std::chrono::duration<double, std::milli>(s.first_token - s.started).count();
            r.gen_ms = std::chrono::duration<double, std::milli>(now - s.first_token).count();
        }
        p.done.set_value(std::move(r));
        release_samplers(s);
        s.job.reset();
        s.next = -1;
    }

    // Returns false when the request cannot start (it is answered with an error).
    bool start(Sequence& s, std::unique_ptr<Pending> p) {
        const auto seq = static_cast<llama_seq_id>(&s - seqs_.data());
        s.prompt.assign(p->prompt.size() + 16, 0);
        const int n = api_.llama_tokenize(vocab_, p->prompt.data(), static_cast<std::int32_t>(p->prompt.size()),
                                          s.prompt.data(), static_cast<std::int32_t>(s.prompt.size()), true, true);
        if (n <= 0 || n + p->max_tokens > ctx_per_seq_) {
            fail(*p, "prompt of " + std::to_string(n) + " tokens does not fit inference.context_tokens");
            return false;
        }
        s.prompt.resize(static_cast<std::size_t>(n));
        if (!p->grammar.empty()) {
            s.grammar = api_.llama_sampler_init_grammar(vocab_, p->grammar.c_str(), "root");
            if (!s.grammar) {
                fail(*p, "grammar rejected by llama.cpp");
                return false;
            }
        }
        const auto sp = api_.llama_sampler_chain_default_params();
        const auto seed = static_cast<std::uint32_t>(p->id * 2654435761u);
        s.full_chain = api_.llama_sampler_chain_init(sp);
        api_.llama_sampler_chain_add(s.full_chain, api_.llama_sampler_init_top_k(kTopK));
        api_.llama_sampler_chain_add(s.full_chain, api_.llama_sampler_init_temp(p->temperature));
        api_.llama_sampler_chain_add(s.full_chain, api_.llama_sampler_init_dist(seed));
        s.top_chain = api_.llama_sampler_chain_init(sp);
        api_.llama_sampler_chain_add(s.top_chain, api_.llama_sampler_init_temp(p->temperature));
        api_.llama_sampler_chain_add(s.top_chain, api_.llama_sampler_init_dist(seed ^ 0x9E3779B9u));
        api_.llama_memory_seq_rm(mem_, seq, -1, -1);
        s.fed = 0;
        s.pos = 0;
        s.next = -1;
        s.generated = 0;
        s.text.clear();
        s.started = Clock::now();
        s.first_token = {};
        s.job = std::move(p);
        return true;
    }

    llama_token_data_array fill(Sequence& s, const float* logits) {
        for (int t = 0; t < n_vocab_; ++t) s.cand[static_cast<std::size_t>(t)] = {t, logits[t], 0.0f};
        return {s.cand.data(), s.cand.size(), -1, false};
    }

    // With grammar_on_top_k the grammar first sees only the 40 most likely tokens and the whole vocabulary only
    // when none of them is allowed: output stays grammar-valid, the choice is limited to the raw top 40.
    void sample(Sequence& s) {
        const float* logits = s.logits;
        llama_token tok = -1;
        if (s.grammar && grammar_on_top_k_) {
            auto worse = [](const llama_token_data& a, const llama_token_data& b) { return a.logit > b.logit; };
            auto end = s.cand.begin();
            for (int t = 0; t < n_vocab_; ++t) {
                if (end - s.cand.begin() < kTopK) {
                    *end++ = {t, logits[t], 0.0f};
                    std::push_heap(s.cand.begin(), end, worse);
                } else if (logits[t] > s.cand.front().logit) {
                    std::pop_heap(s.cand.begin(), end, worse);
                    *(end - 1) = {t, logits[t], 0.0f};
                    std::push_heap(s.cand.begin(), end, worse);
                }
            }
            llama_token_data_array top{s.cand.data(), static_cast<std::size_t>(kTopK), -1, false};
            api_.llama_sampler_apply(s.grammar, &top);
            if (std::any_of(s.cand.begin(), s.cand.begin() + kTopK, [](const llama_token_data& d) { return d.logit != -INFINITY; })) {
                api_.llama_sampler_apply(s.top_chain, &top);
                tok = top.data[top.selected].id;
            }
        }
        if (tok < 0) {
            auto all = fill(s, logits);
            if (s.grammar) api_.llama_sampler_apply(s.grammar, &all);
            api_.llama_sampler_apply(s.full_chain, &all);
            tok = all.data[all.selected].id;
        }
        if (s.grammar) api_.llama_sampler_accept(s.grammar, tok);
        s.next = tok;
    }

    void loop() {
        std::vector<Sequence*> to_sample;
        for (;;) {
            {
                std::unique_lock lk(mu_);
                const bool busy = std::any_of(seqs_.begin(), seqs_.end(), [](const Sequence& s) { return s.job != nullptr; });
                if (!busy) cv_.wait(lk, [&] { return stopping_ || !queue_.empty(); });
                if (stopping_) return;
                for (auto& s : seqs_) {
                    while (!s.job && !queue_.empty()) {
                        auto p = std::move(queue_.front());
                        queue_.pop_front();
                        start(s, std::move(p));
                    }
                }
            }

            batch_.n_tokens = 0;
            auto add = [&](llama_token t, llama_pos pos, llama_seq_id seq, bool logits) {
                const int i = batch_.n_tokens++;
                batch_.token[i] = t;
                batch_.pos[i] = pos;
                batch_.n_seq_id[i] = 1;
                batch_.seq_id[i][0] = seq;
                batch_.logits[i] = logits ? 1 : 0;
                return i;
            };
            to_sample.clear();
            for (auto& s : seqs_) {
                s.logit_index = -1;
                if (!s.job || s.next < 0) continue;
                s.logit_index = add(s.next, s.pos++, static_cast<llama_seq_id>(&s - seqs_.data()), true);
                to_sample.push_back(&s);
            }
            for (auto& s : seqs_) {
                if (!s.job || s.fed >= s.prompt.size()) continue;
                while (s.fed < s.prompt.size() && batch_.n_tokens < kBatch) {
                    const bool last = s.fed + 1 == s.prompt.size();
                    const int i = add(s.prompt[s.fed++], s.pos++, static_cast<llama_seq_id>(&s - seqs_.data()), last);
                    if (last) {
                        s.logit_index = i;
                        to_sample.push_back(&s);
                    }
                }
            }
            if (batch_.n_tokens == 0) continue;
            if (api_.llama_decode(ctx_, batch_) != 0) {
                for (auto& s : seqs_) finish(s, "llama_decode failed");
                continue;
            }
            // llama_get_logits_ith synchronizes and may reorder outputs inside the context: one thread only.
            std::erase_if(to_sample, [&](Sequence* s) {
                s->logits = api_.llama_get_logits_ith(ctx_, s->logit_index);
                if (s->logits) return false;
                finish(*s, "llama.cpp returned no logits");
                return true;
            });
            std::for_each(std::execution::par, to_sample.begin(), to_sample.end(), [&](Sequence* s) { sample(*s); });

            const auto now = Clock::now();
            for (Sequence* s : to_sample) {
                if (s->first_token == Clock::time_point{}) s->first_token = now;
                const bool eog = api_.llama_vocab_is_eog(vocab_, s->next);
                if (!eog) {
                    char buf[256];
                    const int n = api_.llama_token_to_piece(vocab_, s->next, buf, sizeof buf, 0, false);
                    if (n > 0) s->text.append(buf, static_cast<std::size_t>(n));
                    ++s->generated;
                }
                if (eog || s->generated >= s->job->max_tokens) finish(*s);
            }
        }
    }

    LlamaApi api_;
    int slots_;
    int ctx_per_seq_;
    bool grammar_on_top_k_ = true;
    llama_model* model_ = nullptr;
    llama_context* ctx_ = nullptr;
    const llama_vocab* vocab_ = nullptr;
    llama_memory_t mem_ = nullptr;
    llama_batch batch_{};
    int n_vocab_ = 0;
    ChatFormat format_ = ChatFormat::ChatMlNoThink;
    std::string desc_;
    std::vector<Sequence> seqs_;

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::unique_ptr<Pending>> queue_;
    bool stopping_ = false;
    std::thread worker_;
};

std::shared_ptr<NativeEngine> shared_engine(const InferenceConfig& cfg) {
    static std::mutex mu;
    static std::map<std::string, std::weak_ptr<NativeEngine>> engines;
    std::lock_guard lk(mu);
    // Settings that shape the engine are part of the key, so a changed config never reuses an engine built otherwise.
    const auto key = std::format("{}|{}|{}|{}|{}|{}", std::filesystem::absolute(cfg.model).string(),
                                 std::filesystem::absolute(cfg.native_lib_dir).string(), cfg.slots, cfg.context_tokens,
                                 cfg.native_chat_format, cfg.native_grammar_top_k);
    auto& slot = engines[key];
    if (auto e = slot.lock()) return e;
    auto e = std::make_shared<NativeEngine>(cfg);
    slot = e;
    return e;
}

class NativeBackend final : public IInferenceBackend {
public:
    explicit NativeBackend(const InferenceConfig& cfg) : cfg_(cfg) {
        try {
            engine_ = shared_engine(cfg_);
        } catch (const std::exception& e) {
            error_ = e.what();
        }
    }

    CompletionResult complete(const CompletionRequest& req) override {
        if (!engine_) {
            CompletionResult r;
            r.id = req.id;
            r.error = error_;
            return r;
        }
        return engine_->complete(req, cfg_.timeout_ms);
    }

    bool health_check(std::string& error) override {
        if (engine_) return true;
        error = error_;
        return false;
    }

    std::string describe() const override { return "native " + cfg_.model + (engine_ ? " (" + engine_->describe() + ")" : ""); }

    nlohmann::ordered_json model_info() override {
        nlohmann::ordered_json info = {{"backend", "native"}, {"model", cfg_.model}, {"llama_cpp", "b12977"}};
        std::error_code ec;
        if (auto size = std::filesystem::file_size(cfg_.model, ec); !ec) info["size_bytes"] = size;
        if (engine_) {
            info["desc"] = engine_->describe();
            info["sequences"] = engine_->slots();
            info["grammar_on_top_k"] = engine_->grammar_on_top_k();
        }
        return info;
    }

private:
    InferenceConfig cfg_;
    std::shared_ptr<NativeEngine> engine_;
    std::string error_;
};

}  // namespace

std::unique_ptr<IInferenceBackend> make_native_backend(const InferenceConfig& cfg) {
    return std::make_unique<NativeBackend>(cfg);
}

}  // namespace ase

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
