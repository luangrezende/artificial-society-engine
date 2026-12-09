#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace ase {

struct WorldState;

// Prices and shortages of one district's market, under either price rule.
struct DistrictEconomy {
    std::int32_t plan_food = 0, plan_water = 0;  // the administered price in force
    std::int64_t period_cost_food = 0, period_cost_water = 0;
    std::int64_t period_units_food = 0, period_units_water = 0;
    std::int32_t next_review_day = 0;
    std::uint32_t stockout_days = 0;  // days that ended with the food or water shelf empty
    std::uint64_t short_units = 0;    // units restocked onto a shelf that had run out
};

// Food and water sold between people outside the market; index 0 food, 1 water.
struct InformalCounters {
    std::uint64_t sales = 0, fines = 0;
    std::array<std::int64_t, 2> units{}, value{};
    std::array<std::int64_t, 2> official_value{};  // the same units at the official retail where the buyer lives
};

// Output per shift relative to the base recipe, from experience (Wright's law), investment and imitation.
struct Productivity {
    float level = 1.0f, carry = 0.0f;  // carry: the fraction of a unit not yet made
    double cumulative = 0.0;           // units made so far
};

// Where public money sits; whoever holds the key to it can divert some.
enum class Pool : std::uint8_t { Treasury, Fund, Coop, Count };

struct Graft {
    std::int64_t amount = 0;
    std::int32_t day = 0;
    std::int32_t found_day = -1;
    AgentId who = kNoAgent;
    std::uint16_t known_by = 0;  // people who noticed
    Pool pool = Pool::Treasury;
    std::uint8_t detected = 0;
};
static_assert(sizeof(Graft) == 24, "Graft is saved byte for byte; keep it free of padding");

// The economy seen once a day, next to the macro sample; counters are cumulative.
struct EconomyDay {
    std::int32_t day = 0;
    float productivity_mean = 0.0f;  // open establishments; 0 when none
    float farm_mean = 0.0f;
    std::int32_t stockout_districts = 0;  // districts whose food or water shelf is empty now
    std::uint64_t informal_sales = 0;
    std::int64_t informal_value = 0, diverted = 0;
    std::int32_t open_cases = 0;
    std::uint32_t investments_won = 0;
};
static_assert(sizeof(EconomyDay) == 48, "EconomyDay is saved byte for byte; keep it free of padding");

struct EconomyState {
    std::vector<DistrictEconomy> districts;  // parallel to ModernSystem::districts
    InformalCounters informal;
    std::vector<Productivity> establishments;  // parallel to ModernSystem::establishments, grown on demand
    std::vector<Productivity> farms;           // per district
    float frontier = 1.5f;                     // best practice known anywhere; learning stops there
    std::uint64_t investments = 0, investments_won = 0;
    std::int64_t invested = 0;
    std::vector<Graft> grafts;  // open cases, at most five years old
    std::int64_t diverted = 0, recovered = 0;
    std::uint64_t graft_cases = 0, graft_detected = 0, removals = 0, never_found = 0;
    std::vector<EconomyDay> days;
    // Derived, never saved or hashed: whether each district's market has a keeper, found in one pass per tick.
    mutable std::int64_t open_tick = -1;
    mutable std::vector<std::uint8_t> open_by_district;
    // Derived the same way: whether any open establishment could take a worker this tick.
    mutable std::int64_t slot_tick = -1;
    mutable bool slot_any = false;
};

// What the market pays the rest of the country for one unit of food or water.
double outside_cost(const WorldState& s, Resource r);
void prices_daily(WorldState& s);
void economy_sample(WorldState& s);
// A street sale of food or water: Sell with the buyer as target, or Buy with the seller as target. A price of 0 means
// the seller's asking price.
bool informal_buyer_accepts(const WorldState& s, AgentId buyer, Resource r, int amount, int price);
bool informal_seller_accepts(const WorldState& s, AgentId seller, Resource r, int amount, int price);
int informal_ask(const WorldState& s, AgentId seller, AgentId buyer, Resource r);
int informal_spare(const WorldState& s, AgentId seller, Resource r);
// Awake people within sight who could sell to `a`, or whom `a` could sell to; nearest first, at most four each.
void informal_observe(const WorldState& s, AgentId a, std::vector<struct StreetPeer>& sellers, std::vector<struct StreetPeer>& buyers);
// Units made by a shift whose recipe makes `base`: base × level plus the carried fraction, counted as experience.
int productive_output(WorldState& s, Productivity& p, int base);
// Takes back experience for units planned but not made (the field or the forest ran short).
void productivity_unmade(Productivity& p, int units);
Productivity& establishment_productivity(WorldState& s, std::size_t establishment);
Productivity& farm_productivity(WorldState& s, std::size_t district);
void productivity_daily(WorldState& s);
float honesty(const WorldState& s, AgentId a);
// Who holds public money today, and which pool: the living mayor holds the treasury.
std::vector<std::pair<AgentId, Pool>> custodians(const WorldState& s);
void corruption_daily(WorldState& s);
// A face-to-face talk in which the listener may notice what the speaker diverted.
void corruption_conversation(WorldState& s, AgentId speaker, AgentId listener);
void prices_note_restock(WorldState& s, std::size_t district, Resource r, int units, std::int64_t cost, bool shelf_was_empty);

}  // namespace ase
