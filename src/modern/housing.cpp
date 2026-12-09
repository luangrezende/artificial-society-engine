#include "modern/housing.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <tuple>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "modern/establishments.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/buildings.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

Vec2i offset(Vec2i p, int dx, int dy) { return Vec2i{static_cast<std::int16_t>(p.x + dx), static_cast<std::int16_t>(p.y + dy)}; }

bool paved(const WorldState& s, Vec2i p) { return s.world.in_bounds(p) && s.world.at(p).road == kPaved; }

// A site there would cap the street end, and extend_street could never grow it again.
bool ahead_of_street_end(const WorldState& s, Vec2i p) {
    for (Vec2i n : {offset(p, 1, 0), offset(p, -1, 0), offset(p, 0, 1), offset(p, 0, -1)}) {
        if (!paved(s, n)) continue;
        int links = 0;
        bool straight = false;
        for (Vec2i q : {offset(n, 1, 0), offset(n, -1, 0), offset(n, 0, 1), offset(n, 0, -1)})
            if (paved(s, q)) {
                ++links;
                straight = q == offset(n, n.x - p.x, n.y - p.y);
            }
        if (links == 1 && straight) return true;
    }
    return false;
}

// lay_district puts each market at (2,-1) from its neighbourhood's centre and spaces the centres 2*core+3 apart, so
// the markets give back both the centres and the core.
struct Cores {
    std::vector<Vec2i> centre;
    int radius = -1;
};

Cores district_cores(const WorldState& s) {
    Cores c;
    const auto& districts = s.modern.districts;
    if (districts.size() < 2) return c;
    for (const auto& d : districts) {
        const Building* market = s.world.building(d.market);
        c.centre.push_back(market ? offset(market->pos, -2, 1) : Vec2i{-1, -1});
    }
    int step = std::numeric_limits<int>::max();
    for (std::size_t i = 0; i < c.centre.size(); ++i)
        for (std::size_t j = i + 1; j < c.centre.size(); ++j) step = std::min(step, chebyshev(c.centre[i], c.centre[j]));
    c.radius = (step - 3) / 2;
    return c;
}

}  // namespace

bool free_lot(const WorldState& s, Vec2i p) {
    if (!s.world.in_bounds(p)) return false;
    const Tile& t = s.world.at(p);
    return t.terrain == Terrain::Grass && t.building == kNoBuilding && t.road == kNoRoad;
}

bool lot_beside_road(const WorldState& s, Vec2i p) {
    for (Vec2i n : {offset(p, 1, 0), offset(p, -1, 0), offset(p, 0, 1), offset(p, 0, -1)})
        if (s.world.in_bounds(n) && s.world.at(n).road != kNoRoad) return true;
    return false;
}

const std::vector<Vec2i>& roadside_lots(const WorldState& s) {
    auto& cache = s.modern.spot_cache;
    const auto tick = static_cast<std::int64_t>(s.now());
    if (cache.tick != tick) {
        cache = ProductionSpotCache{};
        cache.tick = tick;
    }
    if (!cache.roadside_filled) {
        cache.roadside_filled = true;
        for (int y = 0; y < s.world.height(); ++y)
            for (int x = 0; x < s.world.width(); ++x) {
                const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
                if (free_lot(s, p) && lot_beside_road(s, p) && !ahead_of_street_end(s, p)) cache.roadside.push_back(p);
            }
    }
    return cache.roadside;
}

bool modern_housing_build(const WorldState& s, BuildingKind k) { return s.modern.active() && row_of(k).family == Family::Housing; }

