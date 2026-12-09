#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

#include "actions/decision.hpp"
#include "core/types.hpp"

namespace ase {

inline constexpr std::size_t kStateFeatures = 47;
inline constexpr std::size_t kActionFeatures = kActionCount + kResourceCount + 1 + 3;
inline constexpr std::size_t kBrainInputs = kStateFeatures + kActionFeatures;
using BrainInput = std::array<float, kBrainInputs>;
using BrainState = std::array<float, kStateFeatures>;

struct BrainStats {
    std::uint32_t updates = 0;     // gradient steps applied to this agent's weights
    std::uint32_t decisions = 0;   // choices this agent's network took part in
    std::uint32_t vicarious_updates = 0;  // steps learned from someone else's death
    std::uint32_t taught_updates = 0;     // steps learned from a parent's valuation of the child's own choices
    float td_ema = 0.0f;           // running mean of |TD error|
    float last_td = 0.0f;
    float reward_ema = 0.0f;       // running mean of the reward of a finished transition
    float hours_ema = 0.0f;        // running mean of how long a finished transition lasted, in simulated hours
    double total_abs_delta = 0.0;  // L1 length of every weight change so far
};

struct BrainSample {
    std::uint32_t day = 0;
    float norm = 0.0f;   // L2 norm of the weights
    float drift = 0.0f;  // L2 distance from the agent's initial weights
    float td_ema = 0.0f;
    float reward_ema = 0.0f;
    std::uint32_t updates = 0;
};

struct BrainTransition {
    BrainInput x{};
    float reward = 0.0f;
    float deficit = 0.0f;  // hunger + thirst when the transition opened
    Tick opened = 0;
    bool active = false;
};

struct ReplayItem {
    BrainInput x{};
    float target = 0.0f;
};

// One small value network per agent: Q(state, option) = w2 . relu(W1 x + b1) + b2. Weights live in one
// contiguous arena, one block per agent, so many brains can be evaluated in a batch without sharing weights.
class BrainSystem {
public:
    // With action heads each action type reads the shared hidden features through its own output weights, so what an
    // action is worth can depend on the situation instead of being one bonus added at the input.
    void configure(int hidden, int replay, bool action_heads = false);
    std::size_t hidden() const { return hidden_; }
    bool action_heads() const { return heads_ > 1; }
    std::size_t params_per_agent() const { return params_; }
    std::size_t size() const { return stats_.size(); }
    void resize(std::size_t n);
    void init_agent(AgentId a, std::uint64_t seed, float init_scale);
    // Same values init_agent wrote, regenerated on demand so initial weights need not be stored.
    std::vector<float> initial_params(std::uint64_t seed, float init_scale) const;

    std::span<float> params(AgentId a) { return {arena_.data() + a * params_, params_}; }
    std::span<const float> params(AgentId a) const { return {arena_.data() + a * params_, params_}; }
    std::vector<float>& arena() { return arena_; }
    const std::vector<float>& arena() const { return arena_; }

    float forward(AgentId a, const BrainInput& x) const;
    // Hidden units after the ReLU for x, the values forward() and train() read; out.size() == hidden().
    void hidden_activations(AgentId a, const BrainInput& x, std::span<float> out) const;
    // Which output head values x: its action with action heads, otherwise 0.
    std::size_t head(const BrainInput& x) const { return head_of(x); }
    struct LayerView {
        std::span<const float> w1;  // input-major: w1[input * hidden + h]
        std::span<const float> b1;  // hidden
        std::span<const float> w2;  // head-major: w2[head * hidden + h]
        std::span<const float> b2;  // heads
        std::size_t hidden = 0, heads = 1;
    };
    LayerView layers(AgentId a) const;
    // Every row must share the state features; the state half of the first layer is computed once.
    void forward_many(AgentId a, std::span<const BrainInput> xs, std::vector<float>& q) const;
    // One SGD step on 0.5 * (target - Q)^2, TD error clipped, weights clamped. Returns the unclipped error.
    float train(AgentId a, const BrainInput& x, float target, float lr, float td_clip, float weight_clip);
    void remember(AgentId a, const BrainInput& x, float target);
    // Replays one stored transition, rotating through the buffer, with the same step.
    void replay_one(AgentId a, float lr, float td_clip, float weight_clip);

    float norm(AgentId a) const;
    float drift(AgentId a, std::uint64_t seed, float init_scale) const;

    BrainTransition& pending(AgentId a) { return pending_[a]; }
    const BrainTransition& pending(AgentId a) const { return pending_[a]; }
    BrainStats& stats(AgentId a) { return stats_[a]; }
    const BrainStats& stats(AgentId a) const { return stats_[a]; }
    std::vector<BrainStats>& all_stats() { return stats_; }
    const std::vector<BrainStats>& all_stats() const { return stats_; }
    std::vector<BrainTransition>& all_pending() { return pending_; }
    const std::vector<BrainTransition>& all_pending() const { return pending_; }
    std::vector<ReplayItem>& replay_arena() { return replay_; }
    const std::vector<ReplayItem>& replay_arena() const { return replay_; }
    std::vector<std::uint16_t>& replay_count() { return replay_count_; }
    const std::vector<std::uint16_t>& replay_count() const { return replay_count_; }
    std::vector<std::uint16_t>& replay_head() { return replay_head_; }
    const std::vector<std::uint16_t>& replay_head() const { return replay_head_; }
    std::size_t replay_capacity() const { return replay_cap_; }
    // State seen at the last decision request; the option is only known once the decision is applied.
    BrainState& last_state(AgentId a) { return last_state_[a]; }
    std::vector<std::deque<BrainSample>>& history() { return history_; }
    const std::vector<std::deque<BrainSample>>& history() const { return history_; }

    std::size_t bytes() const;

private:
    std::size_t w1(std::size_t input, std::size_t h) const { return input * hidden_ + h; }
    std::size_t b1() const { return kBrainInputs * hidden_; }
    std::size_t w2(std::size_t head) const { return b1() + hidden_ + head * hidden_; }
    std::size_t b2(std::size_t head) const { return b1() + hidden_ + heads_ * hidden_ + head; }
    std::size_t head_of(const BrainInput& x) const;
    void pre_activations(std::span<const float> p, const BrainInput& x, std::span<float> pre) const;

    std::size_t hidden_ = 16;
    std::size_t heads_ = 1;
    std::size_t params_ = 0;
    std::size_t replay_cap_ = 0;
    std::vector<float> arena_;
    std::vector<BrainStats> stats_;
    std::vector<BrainTransition> pending_;
    std::vector<ReplayItem> replay_;
    std::vector<std::uint16_t> replay_count_;
    std::vector<std::uint16_t> replay_head_;
    std::vector<std::deque<BrainSample>> history_;
    std::vector<BrainState> last_state_;
};

}  // namespace ase
