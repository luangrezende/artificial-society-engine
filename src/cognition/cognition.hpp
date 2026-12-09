#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "cognition/observation.hpp"
#include "inference/scheduler.hpp"
#include "telemetry/metrics.hpp"

namespace ase {

struct DecisionRequest {
    AgentId agent = kNoAgent;
    Tick tick = 0;
    Trigger trigger = Trigger::Idle;
    float priority = 0.0f;
    AgentObservation obs;
};

struct DecisionResult {
    AgentId agent = kNoAgent;
    Tick requested = 0;
    Trigger trigger = Trigger::Idle;
    Decision decision;
    std::string raw;
    std::string error;
    double latency_ms = 0;
    double queue_ms = 0;
    int prompt_tokens = 0;
    int gen_tokens = 0;
    int attempts = 0;
};

// Asynchronous by contract: submit() never blocks on inference; results surface through collect().
class ICognitiveEngine {
public:
    virtual ~ICognitiveEngine() = default;
    virtual void submit(DecisionRequest req) = 0;
    virtual void collect(Tick now, std::vector<DecisionResult>& out) = 0;
    virtual std::size_t pending() const = 0;
    // True when the simulation should hold time until inference catches up.
    virtual bool saturated() const = 0;
    // Tick of the oldest request still waiting for a model answer, if any.
    virtual std::optional<Tick> oldest_pending() const { return std::nullopt; }
    virtual bool wait(std::chrono::milliseconds timeout) = 0;
    virtual std::string describe() const = 0;
    virtual std::size_t queued() const { return 0; }
    virtual std::size_t in_flight() const { return 0; }
    virtual void shutdown() {}
};

class StandardCognition final : public ICognitiveEngine {
public:
    StandardCognition(const CognitionConfig& cfg, std::shared_ptr<IInferenceBackend> backend, std::uint64_t seed,
                      InferenceMetrics& im, CognitionMetrics& cm);
    ~StandardCognition() override;

    void submit(DecisionRequest req) override;
    void collect(Tick now, std::vector<DecisionResult>& out) override;
    std::size_t pending() const override { return waiting_.size(); }
    std::optional<Tick> oldest_pending() const override;
    bool saturated() const override;
    bool wait(std::chrono::milliseconds timeout) override;
    std::string describe() const override;
    std::size_t queued() const override { return scheduler_ ? scheduler_->queued() + overflow_.size() : 0; }
    std::size_t in_flight() const override { return scheduler_ ? scheduler_->in_flight() : 0; }
    void shutdown() override;

private:
    struct Waiting {
        DecisionRequest req;
        int attempts = 0;
    };
    DecisionResult utility(const DecisionRequest& req, DecisionSource source, std::string error = {});
    bool route_to_llm(const DecisionRequest& req) const;
    void send(std::uint64_t id);

    CognitionConfig cfg_;
    std::shared_ptr<IInferenceBackend> backend_;
    std::uint64_t seed_;
    InferenceMetrics& im_;
    CognitionMetrics& cm_;
    std::unique_ptr<InferenceScheduler> scheduler_;
    std::unordered_map<std::uint64_t, Waiting> waiting_;
    std::deque<std::uint64_t> overflow_;
    std::vector<DecisionResult> ready_;
    std::vector<Tick> last_llm_;
    std::uint64_t next_id_ = 1;
};

struct ReplayRecord {
    AgentId agent = kNoAgent;
    Tick requested = 0;
    Tick applied = 0;
    std::uint32_t batch = 0;
    Decision decision;
};

// Feeds logged decisions back at their logged ticks: reproduces a run without re-running inference.
class ReplayCognition final : public ICognitiveEngine {
public:
    explicit ReplayCognition(std::vector<ReplayRecord> records, CognitionMetrics& cm);
    void submit(DecisionRequest req) override;
    void collect(Tick now, std::vector<DecisionResult>& out) override;
    // Only records due in the current tick count: the simulation holds time until each is delivered at its batch.
    std::size_t pending() const override;
    bool saturated() const override { return pending() > 0; }
    bool wait(std::chrono::milliseconds) override { return true; }
    std::string describe() const override { return "replay"; }
    std::size_t divergences() const { return divergences_; }
    // Requests the original run never answered before its log ended; they stay pending here too.
    std::size_t unanswered() const { return unanswered_; }

private:
    std::unordered_map<AgentId, std::deque<ReplayRecord>> by_agent_;
    std::vector<ReplayRecord> armed_;
    Tick now_ = std::numeric_limits<Tick>::max();
    std::uint32_t batch_ = 0;
    CognitionMetrics& cm_;
    std::size_t divergences_ = 0;
    std::size_t unanswered_ = 0;
};

nlohmann::json decision_to_json(const Decision& d);
Decision decision_from_json(const nlohmann::json& j);
float decision_priority(const AgentObservation& o);

}  // namespace ase