// The nearest free roadside lot within reach, the first in roadside order on a tie.
std::optional<Vec2i> housing_lot(const WorldState& s, Vec2i from) {
    constexpr int kCell = 16;
    const auto& lots = roadside_lots(s);
    auto& cache = s.modern.spot_cache;
    const int w = s.world.width(), h = s.world.height();
    if (cache.roadside_cols == 0) {
        cache.roadside_cols = (w + kCell - 1) / kCell;
        cache.roadside_cells.assign(static_cast<std::size_t>(cache.roadside_cols) * ((h + kCell - 1) / kCell), {});
        for (std::size_t i = 0; i < lots.size(); ++i)
            cache.roadside_cells[static_cast<std::size_t>(lots[i].y / kCell) * cache.roadside_cols + lots[i].x / kCell].push_back(
                static_cast<std::uint32_t>(i));
    }
    std::uint32_t best = kNoSiteIndex;
    int best_d = kLotReach + 1;
    const int x0 = std::max(0, from.x - kLotReach) / kCell, x1 = std::min(w - 1, from.x + kLotReach) / kCell;
    const int y0 = std::max(0, from.y - kLotReach) / kCell, y1 = std::min(h - 1, from.y + kLotReach) / kCell;
    for (int cy = y0; cy <= y1; ++cy)
        for (int cx = x0; cx <= x1; ++cx)
            for (std::uint32_t i : cache.roadside_cells[static_cast<std::size_t>(cy) * cache.roadside_cols + cx]) {
                const int d = chebyshev(lots[i], from);
                if ((d < best_d || (d == best_d && best != kNoSiteIndex && i < best)) && free_lot(s, lots[i])) {
                    best_d = d;
                    best = i;
                }
            }
    if (best == kNoSiteIndex) return std::nullopt;
    return lots[best];
}

void note_refusal(WorldState& s, std::string_view why) {
    auto& m = s.modern;
    if (!m.active() || why != kNoLotReason) return;
    if (m.lot_refusals_today < std::numeric_limits<std::uint16_t>::max()) ++m.lot_refusals_today;
    ++m.lot_extensions_owed;
}

bool extend_street(WorldState& s, AgentId builder, Vec2i* paved_at) {
    auto& m = s.modern;
    if (!m.active()) return false;
    const Cores cores = district_cores(s);
    const std::size_t own = builder != kNoAgent && !cores.centre.empty() ? district_index(s, builder) : 0;
    Vec2i centre = s.world.plaza();
    if (!cores.centre.empty()) {
        if (const Building* market = s.world.building(m.districts[own].market)) centre = market->pos;
    } else if (const Building* hall = s.world.building(m.town_hall)) {
        centre = hall->pos;
    }
    auto in_other_core = [&](Vec2i p) {
        for (std::size_t d = 0; d < cores.centre.size(); ++d)
            if (d != own && chebyshev(p, cores.centre[d]) <= cores.radius) return true;
        return false;
    };

    struct End {
        int distance;
        Vec2i at, ahead;
    };
    std::vector<End> ends;
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (!paved(s, p)) continue;
            int n = 0;
            Vec2i from{};
            for (Vec2i q : {offset(p, 1, 0), offset(p, -1, 0), offset(p, 0, 1), offset(p, 0, -1)})
                if (paved(s, q)) {
                    ++n;
                    from = q;
                }
            if (n == 1) ends.push_back({chebyshev(p, centre), p, offset(p, p.x - from.x, p.y - from.y)});
        }
    std::ranges::sort(ends, {}, [](const End& e) { return std::tuple{e.distance, e.at.y, e.at.x}; });
    for (const End& e : ends) {
        if (!s.world.in_bounds(e.ahead) || in_other_core(e.ahead)) continue;
        Tile& t = s.world.at(e.ahead);
        if (t.terrain != Terrain::Grass || t.building != kNoBuilding) continue;
        s.ledger.imported[idx(Resource::Stone)] += kRoadStone;
        s.ledger.transformed[idx(Resource::Stone)] += kRoadStone;
        t.road = kPaved;
        m.lot_extensions_owed = std::max(0, m.lot_extensions_owed - 1);
        if (paved_at) *paved_at = e.ahead;
        return true;
    }
    return false;
}

std::int64_t labour_price(const WorldState&) { return (kBuilderWage + kBuilderShiftLabour - 1) / kBuilderShiftLabour; }

std::int64_t home_bill(const WorldState& s, BuildingKind k) {
    const BuildingSpec cost = row_of(k).cost;
    return static_cast<std::int64_t>(cost.wood) * material_price(s, Material::Wood) +
           static_cast<std::int64_t>(cost.stone) * material_price(s, Material::Stone) +
           static_cast<std::int64_t>(cost.brick) * material_price(s, Material::Brick) + static_cast<std::int64_t>(cost.labour) * labour_price(s);
}

