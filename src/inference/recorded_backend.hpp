#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "core/types.hpp"
#include "inference/backend.hpp"

namespace ase {

struct RecordedCompletion {
    Tick tick = 0;
    AgentId agent = kNoAgent;
    std::uint64_t request_hash = 0;
    std::string model;
    CompletionResult result;
};

// Identifies what was asked (system, prompt, schema, token limit), so a replay can tell when it asks something else.
std::uint64_t request_hash(const CompletionRequest& req);

// Answers each call with the next recorded completion, in recording order. A language model is not deterministic;
// serving its recorded answers is what lets a run that used it be replayed to the same state.
class RecordedBackend final : public IInferenceBackend {
public:
    explicit RecordedBackend(std::vector<RecordedCompletion> log);
    CompletionResult complete(const CompletionRequest& req) override;
    bool health_check(std::string&) override { return true; }
    std::string describe() const override { return model_; }

    // Calls whose request differs from the recorded one (the replay has left the original run).
    std::uint64_t divergences() const { return divergences_; }
    // Calls made after the recording ran out.
    std::uint64_t unanswered() const { return unanswered_; }
    std::size_t remaining() const { return log_.size(); }

private:
    std::deque<RecordedCompletion> log_;
    std::string model_;
    std::uint64_t divergences_ = 0;
    std::uint64_t unanswered_ = 0;
};

}  // namespace ase
