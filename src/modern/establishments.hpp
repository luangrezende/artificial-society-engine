#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/types.hpp"
#include "modern/materials.hpp"
#include "modern/vocab.hpp"

namespace ase {

struct WorldState;
struct Validation;
struct ModernView;

// A production building at work. Wood and stone stock sit in the building's own storage so the resource ledger sees
// them; `stock` holds what only the modern village has (brick, clay).
struct Establishment {
    BuildingId building = kNoBuilding;
    AgentId owner = kNoAgent;
    std::int64_t cash = 0, day_revenue = 0, day_costs = 0;
    std::int32_t opened_day = -1, closed_day = -1;  // opened_day < 0: the deposit is held while the site is built
    std::int32_t progress_day = 0, progress_mark = 0;  // last day the unfinished site advanced, and its work then
    std::uint8_t losing_days = 0;
    std::array<std::uint16_t, kMaterialCount> stock{};
    bool live() const { return closed_day < 0; }
    bool open() const { return live() && opened_day >= 0; }
};

// Candidate tiles per production kind for one tick; derived, never saved or hashed. Each step starts with it empty, so
// a read between steps (the viewer's) cannot leave the step a view of the world from before it.
struct ProductionSpotCache {
    std::int64_t tick = -1;
    std::vector<Vec2i> roadside;  // free grass beside a road, shared by every kind
    bool roadside_filled = false;
    std::vector<std::vector<std::uint32_t>> roadside_cells;  // indices into roadside by 16x16 cell, filled on first housing_lot
    int roadside_cols = 0;
    std::array<std::vector<Vec2i>, 3> tiles;  // production kinds only; a commerce lot is any roadside lot near the market
    std::array<bool, 3> filled{};
    int home_seekers = -1;  // -1 = not counted this tick
};

inline constexpr std::int64_t kStartCash = 1500;
inline constexpr std::uint8_t kCloseAfterLosingDays = 10;
inline constexpr int kAbandonDays = 20;
inline constexpr int kGatherReach = 4, kClayReach = 4;
inline constexpr int kLivingReserveMeals = 20;  // owners draw no income yet, so opening must leave them food money

// Why a live establishment of an owner closes; the released workers are told.
enum class Closure : std::uint8_t { Died, MovedAway, Abandoned, Failed };

std::int64_t base_wage_of(Occupation o);
// What one production shift pays a worker of this education.
std::int64_t production_wage(Occupation o, float education);
bool is_production_job(Occupation o);

// A finished production or commerce building opens an establishment funded by its living owner.
void modern_on_built(WorldState& s, BuildingId id);
Establishment* establishment_at(WorldState& s, BuildingId id);
const Establishment* establishment_at(const WorldState& s, BuildingId id);
inline constexpr std::array<BuildingKind, 3> kProductionKinds = {BuildingKind::Sawmill, BuildingKind::Quarry, BuildingKind::Brickworks};
// Every kind a person may open as a business: production first, in kProductionKinds order, then commerce.
inline constexpr std::array<BuildingKind, 6> kEnterpriseKinds = {BuildingKind::Sawmill, BuildingKind::Quarry, BuildingKind::Brickworks,
                                                                 BuildingKind::Bakery,  BuildingKind::Restaurant, BuildingKind::Shop};
static_assert(kEnterpriseKinds[0] == kProductionKinds[0] && kEnterpriseKinds[1] == kProductionKinds[1] && kEnterpriseKinds[2] == kProductionKinds[2],
              "a production kind's index is the same in both lists");
std::optional<std::size_t> enterprise_index(BuildingKind k);
bool is_enterprise_kind(BuildingKind k);

// Materials at current retail plus the cash the establishment starts with.
std::int64_t opening_bill(const WorldState& s, BuildingKind k);
// Money an owner keeps beyond the bill: kLivingReserveMeals meals at the retail food price where they live.
std::int64_t living_reserve(const WorldState& s, AgentId a);
// Free tile beside a road with the recipe's source within reach, nearest to `from` (ties: smaller y, then x).
std::optional<Vec2i> production_spot(const WorldState& s, BuildingKind k, Vec2i from);
// Whether `a` may start a production site of kind `k`: the opener rules and a spot.
Validation modern_open_check(const WorldState& s, AgentId a, BuildingKind k);
// What every business opening asks of `a`: adult, money for the bill and the living reserve, no other project, and
// nobody else building the kind.
Validation opener_check(const WorldState& s, AgentId a, BuildingKind k);
// modern_open_check or commerce_open_check, by kind.
Validation enterprise_open_check(const WorldState& s, AgentId a, BuildingKind k);
// Where `a`'s site of kind `k` would stand; `at` is where a production site is sought from.
std::optional<Vec2i> enterprise_spot(const WorldState& s, AgentId a, BuildingKind k, Vec2i at);
// The owner's deposit moves into a pending establishment that opens when the site is finished.
void begin_production_site(WorldState& s, AgentId owner, BuildingId site);
// Fills the market prices, the services near home and what `a` could open now into the observation.
void observe_enterprises(const WorldState& s, AgentId a, ModernView& v);
// The nearest open production or commerce establishment with a free job slot whose till covers `a`'s wage and the inputs the
// shift buys, and the job it offers.
std::optional<std::pair<Occupation, BuildingId>> free_slot(const WorldState& s, AgentId a);
// One shift at the worker's workplace: produce, sell to the market, pay the wage from the till. Returns the outcome.
std::string production_shift(WorldState& s, AgentId worker);
void establishments_daily(WorldState& s);
// When the owner dies or moves away the cash goes to them first (estate or luggage); the buildings lose their owner.
void close_establishments_of(WorldState& s, AgentId owner, Closure why);

std::int64_t establishment_cash_total(const WorldState& s);
std::int64_t establishment_stock_total(const WorldState& s, Material m);

// Pays a wage taxed as the town's own wages are; defined with the Work shift.
void pay_taxed_wage(WorldState& s, AgentId a, std::int64_t gross);
// The worker loses the job and the workplace and is told why.
void release_worker(WorldState& s, AgentId a, const char* why);

}  // namespace ase