bool home_kind_buildable(const WorldState& s, BuildingKind k) {
    if (k == BuildingKind::House) return true;
    return s.modern.active() && s.cfg.modern.housing && (k == BuildingKind::HouseSmall || k == BuildingKind::Townhouse || k == BuildingKind::Apartment);
}

Validation home_afford_check(const WorldState& s, AgentId a, BuildingKind k) {
    const std::int64_t bill = home_bill(s, k), living = living_reserve(s, a), money = s.modern.people[a].money;
    if (money >= bill + living) return {};
    return {false, std::format("a {} costs about {} reais, and you need {} more to live on; you have {}", to_string(k), bill, living, money)};
}

namespace {

// A block is let flat by flat; a household never builds one for itself.
BuildingKind choose_family_home(const WorldState& s, AgentId a, int need) {
    std::optional<BuildingKind> fits, largest;
    int fits_cap = std::numeric_limits<int>::max(), largest_cap = 0;
    for (BuildingKind k : kHomeKinds) {
        if (k == BuildingKind::Apartment || !home_kind_buildable(s, k) || !home_afford_check(s, a, k).ok) continue;
        const BuildingRow& row = row_of(k);
        const int cap = row.residents / row.flats;
        if (cap >= need && cap < fits_cap) {
            fits_cap = cap;
            fits = k;
        }
        if (cap > largest_cap) {
            largest_cap = cap;
            largest = k;
        }
    }
    return fits.value_or(largest.value_or(BuildingKind::House));
}

// home_seekers counted once per tick for every observer; the cache is reset at the start of each step.
int home_seekers_now(const WorldState& s) {
    auto& cache = s.modern.spot_cache;
    const auto tick = static_cast<std::int64_t>(s.now());
    if (cache.tick != tick) {
        cache = ProductionSpotCache{};
        cache.tick = tick;
    }
    if (cache.home_seekers < 0) cache.home_seekers = home_seekers(s);
    return cache.home_seekers;
}

// A site whose investor is gone or cannot pay any more would otherwise hold back every block after it.
const Building* apartment_under_way(const WorldState& s) {
    if (auto& c = s.modern.observe; c.on) {
        if (!c.apartment) {
            c.apartment = true;
            const auto& all = s.world.buildings();
            for (std::size_t i = 0; i < all.size(); ++i)
                if (!all[i].complete && all[i].kind == BuildingKind::Apartment && site_fundable(s, all[i])) {
                    c.apartment_site = static_cast<std::uint32_t>(i + 1);
                    break;
                }
        }
        return c.apartment_site ? &s.world.buildings()[c.apartment_site - 1] : nullptr;
    }
    for (const auto& b : s.world.buildings())
        if (!b.complete && b.kind == BuildingKind::Apartment && site_fundable(s, b)) return &b;
    return nullptr;
}

// Whether `a` may lay out a `k` now, lot aside: an adult, the kind allowed and affordable, and for a block no fundable
// block under way and enough people looking for a home.
bool home_kind_open(const WorldState& s, AgentId a, BuildingKind k) {
    if (s.pop.stage(a) < LifeStage::Adult || !home_kind_buildable(s, k) || !home_afford_check(s, a, k).ok) return false;
    return k != BuildingKind::Apartment || (apartment_under_way(s) == nullptr && home_seekers_now(s) >= kApartmentSeekers);
}

bool owns_block(const Population& pop, AgentId a, const Building& b) {
    return b.owner != kNoAgent && (b.owner == a || (pop.partner[a] != kNoAgent && b.owner == pop.partner[a]));
}

bool lives_in(const Population& pop, AgentId x, BuildingId home, std::uint8_t flat) {
    return x != kNoAgent && x < pop.size() && pop.alive[x] && pop.home[x] == home && pop.flat[x] == flat;
}

bool owner_household_in(const WorldState& s, BuildingId home, std::uint8_t flat) {
    const Building* b = s.world.building(home);
    if (!b || b->owner == kNoAgent || b->owner >= s.pop.size()) return false;
    return lives_in(s.pop, b->owner, home, flat) || lives_in(s.pop, s.pop.partner[b->owner], home, flat);
}

// The nearest empty flat that is not let: in a block of `a`'s household (rent-free), or else one `a` can rent.
std::optional<std::size_t> nearest_flat(const WorldState& s, AgentId a, const std::vector<int>& living, const std::vector<std::uint32_t>& slot,
                                        bool own) {
    const auto& m = s.modern;
    if (!m.active()) return std::nullopt;
    std::optional<std::size_t> best;
    std::tuple<int, BuildingId, std::uint8_t> best_key{};
    for (std::size_t i = 0; i < m.leases.size(); ++i) {
        const Lease& l = m.leases[i];
        const Building& block = *s.world.building(l.building);
        if (l.live || living[slot[l.building] + l.flat] > 0 || owns_block(s.pop, a, block) != own) continue;
        if (!own && regime_social_block(s, l.building)) continue;
        if (!own && m.people[a].money < kFlatDepositRents * l.rent) continue;
        const auto key = std::tuple{chebyshev(block.pos, s.pop.pos[a]), l.building, l.flat};
        if (!best || key < best_key) {
            best = i;
            best_key = key;
        }
    }
    return best;
}

}  // namespace

