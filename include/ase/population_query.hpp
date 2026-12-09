#pragma once

// Filtering and ordering over a census snapshot. Pure functions on immutable data: a front-end runs them on its
// own worker thread, never on the simulation thread.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "ase/world_view.hpp"

namespace ase::view {

enum class PersonColumn : std::uint8_t {
    Name, Id, Age, Generation, Vital, Household, Group, Activity, Location, Health, Energy, Hunger, Thirst, Mood,
    Stress, Wealth, Skill, Ties, Friends, Hostile, Memories, Places, Decisions, Learning, Cognition, Count
};
inline constexpr std::size_t kPersonColumnCount = static_cast<std::size_t>(PersonColumn::Count);
inline constexpr std::array<std::string_view, kPersonColumnCount> kPersonColumnNames = {
    "name", "id", "age", "generation", "vital", "household", "group", "activity", "location", "health", "energy",
    "hunger", "thirst", "mood", "stress", "wealth", "skill", "ties", "friends", "hostile", "memories", "places",
    "decisions", "learning", "cognition"};

struct PopulationFilter {
    enum Vital : std::uint8_t { Alive = 1, Dead = 2 };
    std::uint8_t vital = Alive | Dead;
    std::uint8_t stages = 0x0F;       // bit per kStageNames index
    std::int32_t generation = -1;     // -1 = any
    std::int32_t household = -1;      // home building id
    std::int32_t flat = -1;           // with `household`, one flat of it; -1 = the whole building
    std::int32_t group = -1;
    std::int32_t action = -1;         // index into Census::actions
    std::int32_t source = -1;         // index into kSourceNames of the last decision
    bool critical = false;            // a need at 80+ or health under 30
    bool pregnant = false;
    bool region = false;
    std::int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // inclusive tile rectangle when `region`
    std::string text;                 // name substring (case-insensitive) or "#id"
    bool operator==(const PopulationFilter&) const = default;
};

struct PopulationQuery {
    PopulationFilter filter;
    PersonColumn sort = PersonColumn::Id;
    bool descending = false;
    bool operator==(const PopulationQuery&) const = default;
};

bool matches(const Census& c, const PersonRow& r, const PopulationFilter& f);
// Ids of the matching rows in the requested order; ties keep id order, so the result is deterministic.
std::vector<std::uint32_t> query_population(const Census& c, const PopulationQuery& q);
// Value of a numeric column for charts and map layers; text columns return the id.
double column_value(const Census& c, const PersonRow& r, PersonColumn col);

}  // namespace ase::view
