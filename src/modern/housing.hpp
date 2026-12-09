#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "actions/actions.hpp"
#include "core/types.hpp"

namespace ase {

struct Building;
struct HousingDay;
struct Lease;
struct ModernView;
struct WorldState;

inline constexpr int kLotReach = 12;
inline constexpr std::string_view kNoLotReason = "no free lot beside a street within reach";

inline constexpr std::array<BuildingKind, 4> kHomeKinds = {BuildingKind::House, BuildingKind::HouseSmall, BuildingKind::Townhouse,
                                                           BuildingKind::Apartment};
// The town Builder's base wage and the labour one shift adds with no building skill; a private home site pays the
// town back per labour unit.
inline constexpr std::int64_t kBuilderWage = 85;
inline constexpr int kBuilderShiftLabour = 2 * kBuildSession;

// kBuilderWage / kBuilderShiftLabour rounded up, so the treasury is never short of the wage.
std::int64_t labour_price(const WorldState& s);
// Materials at current retail plus the Builder's labour.
std::int64_t home_bill(const WorldState& s, BuildingKind k);
// `house` anywhere; in the modern village with modern.housing, also house_small and townhouse.
bool home_kind_buildable(const WorldState& s, BuildingKind k);
// Whether `a` holds the home's bill plus the living reserve; the refusal says what it costs.
Validation home_afford_check(const WorldState& s, AgentId a, BuildingKind k);
// Among the kinds `a` may build and afford, the smallest that holds everyone who would move plus one, else the largest;
// `house` when none is affordable.
BuildingKind choose_home_kind(const WorldState& s, AgentId a);
void observe_homes(const WorldState& s, AgentId a, ModernView& v);
// Labour units of `units` a private home site's owner pays for, moving the price from the owner to the treasury.
int pay_site_labour(WorldState& s, const Building& site, int units);
// Whether the next labour unit on the site can be paid for.
bool site_labour_payable(const WorldState& s, const Building& site);
// A household in the modern village that needs a new home: its flat is full and the next home holds more people, or it
// is nearly full with another adult living there. The next home is `next`, else choose_home_kind if `a` can pay for
// it. `residents` and `grown_at_home` (adults besides `a` and its partner) are those of `a`'s flat.
bool home_crowded(const WorldState& s, AgentId a, int residents, int grown_at_home, std::optional<BuildingKind> next = std::nullopt);
bool home_crowded(const WorldState& s, AgentId a, std::optional<BuildingKind> next = std::nullopt);
// In the modern village the living owner who paid for it moves in when homeless or crowded. Otherwise the finished home
// goes to `by` if they have none, else the owner if homeless, else the nearest homeless adult, else the owner's crowded
// household. Returns whose household moved in.
AgentId assign_new_home(WorldState& s, Building& site, AgentId by = kNoAgent);

inline constexpr int kApartmentSeekers = 4;  // people looking for a home before an investor lays out a block
inline constexpr int kFlatDepositRents = 3;  // a mover holds this many days of rent to sign a lease
inline constexpr std::string_view kFewSeekersReason = "too few people are looking for a home";

// Homeless adults plus adults whose home is crowded (home_crowded), town-wide.
int home_seekers(const WorldState& s);
// Another block may start only while none is unfinished with an investor who can still pay for it (site_fundable),
// kApartmentSeekers people look for a home, and the investor holds the bill and the living reserve.
Validation apartment_start_check(const WorldState& s, AgentId a);
const std::vector<Lease>& leases(const WorldState& s);
// On completion, one vacant lease per flat at the block's rent: its bill now over flats × rent_payback_days, rounded up.
void open_flats(WorldState& s, const Building& block);
// The vacant flat nearest `a` (then building id, then flat) with nobody living in it, if `a` holds kFlatDepositRents
// days of its rent, in a block that neither `a` nor `a`'s partner owns. `living` counts residents by flat_slots.
std::optional<std::size_t> free_flat(const WorldState& s, AgentId a, const std::vector<int>& living, const std::vector<std::uint32_t>& slot);
// The same, in a block of `a`'s household: it lives there rent-free, without a lease.
std::optional<std::size_t> own_flat(const WorldState& s, AgentId a, const std::vector<int>& living, const std::vector<std::uint32_t>& slot);
void sign_lease(WorldState& s, std::size_t lease, AgentId tenant);
// Who heads the household of a home: a house's owner; in a block, the tenant of the flat's live lease, else the
// lowest-id adult living in the flat, never the landlord.
AgentId flat_head(const WorldState& s, BuildingId home, std::uint8_t flat);
// Once a day: the town owes at least one street tile per home seeker who could pay for a home but has no lot within
// kLotReach; each live lease pays its rent from the tenant, then the tenant's partner in the flat, to the block's
// living owner, else to the treasury; a household that cannot pay for evict_after_days in a row loses the flat.
void housing_daily(WorldState& s);
// The finished blocks of `from` pass to `to` (kNoAgent: no owner, so rent goes to the treasury); `with_sites` also
// passes unfinished ones, with what was delivered to them.
void hand_over_blocks(WorldState& s, AgentId from, AgentId to, bool with_sites = false);
int homeless_adults(const WorldState& s);
// Daily rent per live lease; 0 with none let.
double mean_rent(const WorldState& s);
// The housing of the town today: finished homes by kind, places, residents, people beyond their flat's places,
// homeless adults, home seekers and flats let.
HousingDay housing_day(const WorldState& s);
// Homes by kind, flats let, leases, evictions, rent and home seekers, the daily samples and their means over days
// 10-59, lot refusals of the last six days and street tiles owed, for summary.json.
nlohmann::json housing_json(const WorldState& s);

bool free_lot(const WorldState& s, Vec2i p);
bool lot_beside_road(const WorldState& s, Vec2i p);
// Every free lot beside a road, in row order, except the tile straight on from a street end; scanned once per tick into
// the spot cache, so a caller re-checks free_lot for tiles taken during the tick.
const std::vector<Vec2i>& roadside_lots(const WorldState& s);

// A House-family Build in the modern village: its site goes on a lot beside a street.
bool modern_housing_build(const WorldState& s, BuildingKind k);
// The nearest free lot beside a road within kLotReach of `from` (ties: smaller y, then x).
std::optional<Vec2i> housing_lot(const WorldState& s, Vec2i from);
// Counts a Build refused for want of a street lot, which also owes the town one street tile; other reasons are ignored.
void note_refusal(WorldState& s, std::string_view why);
// Paves one grass tile straight on from the street end nearest the Builder's centre (the town hall, or with several
// neighbourhoods the Builder's own market), with imported stone as track paving is, and settles one owed tile. An end
// that runs into water, a building, the map edge or another neighbourhood's core is passed over for the next. False if
// no end can grow.
bool extend_street(WorldState& s, AgentId builder = kNoAgent, Vec2i* paved = nullptr);

}  // namespace ase