namespace {

// who_moves_with(s, a).size(), from the residents of each flat while the observe cache is on.
int movers(const WorldState& s, AgentId a) {
    auto& c = s.modern.observe;
    if (!c.on) return static_cast<int>(who_moves_with(s, a).size());
    const auto& pop = s.pop;
    auto key = [](BuildingId home, std::uint8_t flat) { return static_cast<std::uint64_t>(home) << 8 | flat; };
    if (!c.households) {
        c.households = true;
        for (AgentId m = 0; m < pop.size(); ++m)
            if (pop.alive[m]) c.household[key(pop.home[m], pop.flat[m])].push_back(m);
    }
    const auto it = c.household.find(key(pop.home[a], pop.flat[a]));
    if (it == c.household.end()) return 0;
    int n = 0;
    for (AgentId m : it->second)
        n += m == a || m == pop.partner[a] || (pop.stage(m) < LifeStage::Adult && (pop.mother[m] == a || pop.father[m] == a));
    return n;
}

bool owns_small_home_site(const WorldState& s, AgentId a) {
    auto has = [&](const Building& b) { return !b.complete && b.owner == a && row_of(b.kind).family == Family::Housing && row_of(b.kind).flats < 2; };
    if (!s.modern.observe.on) return std::ranges::any_of(s.world.buildings(), has);
    const auto& all = s.world.buildings();
    for (std::uint32_t i : owned_sites(s, a))
        if (has(all[i])) return true;
    return false;
}

}  // namespace

BuildingKind choose_home_kind(const WorldState& s, AgentId a) { return choose_family_home(s, a, movers(s, a) + 1); }

void observe_homes(const WorldState& s, AgentId a, ModernView& v) {
    if (!s.modern.active()) return;
    bool any = false;
    for (std::size_t i = 0; i < kHomeKinds.size(); ++i) {
        const BuildingKind k = kHomeKinds[i];
        v.home_bill[i] = home_bill(s, k);
        v.can_build_home[i] = home_kind_open(s, a, k);
        any = any || v.can_build_home[i];
    }
    if (!any) return;
    if (owns_small_home_site(s, a) || !housing_lot(s, s.pop.pos[a])) {
        v.can_build_home.fill(false);
        return;
    }
    v.home_choice = choose_home_kind(s, a);
}

namespace {

bool private_home_site(const WorldState& s, const Building& site) {
    return s.modern.active() && row_of(site.kind).family == Family::Housing && site.owner != kNoAgent && site.owner < s.modern.people.size() &&
           s.pop.alive[site.owner];
}

}  // namespace

int pay_site_labour(WorldState& s, const Building& site, int units) {
    if (units <= 0 || !private_home_site(s, site)) return units;
    const std::int64_t price = labour_price(s);
    std::int64_t& purse = s.modern.people[site.owner].money;
    const int paid = static_cast<int>(std::min<std::int64_t>(units, std::max<std::int64_t>(0, purse) / price));
    purse -= paid * price;
    s.modern.town.treasury += paid * price;
    return paid;
}

bool site_labour_payable(const WorldState& s, const Building& site) {
    return !private_home_site(s, site) || s.modern.people[site.owner].money >= labour_price(s);
}

