#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "simulation/state.hpp"

namespace ase {

inline constexpr float kPregnancyYears = 0.75f;
inline constexpr float kFertileFrom = 16.0f;
inline constexpr float kFertileUntil = 45.0f;
inline constexpr int kHouseholdFoodForChild = 2;

// The first condition that keeps a woman from conceiving today, Ok when none does.
enum class ConceptionGate : std::uint8_t { Ok, NotFertile, Pregnant, NoPartner, LivesApart, Hungry, NoFoodAtHome, HouseFull, EnoughChildren, Count };
inline constexpr std::array<std::string_view, static_cast<std::size_t>(ConceptionGate::Count)> kConceptionGateNames = {
    "ok", "not_fertile", "pregnant", "no_partner", "lives_apart", "hungry", "no_food_at_home", "house_full", "enough_children"};
using ConceptionGateDays = std::array<std::uint64_t, static_cast<std::size_t>(ConceptionGate::Count)>;

// `children_born` is how many children `w` has borne; negative counts them.
ConceptionGate conception_gate(const WorldState& s, AgentId w, int children_born = -1);

// How many children a person wants, drawn once from the seed (modern village only). PNDS 2006: Brazilian women
// 15-49 name 2.1 as the ideal on average; the shares around that mean are this model's assumption.
int wanted_children(std::uint64_t seed, AgentId a);

// Chance per simulated day for an event with the given yearly chance, on the configured calendar.
float daily_chance(float yearly, float days_per_year);

// Once per simulated day: ageing, deaths of old age, moving into empty houses and conception. `gate_days`, when given,
// adds one per fertile-age woman per day under the condition that decided her chance.
void tick_demography_daily(WorldState& s, ConceptionGateDays* gate_days = nullptr);

// Homeless adults, and adults lodging in a crowded home they do not head, move into the nearest empty house; in the
// modern village, when none is free, into a vacant flat they can rent.
void settle_households(WorldState& s);

// Every tick: births that are due and care for infants (carried and fed by a parent or the household).
void tick_births_and_care(WorldState& s);

// Adds a newborn of `mother` and `father` and grows every per-agent system with it.
AgentId give_birth(WorldState& s, AgentId mother, AgentId father);

}  // namespace ase
