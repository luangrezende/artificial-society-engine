#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "core/config.hpp"

namespace ase {

struct CompletionRequest {
    std::uint64_t id = 0;
    std::string system;
    std::string prompt;
    nlohmann::ordered_json schema;  // property order matters: grammars generate fields in schema order
    int max_tokens = 96;
    float temperature = 0.7f;
};

struct CompletionResult {
    std::uint64_t id = 0;
    bool ok = false;
    std::string text;
    std::string error;
    double latency_ms = 0;
    int prompt_tokens = 0;
    int gen_tokens = 0;
    double prompt_ms = 0;
    double gen_ms = 0;
};

// Blocking call made from scheduler worker threads; implementations must be thread-safe.
class IInferenceBackend {
public:
    virtual ~IInferenceBackend() = default;
    virtual CompletionResult complete(const CompletionRequest& req) = 0;
    virtual bool health_check(std::string& error) = 0;
    virtual std::string describe() const = 0;
    // Identity of the served model (name, digest, quantization) for experiment manifests.
    virtual nlohmann::ordered_json model_info() { return nlohmann::ordered_json::object(); }
};

struct MockBehavior {
    double latency_ms = 0;
    double invalid_rate = 0;  // fraction of responses that are not valid JSON
    double failure_rate = 0;  // fraction of transport failures
    std::uint64_t seed = 1;
};

std::unique_ptr<IInferenceBackend> make_http_backend(const InferenceConfig& cfg);
// In-process llama.cpp; a load failure is reported by health_check(), not thrown.
std::unique_ptr<IInferenceBackend> make_native_backend(const InferenceConfig& cfg);
// For tests and pipeline checks only; never presented as LLM-driven behavior.
std::unique_ptr<IInferenceBackend> make_mock_backend(MockBehavior behavior);
std::unique_ptr<IInferenceBackend> make_backend(const InferenceConfig& cfg);

}  // namespace ase