namespace {

// `need` is who would move plus one, or -1 to count them.
bool crowded(const WorldState& s, AgentId a, int residents_here, int grown_at_home, std::optional<BuildingKind> next, int need) {
    const BuildingId home = s.pop.home[a];
    if (!s.modern.active() || home == kNoBuilding) return false;
    const int capacity = home_capacity(s, home);
    if (residents_here >= capacity - 2 && grown_at_home > 0) return true;
    if (residents_here < capacity) return false;
    if (!next) {
        const BuildingKind chosen = need < 0 ? choose_home_kind(s, a) : choose_family_home(s, a, need);
        if (!home_kind_buildable(s, chosen) || !home_afford_check(s, a, chosen).ok) return false;
        next = chosen;
    }
    const BuildingRow& row = row_of(*next);
    return row.residents / row.flats > capacity;
}

}  // namespace

bool home_crowded(const WorldState& s, AgentId a, int residents_here, int grown_at_home, std::optional<BuildingKind> next) {
    return crowded(s, a, residents_here, grown_at_home, next, -1);
}

bool home_crowded(const WorldState& s, AgentId a, std::optional<BuildingKind> next) {
    const auto& pop = s.pop;
    const BuildingId home = pop.home[a];
    if (home == kNoBuilding) return false;
    int grown = 0;
    for (AgentId m = 0; m < pop.size(); ++m)
        grown += pop.alive[m] && m != a && m != pop.partner[a] && pop.home[m] == home && pop.flat[m] == pop.flat[a] && pop.stage(m) >= LifeStage::Adult;
    return home_crowded(s, a, residents(s, home, pop.flat[a]), grown, next);
}

namespace {

// Calls `seeker` for every homeless adult and every adult whose home is crowded.
template <class Seeker>
void for_each_home_seeker(const WorldState& s, Seeker&& seeker) {
    const auto& pop = s.pop;
    const std::vector<std::uint32_t> slot = flat_slots(s.world);
    std::vector<int> living(slot.back(), 0), grown(slot.back(), 0), kids(pop.size(), 0);
    auto same_flat = [&](AgentId x, AgentId y) { return pop.home[x] == pop.home[y] && pop.flat[x] == pop.flat[y]; };
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a] || pop.home[a] == kNoBuilding) continue;
        const std::uint32_t k = slot[pop.home[a]] + pop.flat[a];
        ++living[k];
        if (pop.stage(a) >= LifeStage::Adult) {
            ++grown[k];
            continue;
        }
        for (AgentId p : {pop.mother[a], pop.father[a]})
            if (p != kNoAgent && p < pop.size() && same_flat(p, a)) ++kids[p];
    }
    // Same counts as home_crowded(s, a) and who_moves_with, in one pass over the town.
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a] || pop.stage(a) < LifeStage::Adult) continue;
        if (pop.home[a] == kNoBuilding) {
            seeker(a);
            continue;
        }
        const AgentId p = pop.partner[a];
        const bool partner_here = p != kNoAgent && pop.alive[p] && same_flat(p, a);
        const std::uint32_t k = slot[pop.home[a]] + pop.flat[a];
        const int others = grown[k] - 1 - (partner_here && pop.stage(p) >= LifeStage::Adult ? 1 : 0);
        if (crowded(s, a, living[k], others, std::nullopt, 2 + (partner_here ? 1 : 0) + kids[a])) seeker(a);
    }
}

}  // namespace

int home_seekers(const WorldState& s) {
    int n = 0;
    for_each_home_seeker(s, [&n](AgentId) { ++n; });
    return n;
}

std::vector<AgentId> home_seekers_by_need(const WorldState& s) {
    std::vector<std::tuple<bool, std::int64_t, AgentId>> keyed;
    for_each_home_seeker(s, [&](AgentId a) { keyed.emplace_back(s.pop.home[a] != kNoBuilding, household_pay(s, a), a); });
    std::ranges::sort(keyed);
    std::vector<AgentId> out;
    out.reserve(keyed.size());
    for (const auto& k : keyed) out.push_back(std::get<2>(k));
    return out;
}

