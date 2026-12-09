#include <chrono>
#include <regex>
#include <stdexcept>

#include <httplib.h>

#include "inference/backend.hpp"

namespace ase {

namespace {

struct Endpoint {
    std::string scheme_host_port;
};

Endpoint parse_url(const std::string& url) {
    static const std::regex re(R"(^(https?://[^/]+)/?.*$)");
    std::smatch m;
    if (!std::regex_match(url, m, re)) throw std::invalid_argument("bad inference url: " + url);
    if (m[1].str().rfind("https", 0) == 0) throw std::invalid_argument("only local http endpoints are supported");
    return {m[1].str()};
}

// Speaks to Ollama (/api/chat) or llama.cpp server (/v1/chat/completions); both run llama.cpp-family kernels locally.
class HttpBackend final : public IInferenceBackend {
public:
    explicit HttpBackend(InferenceConfig cfg) : cfg_(std::move(cfg)), ep_(parse_url(cfg_.url)) {
        if (cfg_.backend != "ollama" && cfg_.backend != "llama-server")
            throw std::invalid_argument("inference.backend must be ollama, llama-server or mock");
    }

    CompletionResult complete(const CompletionRequest& req) override {
        thread_local std::unique_ptr<httplib::Client> client;
        thread_local std::string client_host;
        if (!client || client_host != ep_.scheme_host_port) {
            client = std::make_unique<httplib::Client>(ep_.scheme_host_port);
            client_host = ep_.scheme_host_port;
            auto t = std::chrono::milliseconds(cfg_.timeout_ms);
            client->set_connection_timeout(std::chrono::seconds(5));
            client->set_read_timeout(t);
            client->set_write_timeout(t);
            client->set_keep_alive(true);
        }
        CompletionResult r;
        r.id = req.id;
        auto t0 = std::chrono::steady_clock::now();
        const bool ollama = cfg_.backend == "ollama";
        nlohmann::ordered_json body = ollama ? ollama_body(req) : llama_body(req);
        auto res = client->Post(ollama ? "/api/chat" : "/v1/chat/completions", body.dump(), "application/json");
        r.latency_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (!res) {
            r.error = "transport: " + httplib::to_string(res.error());
            client.reset();
            return r;
        }
        if (res->status != 200) {
            r.error = "http " + std::to_string(res->status) + ": " + res->body.substr(0, 200);
            return r;
        }
        try {
            auto j = nlohmann::ordered_json::parse(res->body);
            if (ollama) {
                r.text = j.at("message").at("content").get<std::string>();
                r.prompt_tokens = j.value("prompt_eval_count", 0);
                r.gen_tokens = j.value("eval_count", 0);
                r.prompt_ms = j.value("prompt_eval_duration", 0.0) / 1e6;
                r.gen_ms = j.value("eval_duration", 0.0) / 1e6;
            } else {
                r.text = j.at("choices").at(0).at("message").at("content").get<std::string>();
                if (auto u = j.find("usage"); u != j.end()) {
                    r.prompt_tokens = u->value("prompt_tokens", 0);
                    r.gen_tokens = u->value("completion_tokens", 0);
                }
                if (auto t = j.find("timings"); t != j.end()) {
                    r.prompt_ms = t->value("prompt_ms", 0.0);
                    r.gen_ms = t->value("predicted_ms", 0.0);
                }
            }
            r.ok = true;
        } catch (const std::exception& e) {
            r.error = std::string("bad response: ") + e.what();
        }
        return r;
    }

    bool health_check(std::string& error) override {
        httplib::Client c(ep_.scheme_host_port);
        c.set_connection_timeout(std::chrono::seconds(3));
        auto res = c.Get(cfg_.backend == "ollama" ? "/api/version" : "/health");
        if (!res) { error = "cannot reach " + cfg_.url; return false; }
        if (res->status != 200) { error = "health status " + std::to_string(res->status); return false; }
        return true;
    }

    std::string describe() const override { return cfg_.backend + " " + cfg_.model + " @ " + cfg_.url; }

    nlohmann::ordered_json model_info() override {
        nlohmann::ordered_json info = {{"backend", cfg_.backend}, {"model", cfg_.model}, {"url", cfg_.url}};
        httplib::Client c(ep_.scheme_host_port);
        c.set_connection_timeout(std::chrono::seconds(3));
        c.set_read_timeout(std::chrono::seconds(10));
        auto res = c.Get(cfg_.backend == "ollama" ? "/api/tags" : "/v1/models");
        if (!res || res->status != 200) return info;
        auto j = nlohmann::ordered_json::parse(res->body, nullptr, false);
        if (j.is_discarded()) return info;
        if (cfg_.backend == "ollama") {
            for (const auto& m : j.value("models", nlohmann::ordered_json::array()))
                if (m.value("name", "") == cfg_.model || m.value("model", "") == cfg_.model) {
                    info["digest"] = m.value("digest", "");
                    info["size_bytes"] = m.value("size", std::int64_t{0});
                    if (m.contains("details")) info["details"] = m["details"];
                }
        } else {
            info["served"] = j.value("data", nlohmann::ordered_json::array());
        }
        return info;
    }

private:
    nlohmann::ordered_json messages(const CompletionRequest& req) const {
        return nlohmann::ordered_json::array({{{"role", "system"}, {"content", req.system}}, {{"role", "user"}, {"content", req.prompt}}});
    }

    nlohmann::ordered_json ollama_body(const CompletionRequest& req) const {
        nlohmann::ordered_json b = {
            {"model", cfg_.model},
            {"stream", false},
            {"think", false},
            {"keep_alive", cfg_.keep_alive},
            {"messages", messages(req)},
            {"options", {{"temperature", req.temperature}, {"num_predict", req.max_tokens}, {"num_ctx", cfg_.context_tokens}}},
        };
        if (!req.schema.is_null()) b["format"] = req.schema;
        return b;
    }

    nlohmann::ordered_json llama_body(const CompletionRequest& req) const {
        nlohmann::ordered_json b = {
            {"model", cfg_.model},
            {"messages", messages(req)},
            {"temperature", req.temperature},
            {"max_tokens", req.max_tokens},
            {"cache_prompt", true},
            {"chat_template_kwargs", {{"enable_thinking", false}}},
        };
        if (!req.schema.is_null())
            b["response_format"] = {{"type", "json_schema"}, {"json_schema", {{"name", "decision"}, {"schema", req.schema}}}};
        return b;
    }

    InferenceConfig cfg_;
    Endpoint ep_;
};

}  // namespace

std::unique_ptr<IInferenceBackend> make_http_backend(const InferenceConfig& cfg) {
    return std::make_unique<HttpBackend>(cfg);
}

std::unique_ptr<IInferenceBackend> make_backend(const InferenceConfig& cfg) {
    if (cfg.backend == "mock") return make_mock_backend({});
    if (cfg.backend == "native") return make_native_backend(cfg);
    return make_http_backend(cfg);
}

}  // namespace ase
