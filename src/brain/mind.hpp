#pragma once

#include <span>

#include <nlohmann/json.hpp>

#include "brain/policy.hpp"
#include "cognition/observation.hpp"
#include "motivation/motivation.hpp"
#include "simulation/state.hpp"

namespace ase {

// Glue between each agent's mind (genome, motives, network) and the simulated world. The world stays the only
// authority on what happens; these calls only read outcomes and update the agent's own state.
void mind_init_founder(WorldState& s, AgentId a, Rng& rng);
void mind_init_child(WorldState& s, AgentId child, AgentId mother, AgentId father, const Genome& genome, Rng& rng);
void mind_grow(WorldState& s);

void mind_reward(WorldState& s, AgentId a, const RewardVector& r);
void mind_conversation(WorldState& s, AgentId a, AgentId b);
// Closes the previous transition and, with the brain on, picks an option on top of the instincts.
std::optional<Decision> mind_decide(WorldState& s, AgentId a, const AgentObservation& o, std::span<const Option> instincts);
void mind_applied(WorldState& s, AgentId a, const Decision& d);
// Only deaths from hunger or thirst teach the network: old age is not something a choice could avoid, so the last
// transition is dropped instead of being learned as an end.
void mind_death(WorldState& s, AgentId a, bool from_needs);
void mind_daily(WorldState& s);
// Population-level view of motives and networks, measured from state (living agents; networks of the dead stay frozen).
nlohmann::json mind_json(const WorldState& s);

}  // namespace ase