Validation apartment_start_check(const WorldState& s, AgentId a) {
    if (const Building* b = apartment_under_way(s))
        return {false, std::format("a {} is already being built at ({},{})", to_string(b->kind), b->pos.x, b->pos.y)};
    if (home_seekers(s) < kApartmentSeekers) return {false, std::string(kFewSeekersReason)};
    return home_afford_check(s, a, BuildingKind::Apartment);
}

const std::vector<Lease>& leases(const WorldState& s) { return s.modern.leases; }

void open_flats(WorldState& s, const Building& block) {
    const BuildingRow& row = row_of(block.kind);
    if (!s.modern.active() || !s.cfg.modern.housing || row.flats < 2) return;
    const std::int64_t days = static_cast<std::int64_t>(row.flats) * s.cfg.modern.rent_payback_days;
    const std::int64_t rent = (home_bill(s, block.kind) + days - 1) / days;
    for (std::uint8_t f = 0; f < row.flats; ++f) {
        Lease l;
        l.building = block.id;
        l.flat = f;
        l.rent = rent;
        l.since_day = s.world.clock.day();
        s.modern.leases.push_back(l);
    }
    ++s.modern.housing.blocks_built;
}

std::optional<std::size_t> free_flat(const WorldState& s, AgentId a, const std::vector<int>& living, const std::vector<std::uint32_t>& slot) {
    return nearest_flat(s, a, living, slot, false);
}

std::optional<std::size_t> own_flat(const WorldState& s, AgentId a, const std::vector<int>& living, const std::vector<std::uint32_t>& slot) {
    return nearest_flat(s, a, living, slot, true);
}

void sign_lease(WorldState& s, std::size_t lease, AgentId tenant) {
    Lease& l = s.modern.leases[lease];
    l.tenant = tenant;
    l.live = true;
    l.unpaid_days = 0;
    l.since_day = s.world.clock.day();
    ++s.modern.housing.leases_signed;
    const Building& block = *s.world.building(l.building);
    s.emit(SimEvent{s.now(), EventKind::LeaseSigned, tenant, block.owner, Resource::Count, static_cast<std::int32_t>(l.rent), block.pos, l.building,
                    std::format("flat {}", l.flat)});
}

AgentId flat_head(const WorldState& s, BuildingId home, std::uint8_t flat) {
    const Building* b = s.world.building(home);
    if (!b) return kNoAgent;
    if (row_of(b->kind).flats < 2) return b->owner;
    const auto& pop = s.pop;
    auto lives_here = [&](AgentId x) { return x != kNoAgent && x < pop.size() && pop.alive[x] && pop.home[x] == home && pop.flat[x] == flat; };
    for (const Lease& l : s.modern.leases)
        if (l.live && l.building == home && l.flat == flat && lives_here(l.tenant)) return l.tenant;
    for (AgentId x = 0; x < pop.size(); ++x)
        if (lives_here(x) && pop.stage(x) >= LifeStage::Adult) return x;
    return kNoAgent;
}

