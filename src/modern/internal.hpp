#pragma once

#include <array>

#include "modern/modern.hpp"

// Helpers shared inside src/modern only; not part of the engine's public surface.
namespace ase {

class Rng;
struct Building;
struct WorldState;
struct Validation;

inline constexpr float kBelongsToReligion = 0.35f;
inline constexpr const char* kArrivedFromOutside = "came from outside to live with them";

// The holder of the job in the town centre (district 0).
AgentId holder(const WorldState& s, Occupation job);
AgentId holder_at(const WorldState& s, Occupation job, std::size_t district);
std::size_t district_index(const WorldState& s, AgentId a);
const District& district_of(const WorldState& s, AgentId a);
Building* market_of(WorldState& s, AgentId a);
const Building* market_of(const WorldState& s, AgentId a);
Building* market(WorldState& s);
const Building* market(const WorldState& s);
int wholesale(const WorldState& s, int retail);
float normal(Rng& rng, float mean, float sd);
// Values and religion of someone raised outside the village, drawn like the founders'.
std::array<float, kCultureDims> outside_culture(Rng& rng, float age);
Faith census_faith(Rng& rng);
// Who pays: the person, or for a minor a parent at home who can cover it; kNoAgent if nobody can.
AgentId family_payer(const WorldState& s, AgentId a, std::int64_t cost);
Validation informal_validate(const WorldState& s, AgentId a, const Decision& d);
void informal_complete(WorldState& s, AgentId a, const Decision& d);

}  // namespace ase
