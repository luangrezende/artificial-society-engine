#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "brain/genome.hpp"
#include "brain/network.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "core/config.hpp"
#include "core/rng.hpp"
#include "motivation/motivation.hpp"

namespace ase {

struct NeuralChoice {
    std::size_t index = 0;
    BrainInput x{};
    std::vector<float> q;      // learned value of every option
    std::vector<float> score;  // instinct + motive bias + influence * q
    float best_q = 0.0f;       // max over q
    float expected_q = 0.0f;   // q averaged over the probabilities the agent actually chooses with
};

void encode_state(const AgentObservation& o, const DriveArray& motives, std::span<float, kStateFeatures> out);
BrainInput encode(std::span<const float, kStateFeatures> state, const Decision& d, const AgentObservation& o);

// Samples one option from a softmax over the combined scores at the genome's exploration temperature.
NeuralChoice choose(const BrainSystem& brains, AgentId a, const AgentObservation& o, const DriveArray& motives,
                    const Genome& g, std::span<const Option> options, const BrainConfig& cfg, Rng& rng);

// Puts one's own motive weights into someone else's situation: an observer judges what happened to another person
// as if it were happening to them, without access to the other's values.
void take_perspective(BrainInput& x, const DriveArray& own);
// With rewards centred on the agent's own rate, carrying on is worth 0, so losing one's life costs the rate given up
// over the discount horizon. Only an observer can learn this; the one who died never decides again.
float forfeited_value(const BrainStats& st, const BrainConfig& cfg);

std::uint64_t brain_seed(std::uint64_t world_seed, AgentId a);
float learning_rate(const Genome& g, float age_years);

// A transition opens when a decision is applied and closes at the agent's next decision (or death), so a
// reward that arrives while the action runs, or after it, still reaches the choice that led to it. Rewards are
// almost always positive, so without centering on the agent's own reward rate an option gains value merely by
// being chosen often (average-reward TD, Sutton & Barto ch. 10.3).
// Future value is discounted by simulated time, not by decision count: starving takes days whatever the number of
// decisions in between, so a per-decision discount would hide the delayed value of exploring or storing food.
float time_discount(const BrainConfig& cfg, Tick elapsed);
void open_transition(BrainSystem& brains, AgentId a, const BrainInput& x, Tick now);
void add_reward(BrainSystem& brains, AgentId a, float utility);
void close_transition(BrainSystem& brains, AgentId a, float next_value, bool terminal, float lr, const BrainConfig& cfg, Tick now);

void sample_history(BrainSystem& brains, AgentId a, std::uint32_t day, std::uint64_t seed, const BrainConfig& cfg);

}  // namespace ase