void housing_daily(WorldState& s) {
    auto& m = s.modern;
    if (!m.active()) return;
    m.housing_days.push_back(housing_day(s));
    m.housing.home_seekers_peak = std::max(m.housing.home_seekers_peak, m.housing_days.back().home_seekers);
    // observe_homes hides a Build that would find no lot, so the need for a street is counted here, not by refusals.
    int no_lot = 0;
    for_each_home_seeker(s, [&](AgentId a) {
        const bool can_pay = std::ranges::any_of(kHomeKinds, [&](BuildingKind k) { return home_kind_open(s, a, k); });
        if (can_pay && !housing_lot(s, s.pop.pos[a])) ++no_lot;
    });
    m.lot_extensions_owed = std::max(m.lot_extensions_owed, no_lot);
    auto& pop = s.pop;
    auto close = [](Lease& l) {
        l.live = false;
        l.tenant = kNoAgent;
        l.unpaid_days = 0;
    };
    std::vector<std::uint32_t> slot;
    std::vector<int> living;
    for (std::size_t i = 0; i < m.leases.size(); ++i) {
        Lease& l = m.leases[i];
        if (owner_household_in(s, l.building, l.flat)) {
            if (l.live) close(l);
            continue;
        }
        if (!l.live) {
            // A household left in a block that is no longer its own starts paying rent.
            if (slot.empty()) {
                slot = flat_slots(s.world);
                living.assign(slot.back(), 0);
                for (AgentId x = 0; x < pop.size(); ++x)
                    if (pop.alive[x] && pop.home[x] != kNoBuilding) ++living[slot[pop.home[x]] + pop.flat[x]];
            }
            if (living[slot[l.building] + l.flat] == 0) continue;
            const AgentId head = flat_head(s, l.building, l.flat);
            if (head == kNoAgent) continue;
            sign_lease(s, i, head);
        }
        AgentId tenant = flat_head(s, l.building, l.flat);
        for (AgentId x = 0; tenant == kNoAgent && x < pop.size(); ++x)
            if (pop.alive[x] && pop.home[x] == l.building && pop.flat[x] == l.flat) tenant = x;
        if (tenant == kNoAgent) {
            close(l);
            continue;
        }
        l.tenant = tenant;
        const bool social = regime_social_block(s, l.building);
        const std::int64_t rent = social ? social_rent(s, tenant) : l.rent;
        // The household pays: the tenant first, then a partner living in the same flat.
        std::int64_t& purse = m.people[tenant].money;
        const AgentId partner = pop.partner[tenant];
        std::int64_t* other = partner != kNoAgent && pop.alive[partner] && pop.home[partner] == l.building && pop.flat[partner] == l.flat
                                  ? &m.people[partner].money
                                  : nullptr;
        const std::int64_t own = std::clamp<std::int64_t>(purse, 0, rent);
        if (own + (other ? std::max<std::int64_t>(0, *other) : 0) >= rent) {
            purse -= own;
            if (other) *other -= rent - own;
            const AgentId owner = s.world.building(l.building)->owner;
            if (social) {
                regime_to_public(s, rent);
                m.regime.counters.social_rent += rent;
            } else if (owner != kNoAgent && owner < pop.size() && pop.alive[owner]) {
                m.people[owner].money += rent;
            } else {
                m.town.treasury += rent;
            }
            m.housing.rent_paid += rent;
            l.unpaid_days = 0;
            continue;
        }
        if (++l.unpaid_days < s.cfg.modern.evict_after_days) continue;
        for (AgentId x = 0; x < pop.size(); ++x)
            if (pop.alive[x] && pop.home[x] == l.building && pop.flat[x] == l.flat) {
                pop.home[x] = kNoBuilding;
                pop.flat[x] = 0;
            }
        ++m.housing.evictions;
        const Building& block = *s.world.building(l.building);
        s.emit(SimEvent{s.now(), EventKind::Evicted, tenant, block.owner, Resource::Count, l.unpaid_days, block.pos, l.building,
                        std::format("flat {}", l.flat)});
        close(l);
    }
}

void hand_over_blocks(WorldState& s, AgentId from, AgentId to, bool with_sites) {
    if (!s.modern.active()) return;
    for (auto& b : s.world.buildings())
        if (b.owner == from && (b.complete || with_sites) && row_of(b.kind).flats > 1) b.owner = to;
}

int homeless_adults(const WorldState& s) {
    int n = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) n += s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.pop.home[a] == kNoBuilding;
    return n;
}

double mean_rent(const WorldState& s) {
    std::int64_t rent = 0;
    int let = 0;
    for (const Lease& l : s.modern.leases)
        if (l.live) {
            rent += l.rent;
            ++let;
        }
    return let == 0 ? 0.0 : static_cast<double>(rent) / let;
}

HousingDay housing_day(const WorldState& s) {
    HousingDay d;
    d.day = s.world.clock.day();
    const std::vector<std::uint32_t> slot = flat_slots(s.world);
    std::vector<int> living(slot.back(), 0);
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.home[a] != kNoBuilding) ++living[slot[s.pop.home[a]] + s.pop.flat[a]];
    for (const auto& b : s.world.buildings()) {
        const BuildingRow& row = row_of(b.kind);
        if (!b.complete || row.family != Family::Housing) continue;
        if (const auto k = std::ranges::find(kHomeKinds, b.kind); k != kHomeKinds.end()) ++d.homes[static_cast<std::size_t>(k - kHomeKinds.begin())];
        const int per_flat = home_capacity(s, b.id);
        d.capacity += per_flat * row.flats;
        for (std::uint32_t k = slot[b.id]; k < slot[b.id + 1]; ++k) {
            d.residents += living[k];
            d.over_capacity += std::max(0, living[k] - per_flat);
        }
    }
    d.homeless = homeless_adults(s);
    d.home_seekers = home_seekers(s);
    d.flats = static_cast<std::int32_t>(s.modern.leases.size());
    for (const Lease& l : s.modern.leases) d.flats_let += l.live;
    d.mean_rent = mean_rent(s);
    return d;
}

