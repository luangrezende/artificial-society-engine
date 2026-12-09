#include <chrono>
#include <mutex>
#include <thread>

#include "core/rng.hpp"
#include "inference/backend.hpp"

namespace ase {

namespace {

// Fills a schema with seeded choices: exercises parsing, validation and scheduling without a model.
class MockBackend final : public IInferenceBackend {
public:
    explicit MockBackend(MockBehavior b) : b_(b), rng_(b.seed) {}

    CompletionResult complete(const CompletionRequest& req) override {
        if (b_.latency_ms > 0) std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(b_.latency_ms));
        CompletionResult r;
        r.id = req.id;
        r.latency_ms = b_.latency_ms;
        std::uint64_t pick;
        float fail_roll, invalid_roll;
        {
            std::lock_guard lk(mu_);
            pick = rng_.next_u32();
            fail_roll = rng_.unit();
            invalid_roll = rng_.unit();
        }
        if (fail_roll < b_.failure_rate) { r.error = "mock transport failure"; return r; }
        r.ok = true;
        r.prompt_tokens = static_cast<int>(req.prompt.size() / 4);
        if (invalid_roll < b_.invalid_rate) { r.text = "{\"action\": "; r.gen_tokens = 3; return r; }
        r.text = fill(req.schema, pick).dump();
        r.gen_tokens = static_cast<int>(r.text.size() / 4);
        return r;
    }

    bool health_check(std::string&) override { return true; }
    std::string describe() const override { return "mock (no model)"; }

private:
    static nlohmann::ordered_json fill(const nlohmann::ordered_json& schema, std::uint64_t pick) {
        if (schema.is_null()) return {{"action", "idle"}, {"reason", "mock"}};
        if (schema.contains("anyOf")) {
            const auto& vs = schema["anyOf"];
            return fill(vs[pick % vs.size()], pick / 7);
        }
        if (schema.contains("const")) return schema["const"];
        if (schema.contains("enum")) return schema["enum"][pick % schema["enum"].size()];
        std::string type = schema.value("type", "");
        if (type == "object") {
            nlohmann::ordered_json o = nlohmann::ordered_json::object();
            for (auto& [k, v] : schema["properties"].items()) o[k] = fill(v, pick * 31 + k.size());
            return o;
        }
        if (type == "integer") return schema.value("minimum", 1);
        if (type == "string") return "mock";
        if (type == "boolean") return false;
        return nullptr;
    }

    MockBehavior b_;
    std::mutex mu_;
    Rng rng_;
};

}  // namespace

std::unique_ptr<IInferenceBackend> make_mock_backend(MockBehavior behavior) {
    return std::make_unique<MockBackend>(behavior);
}

}  // namespace ase
