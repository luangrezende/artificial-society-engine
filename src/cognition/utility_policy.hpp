#pragma once

#include "cognition/observation.hpp"
#include "core/config.hpp"
#include "core/rng.hpp"

namespace ase {

// An option the agent's instincts put on the table, with how strongly they push for it. Instincts are the
// hand-written need responses every agent is born with; an agent's own network learns what to add on top.
struct Option {
    float instinct = 0.0f;
    Decision decision;
};

std::vector<Option> instinct_options(const AgentObservation& o);

// How much an action fits what this agent cares about, from its own weights and its prior expectation.
float motive_bias(const DriveArray& weights, ActionType a);

// Baseline: instinct scores plus the agent's motive bias over the same affordances the LLM sees. No generative inference.
Decision utility_decide(const AgentObservation& o, Rng& rng, const UtilityChoiceConfig& cfg = {});

// Hybrid router: true when the situation is social, novel or failed, or the agent has not
// deliberated for a while; routine need handling stays on the cheap policy.
bool needs_deliberation(const AgentObservation& o, Tick last_llm_tick, int reflect_every_ticks);

}  // namespace ase