nlohmann::json housing_json(const WorldState& s) {
    const auto& m = s.modern;
    auto by_kind = [](const std::array<std::int32_t, kHomeKinds.size()>& n) {
        nlohmann::json out = nlohmann::json::object();
        for (std::size_t i = 0; i < kHomeKinds.size(); ++i) out[std::string(to_string(kHomeKinds[i]))] = n[i];
        return out;
    };
    const HousingDay now = housing_day(s);
    nlohmann::json days = nlohmann::json::array();
    double over = 0.0, homeless = 0.0;
    int window = 0;
    for (const HousingDay& d : m.housing_days) {
        days.push_back({{"day", d.day}, {"homes", by_kind(d.homes)}, {"capacity", d.capacity}, {"residents", d.residents},
                        {"over_capacity", d.over_capacity}, {"homeless", d.homeless}, {"home_seekers", d.home_seekers},
                        {"flats", d.flats}, {"flats_let", d.flats_let}, {"mean_rent", d.mean_rent}});
        if (d.day < 10 || d.day > 59) continue;
        over += d.over_capacity;
        homeless += d.homeless;
        ++window;
    }
    auto mean = [&](double sum) { return window == 0 ? nlohmann::json() : nlohmann::json(sum / window); };
    const auto& c = m.housing;
    return {{"homes", by_kind(now.homes)},
            {"flats", now.flats},
            {"flats_let", now.flats_let},
            {"blocks_built", c.blocks_built},
            {"leases_signed", c.leases_signed},
            {"evictions", c.evictions},
            {"rent_paid", c.rent_paid},
            {"mean_rent", now.mean_rent},
            {"homeless_adults", now.homeless},
            {"home_seekers", now.home_seekers},
            {"home_seekers_peak", c.home_seekers_peak},
            {"days", days},
            {"days_10_59", window},
            {"over_capacity_mean_10_59", mean(over)},
            {"homeless_mean_10_59", mean(homeless)},
            {"crowding_mean_10_59", mean(over + homeless)},
            {"lot_refusals_recent", m.lot_refusals_recent()},
            {"lot_extensions_owed", m.lot_extensions_owed}};
}

AgentId assign_new_home(WorldState& s, Building& site, AgentId by) {
    auto& pop = s.pop;
    const Vec2i spot = site.pos;
    const AgentId payer = site.owner;
    if (s.modern.active() && payer != kNoAgent && payer < pop.size() && pop.alive[payer] &&
        (pop.home[payer] == kNoBuilding || home_crowded(s, payer, site.kind))) {
        move_household(s, payer, site.id);
        return payer;
    }
    AgentId taker = kNoAgent;
    for (AgentId c : {by, site.owner})
        if (taker == kNoAgent && c != kNoAgent && pop.alive[c] && pop.home[c] == kNoBuilding) taker = c;
    if (taker == kNoAgent) {
        int best = kPerceptionRadius + 1;
        s.grid.for_each_in_radius(spot, kPerceptionRadius, [&](AgentId c) {
            const int dist = chebyshev(pop.pos[c], spot);
            if (pop.alive[c] && pop.home[c] == kNoBuilding && pop.stage(c) >= LifeStage::Adult && (dist < best || (dist == best && c < taker))) {
                best = dist;
                taker = c;
            }
        });
    }
    const AgentId founder = site.owner;
    if (taker == kNoAgent && founder != kNoAgent && pop.alive[founder] && pop.home[founder] != kNoBuilding &&
        residents(s, pop.home[founder], pop.flat[founder]) >= std::max(2, home_capacity(s, pop.home[founder]) - 2))
        taker = founder;
    if (taker != kNoAgent) move_household(s, taker, site.id);
    return taker;
}

}  // namespace ase
