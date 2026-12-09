#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "cognition/cognition.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/demography.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"
#include "world/buildings.hpp"

using namespace ase;

namespace {

std::unique_ptr<Simulation> make_sim(bool modern, std::uint64_t seed = 42) {
    auto cfg = test::small_config(10, seed);
    if (modern) cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

BuildingId place(WorldState& s, BuildingKind kind) {
    for (int y = 2; y < s.world.height() - 2; ++y)
        for (int x = 2; x < s.world.width() - 2; ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (s.world.at(p).building == kNoBuilding && s.world.at(p).terrain == Terrain::Grass)
                return s.world.add_building(kind, p, kNoAgent, s.now());
        }
    return kNoBuilding;
}

std::vector<AgentId> adults(const WorldState& s) {
    std::vector<AgentId> out;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult) out.push_back(a);
    return out;
}

void live_in(WorldState& s, AgentId a, BuildingId home, std::uint8_t flat = 0) {
    s.pop.home[a] = home;
    s.pop.flat[a] = flat;
}

}  // namespace

TEST(Housing, CapacityComesFromTheHomeInTheModernVillage) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    ASSERT_TRUE(s.modern.active());
    const BuildingId small = place(s, BuildingKind::HouseSmall);
    ASSERT_NE(small, kNoBuilding);
    EXPECT_EQ(home_capacity(s, small), 3);
    EXPECT_EQ(home_capacity(s, place(s, BuildingKind::Townhouse)), 8);
    EXPECT_EQ(home_capacity(s, place(s, BuildingKind::Apartment)), 4);
    EXPECT_EQ(home_capacity(s, kNoBuilding), s.cfg.life.household_cap);

    AgentId w = kNoAgent, m = kNoAgent, third = kNoAgent;
    for (AgentId a : adults(s)) {
        if (s.pop.sex[a] == Sex::Female && w == kNoAgent && wanted_children(s.cfg.simulation.seed, a) > 0) w = a;
        else if (s.pop.sex[a] == Sex::Male && m == kNoAgent) m = a;
        else if (third == kNoAgent) third = a;
    }
    ASSERT_NE(w, kNoAgent);
    ASSERT_NE(m, kNoAgent);
    ASSERT_NE(third, kNoAgent);
    for (AgentId x : {w, m})
        if (AgentId old = s.pop.partner[x]; old != kNoAgent) s.pop.partner[old] = kNoAgent;
    s.pop.partner[w] = m;
    s.pop.partner[m] = w;
    s.pop.age_years[w] = 25.0f;
    s.pop.pregnant_since[w] = kNever;
    s.pop.needs[w] = Needs{};
    s.pop.needs[m] = Needs{};
    live_in(s, w, small);
    live_in(s, m, small);
    s.world.building(small)->storage[idx(Resource::Food)] = 10;
    EXPECT_EQ(conception_gate(s, w, 0), ConceptionGate::Ok);
    live_in(s, third, small);
    EXPECT_EQ(residents(s, small), 3);
    EXPECT_EQ(conception_gate(s, w, 0), ConceptionGate::HouseFull);
}

TEST(Housing, EstablishedVillageKeepsTheGlobalCap) {
    auto sim = make_sim(false);
    auto& s = sim->state();
    ASSERT_FALSE(s.modern.active());
    BuildingId house = kNoBuilding;
    for (AgentId a = 0; a < s.pop.size() && house == kNoBuilding; ++a) house = s.pop.home[a];
    ASSERT_NE(house, kNoBuilding);
    EXPECT_EQ(home_capacity(s, house), s.cfg.life.household_cap);
    EXPECT_EQ(home_capacity(s, place(s, BuildingKind::HouseSmall)), s.cfg.life.household_cap);
    EXPECT_EQ(home_capacity(s, kNoBuilding), s.cfg.life.household_cap);
}

TEST(Housing, TwoHouseholdsInOneBlockAreCountedPerFlat) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    const BuildingId block = place(s, BuildingKind::Apartment);
    ASSERT_NE(block, kNoBuilding);
    const auto people = adults(s);
    ASSERT_GE(people.size(), 3u);
    live_in(s, people[0], block, 0);
    live_in(s, people[1], block, 0);
    live_in(s, people[2], block, 3);
    EXPECT_EQ(residents(s, block, 0), 2);
    EXPECT_EQ(residents(s, block, 3), 1);
    EXPECT_EQ(residents(s, block, 1), 0);

    const auto batch = observation_batch(s);
    for (AgentId a : {people[0], people[2]}) {
        const auto scanned = observe(s, a, Trigger::Idle, ObservationLimits{});
        const auto batched = observe(s, a, Trigger::Idle, ObservationLimits{}, &batch);
        EXPECT_EQ(scanned.household, residents(s, block, s.pop.flat[a]));
        EXPECT_EQ(batched.household, scanned.household);
        EXPECT_EQ(batched.grown_at_home, scanned.grown_at_home);
        EXPECT_EQ(scanned.household_cap, 4);
    }
}

TEST(Housing, AMoveCarriesTheFlatAndLeavingTheBlockClearsIt) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    const BuildingId block = place(s, BuildingKind::Apartment);
    const BuildingId house = place(s, BuildingKind::House);
    const auto people = adults(s);
    ASSERT_GE(people.size(), 1u);
    const AgentId a = people[0];
    const auto moved = move_household(s, a, block, 3);
    ASSERT_FALSE(moved.empty());
    for (AgentId x : moved) {
        EXPECT_EQ(s.pop.home[x], block);
        EXPECT_EQ(s.pop.flat[x], 3);
    }
    EXPECT_EQ(s.world.building(block)->owner, kNoAgent);
    for (AgentId x : move_household(s, a, house)) {
        EXPECT_EQ(s.pop.home[x], house);
        EXPECT_EQ(s.pop.flat[x], 0);
    }
    EXPECT_EQ(s.world.building(house)->owner, a);
}

TEST(Housing, FlatSurvivesASnapshot) {
    auto sim = make_sim(true, 3);
    auto& s = sim->state();
    const BuildingId block = place(s, BuildingKind::Apartment);
    const auto people = adults(s);
    ASSERT_FALSE(people.empty());
    const auto flat0 = state_hash(s);
    live_in(s, people[0], block, 0);
    const auto in_flat0 = state_hash(s);
    live_in(s, people[0], block, 3);
    const auto before = state_hash(s);
    EXPECT_NE(before, in_flat0);
    EXPECT_NE(in_flat0, flat0);
    const auto path = test::temp_dir("housing-snap") / "s.snap";
    sim->save(path);
    auto other = make_sim(false, 99);
    other->load(path);
    EXPECT_EQ(other->state().pop.flat[people[0]], 3);
    EXPECT_EQ(other->state().pop.home[people[0]], block);
    EXPECT_EQ(state_hash(other->state()), before);
}

TEST(Housing, AMoveLeavesTheHouseholdOfAnotherFlatBehind) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    const BuildingId block = place(s, BuildingKind::Apartment);
    const BuildingId house = place(s, BuildingKind::House);
    const auto people = adults(s);
    ASSERT_GE(people.size(), 2u);
    const AgentId a = people[0], next_door = people[1];
    for (AgentId x : {a, next_door})
        if (AgentId old = s.pop.partner[x]; old != kNoAgent) s.pop.partner[old] = kNoAgent;
    // Partners on paper, so only the flat keeps the neighbour out of the move.
    s.pop.partner[a] = next_door;
    s.pop.partner[next_door] = a;
    live_in(s, a, block, 1);
    live_in(s, next_door, block, 2);
    const auto moved = move_household(s, a, house);
    EXPECT_EQ(std::count(moved.begin(), moved.end(), next_door), 0);
    EXPECT_EQ(s.pop.home[a], house);
    EXPECT_EQ(s.pop.home[next_door], block);
    EXPECT_EQ(s.pop.flat[next_door], 2);
}

TEST(Housing, ASnapshotWithAFlatTheHomeDoesNotHaveIsRejected) {
    auto sim = make_sim(true, 5);
    auto& s = sim->state();
    const BuildingId house = place(s, BuildingKind::House);
    const auto people = adults(s);
    ASSERT_FALSE(people.empty());
    live_in(s, people[0], house, 2);
    const auto path = test::temp_dir("housing-bad-flat") / "s.snap";
    sim->save(path);
    auto other = make_sim(false, 99);
    EXPECT_THROW(other->load(path), std::runtime_error);
}

namespace {

Vec2i tile(int x, int y) { return Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)}; }

std::array<Vec2i, 4> sides(Vec2i p) { return {tile(p.x + 1, p.y), tile(p.x - 1, p.y), tile(p.x, p.y + 1), tile(p.x, p.y - 1)}; }

bool paved(const WorldState& s, Vec2i p) { return s.world.in_bounds(p) && s.world.at(p).road == kPaved; }

bool road_next_to(const WorldState& s, Vec2i p) {
    for (Vec2i n : sides(p))
        if (s.world.in_bounds(n) && s.world.at(n).road != kNoRoad) return true;
    return false;
}

bool open_grass(const WorldState& s, Vec2i p) {
    return s.world.in_bounds(p) && s.world.at(p).terrain == Terrain::Grass && s.world.at(p).building == kNoBuilding;
}

struct StreetEnd {
    Vec2i end, ahead;
};

// Paved tiles with exactly one paved neighbour, and the tile straight on, away from that neighbour.
std::vector<StreetEnd> street_ends(const WorldState& s) {
    std::vector<StreetEnd> out;
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) {
            const Vec2i p = tile(x, y);
            if (!paved(s, p)) continue;
            int n = 0;
            Vec2i from{};
            for (Vec2i q : sides(p))
                if (paved(s, q)) {
                    ++n;
                    from = q;
                }
            if (n == 1) out.push_back({p, tile(2 * x - from.x, 2 * y - from.y)});
        }
    return out;
}

std::vector<Vec2i> paved_tiles(const WorldState& s) {
    std::vector<Vec2i> out;
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x)
            if (paved(s, tile(x, y))) out.push_back(tile(x, y));
    return out;
}

void flood(WorldState& s, Vec2i p) {
    Tile& t = s.world.at(p);
    if (const Resource r = terrain_resource(t.terrain); r != Resource::Count) s.ledger.consumed[idx(r)] += t.amount;
    t.terrain = Terrain::Water;
    t.amount = 0;
    t.capacity = 0;
}

void flood_every_end_but(WorldState& s, Vec2i keep) {
    for (const auto& e : street_ends(s))
        if (!(e.end == keep) && open_grass(s, e.ahead)) flood(s, e.ahead);
}

Decision build_house() {
    Decision d;
    d.action = ActionType::Build;
    d.build_kind = BuildingKind::House;
    return d;
}

void give_wood(WorldState& s, AgentId a) {
    s.pop.inventory[a][idx(Resource::Wood)] = static_cast<std::uint16_t>(s.pop.inventory[a][idx(Resource::Wood)] + 5);
    s.ledger.imported[idx(Resource::Wood)] += 5;
}

void run_action(WorldState& s, AgentId a, const Decision& d) {
    begin_action(s, a, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 400 && s.pop.action[a].type == d.action; ++i) tick_actions(s, ready);
}

AgentId builder_of(WorldState& s) {
    for (AgentId a : adults(s))
        if (s.modern.people[a].job == Occupation::Builder) return a;
    for (AgentId a : adults(s))
        if (s.modern.people[a].job != Occupation::Shopkeeper) {
            s.modern.people[a].job = Occupation::Builder;
            return a;
        }
    return kNoAgent;
}

// One Builder shift in working hours; returns what the shift did.
std::string builder_shift(WorldState& s, AgentId builder) {
    s.world.clock.tick = (s.now() / kTicksPerDay) * kTicksPerDay + 9 * kTicksPerHour;
    s.modern.people[builder].shifts_today = 0;
    Decision work;
    work.action = ActionType::Work;
    EXPECT_TRUE(validate(s, builder, work).ok) << validate(s, builder, work).why;
    std::string outcome;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        if (e.a == builder && e.kind == EventKind::ActionCompleted) outcome = e.note;
    };
    run_action(s, builder, work);
    s.on_event = previous;
    return outcome;
}

}  // namespace

TEST(Housing, AHouseSiteGoesOnALotBesideAStreet) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    const AgentId a = adults(s).front();
    const auto roads = [&] {
        std::vector<Vec2i> out;
        for (int y = 0; y < s.world.height(); ++y)
            for (int x = 0; x < s.world.width(); ++x)
                if (s.world.at(tile(x, y)).road != kNoRoad) out.push_back(tile(x, y));
        return out;
    }();
    // Open ground too far from any road for a site within two tiles of it to touch one.
    std::optional<Vec2i> stand;
    for (int y = 0; y < s.world.height() && !stand; ++y)
        for (int x = 0; x < s.world.width() && !stand; ++x) {
            const Vec2i p = tile(x, y);
            if (!open_grass(s, p) || s.world.at(p).road != kNoRoad) continue;
            int nearest = 1 << 20;
            for (Vec2i r : roads) nearest = std::min(nearest, chebyshev(p, r));
            if (nearest >= 4 && nearest <= 8) stand = p;
        }
    ASSERT_TRUE(stand.has_value());
    const auto old_rule = free_spot_near(s, *stand, 2);
    ASSERT_TRUE(old_rule.has_value());
    ASSERT_FALSE(road_next_to(s, *old_rule)) << "the spot would pass without a street lot";
    s.pop.pos[a] = *stand;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    give_wood(s, a);
    s.modern.spot_cache = ProductionSpotCache{};
    ASSERT_TRUE(validate(s, a, build_house()).ok) << validate(s, a, build_house()).why;
    const auto count = s.world.buildings().size();
    run_action(s, a, build_house());
    ASSERT_EQ(s.world.buildings().size(), count + 1);
    const Building& site = s.world.buildings().back();
    EXPECT_EQ(site.kind, BuildingKind::House);
    EXPECT_EQ(site.owner, a);
    EXPECT_TRUE(road_next_to(s, site.pos)) << "site at (" << site.pos.x << "," << site.pos.y << ")";
    EXPECT_GE(chebyshev(site.pos, *stand), 3);
    EXPECT_LE(chebyshev(site.pos, *stand), kLotReach);
    EXPECT_GT(site.delivered[idx(Resource::Wood)], 0);
    EXPECT_EQ(s.modern.lot_refusals_recent(), 0);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, NoLotMeansARefusalAndARecordedNeed) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    const AgentId a = adults(s).front();
    give_wood(s, a);
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) s.world.at(tile(x, y)).road = kNoRoad;
    s.modern.spot_cache = ProductionSpotCache{};
    const Validation v = validate(s, a, build_house());
    EXPECT_FALSE(v.ok);
    EXPECT_EQ(v.why, "no free lot beside a street within reach");
    EXPECT_EQ(s.modern.lot_refusals_recent(), 0) << "looking does not count as a refusal";

    std::string failed;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == a && e.kind == EventKind::ActionFailed) failed = e.note;
    };
    const auto count = s.world.buildings().size();
    run_action(s, a, build_house());
    s.on_event = nullptr;
    EXPECT_EQ(failed, "no free lot beside a street within reach");
    EXPECT_EQ(s.modern.lot_refusals_recent(), 1);
    EXPECT_EQ(s.world.buildings().size(), count);

    const auto with = state_hash(s);
    const auto path = test::temp_dir("housing-refusal") / "s.snap";
    sim->save(path);
    auto other = make_sim(false, 99);
    other->load(path);
    EXPECT_EQ(other->state().modern.lot_refusals_recent(), 1);
    EXPECT_EQ(other->state().modern.lot_extensions_owed, 1);
    EXPECT_EQ(state_hash(other->state()), with);
    s.modern.lot_refusals_today = 0;
    EXPECT_NE(state_hash(s), with);
    s.modern.lot_refusals_today = 1;
    s.modern.lot_extensions_owed = 0;
    EXPECT_NE(state_hash(s), with);
    s.modern.lot_extensions_owed = 1;

    for (int day = 0; day < 5; ++day) {
        modern_daily(s);
        EXPECT_EQ(s.modern.lot_refusals_recent(), 1) << "day " << day;
    }
    modern_daily(s);
    EXPECT_EQ(s.modern.lot_refusals_recent(), 0);
}

TEST(Housing, TheBuilderExtendsAStreetWhenLotsRanOut) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    const AgentId builder = builder_of(s);
    ASSERT_NE(builder, kNoAgent);
    note_refusal(s, kNoLotReason);
    ASSERT_EQ(s.modern.lot_extensions_owed, 1);
    const auto ends = street_ends(s);
    const auto before = paved_tiles(s);
    const auto stone = s.ledger.imported[idx(Resource::Stone)];
    const auto treasury = s.modern.town.treasury;
    const std::string outcome = builder_shift(s, builder);
    const auto after = paved_tiles(s);
    ASSERT_EQ(after.size(), before.size() + 1) << outcome;
    Vec2i added{};
    for (Vec2i p : after)
        if (std::ranges::find(before, p) == before.end()) added = p;
    EXPECT_TRUE(std::ranges::any_of(ends, [&](const StreetEnd& e) { return e.ahead == added; }))
        << "(" << added.x << "," << added.y << ") does not continue a street";
    EXPECT_NE(outcome.find("extended the street"), std::string::npos) << outcome;
    EXPECT_EQ(s.ledger.imported[idx(Resource::Stone)], stone + kRoadStone);
    EXPECT_LT(s.modern.town.treasury, treasury) << "the town pays the Builder's shift";
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));

    // One refusal buys one tile: the next shift, with ends still open, paves nothing more.
    EXPECT_EQ(s.modern.lot_extensions_owed, 0);
    EXPECT_GT(s.modern.lot_refusals_recent(), 0);
    ASSERT_FALSE(street_ends(s).empty());
    const std::string next = builder_shift(s, builder);
    EXPECT_EQ(next.find("extended the street"), std::string::npos) << next;
    EXPECT_EQ(paved_tiles(s).size(), before.size() + 1) << next;
}

TEST(Housing, AStreetEndAtTheWaterIsSkipped) {
    auto sim = make_sim(true);
    auto& s = sim->state();
    Vec2i first{};
    ASSERT_TRUE(extend_street(s, kNoAgent, &first));
    // The same end now runs into water instead.
    s.world.at(first).road = kNoRoad;
    flood(s, first);
    const auto ends = street_ends(s);
    Vec2i second{};
    ASSERT_TRUE(extend_street(s, kNoAgent, &second));
    EXPECT_FALSE(second == first);
    EXPECT_EQ(s.world.at(first).road, kNoRoad);
    EXPECT_EQ(s.world.at(first).terrain, Terrain::Water);
    EXPECT_TRUE(std::ranges::any_of(ends, [&](const StreetEnd& e) { return e.ahead == second; }));

    flood_every_end_but(s, tile(-1, -1));
    const auto paved_now = paved_tiles(s).size();
    EXPECT_FALSE(extend_street(s));
    EXPECT_EQ(paved_tiles(s).size(), paved_now);

    // With no end to extend, the Builder paves a track as before.
    std::optional<Vec2i> track;
    const Vec2i plaza = s.world.plaza();
    for (int r = 2; r <= 8 && !track; ++r)
        for (int dy = -r; dy <= r && !track; ++dy)
            for (int dx = -r; dx <= r && !track; ++dx) {
                const Vec2i p = tile(plaza.x + dx, plaza.y + dy);
                if (open_grass(s, p) && s.world.at(p).road == kNoRoad && pavable(s, p)) track = p;
            }
    ASSERT_TRUE(track.has_value());
    s.world.at(*track).road = kTrack;
    note_refusal(s, kNoLotReason);
    const AgentId builder = builder_of(s);
    ASSERT_NE(builder, kNoAgent);
    const std::string outcome = builder_shift(s, builder);
    EXPECT_NE(outcome.find("paved the track"), std::string::npos) << outcome;
    EXPECT_EQ(paved_tiles(s).size(), paved_now + 1);
    EXPECT_EQ(s.modern.lot_extensions_owed, 1) << "a blocked extension stays owed";
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, AStreetGrowsInsideTheBuildersOwnNeighbourhood) {
    auto cfg = test::small_config(400, 42);
    cfg.world.scenario = "modern_village";
    cfg.world.width = cfg.world.height = 256;
    cfg.modern.disease = false;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    auto& s = sim->state();
    ASSERT_EQ(s.modern.districts.size(), 2u);
    // lay_district puts each market at (2,-1) from its neighbourhood's centre; centres are 2*core+3 apart.
    std::array<Vec2i, 2> centre{};
    for (std::size_t d = 0; d < 2; ++d) {
        const Vec2i m = s.world.building(s.modern.districts[d].market)->pos;
        centre[d] = tile(m.x - 2, m.y + 1);
    }
    const int core = (chebyshev(centre[0], centre[1]) - 3) / 2;
    ASSERT_GE(core, 9);
    std::array<AgentId, 2> builder{kNoAgent, kNoAgent};
    for (AgentId a : adults(s))
        if (builder[district_index(s, a)] == kNoAgent) builder[district_index(s, a)] = a;
    ASSERT_NE(builder[0], kNoAgent);
    ASSERT_NE(builder[1], kNoAgent);

    Vec2i grown{};
    ASSERT_TRUE(extend_street(s, builder[1], &grown));
    EXPECT_LT(chebyshev(grown, centre[1]), chebyshev(grown, centre[0]));
    EXPECT_GT(chebyshev(grown, centre[0]), core);

    // A short street pointing into district 1's core: out of bounds for district 0's Builder, fine for district 1's.
    std::optional<Vec2i> into, end;
    for (int dy = -core + 1; dy < core && !into; ++dy)
        for (int dx = -core + 3; dx < core && !into; ++dx) {
            const Vec2i a = tile(centre[1].x + dx, centre[1].y + dy), e = tile(a.x - 1, a.y), n = tile(a.x - 2, a.y);
            bool clear = true;
            for (Vec2i p : {a, e, n}) clear = clear && open_grass(s, p) && s.world.at(p).road == kNoRoad;
            for (Vec2i p : {tile(a.x + 1, a.y), tile(a.x, a.y - 1), tile(a.x, a.y + 1), tile(e.x, e.y - 1), tile(e.x, e.y + 1),
                            tile(n.x, n.y - 1), tile(n.x, n.y + 1), tile(n.x - 1, n.y)})
                clear = clear && !paved(s, p);
            if (clear) {
                into = a;
                end = e;
                s.world.at(e).road = kPaved;
                s.world.at(n).road = kPaved;
            }
        }
    ASSERT_TRUE(into.has_value());
    ASSERT_LE(chebyshev(*into, centre[1]), core);
    flood_every_end_but(s, *end);
    EXPECT_FALSE(extend_street(s, builder[0]));
    EXPECT_NE(s.world.at(*into).road, kPaved);
    Vec2i own{};
    ASSERT_TRUE(extend_street(s, builder[1], &own));
    EXPECT_EQ(own, *into);
}

namespace {

// Answers one agent's first request with a Build of a house and every other request with a rest.
class ScriptedBuild final : public ICognitiveEngine {
public:
    explicit ScriptedBuild(AgentId who) : who_(who) {}
    void submit(DecisionRequest req) override {
        DecisionResult r;
        r.agent = req.agent;
        r.requested = req.tick;
        r.trigger = req.trigger;
        if (req.agent == who_ && !sent_) {
            r.decision = build_house();
            sent_ = true;
        } else {
            r.decision.action = ActionType::Rest;
        }
        queue_.push_back(std::move(r));
    }
    void collect(Tick, std::vector<DecisionResult>& out) override {
        for (auto& r : queue_) out.push_back(std::move(r));
        queue_.clear();
    }
    std::size_t pending() const override { return queue_.size(); }
    bool saturated() const override { return false; }
    bool wait(std::chrono::milliseconds) override { return true; }
    std::string describe() const override { return "scripted build"; }

private:
    AgentId who_;
    bool sent_ = false;
    std::vector<DecisionResult> queue_;
};

}  // namespace

TEST(Housing, ABuildRefusedAtDecisionTimeIsRecorded) {
    const AgentId a = adults(make_sim(true)->state()).front();
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    o.cognition = std::make_unique<ScriptedBuild>(a);
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    auto& s = sim->state();
    ASSERT_EQ(adults(s).front(), a);
    give_wood(s, a);
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) s.world.at(tile(x, y)).road = kNoRoad;
    std::string rejected;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == a && e.kind == EventKind::DecisionInvalid) rejected = e.note;
    };
    for (int i = 0; i < kTicksPerDay && rejected.empty(); ++i) sim->step();
    s.on_event = nullptr;
    EXPECT_EQ(rejected, "no free lot beside a street within reach");
    EXPECT_EQ(s.modern.lot_refusals_recent(), 1);
    EXPECT_EQ(s.modern.lot_extensions_owed, 1);
}

namespace {

std::unique_ptr<Simulation> make_village(int people, bool housing) {
    auto cfg = test::small_config(people, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    cfg.modern.housing = housing;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

// Takes the difference from the treasury so the town's books still balance.
void set_money(WorldState& s, AgentId a, std::int64_t money) {
    s.modern.town.treasury -= money - s.modern.people[a].money;
    s.modern.people[a].money = money;
}

void unpair(WorldState& s, AgentId a) {
    if (const AgentId old = s.pop.partner[a]; old != kNoAgent) s.pop.partner[old] = kNoAgent;
    s.pop.partner[a] = kNoAgent;
}

// A homeless head of household standing in the town centre with `partner` and `children` young children; nobody else
// would move with them.
std::vector<AgentId> homeless_family(WorldState& s, bool partner, int children) {
    const auto grown = adults(s);
    const std::size_t size = 1 + (partner ? 1 : 0) + static_cast<std::size_t>(children);
    EXPECT_GE(grown.size(), size);
    std::vector<AgentId> family(grown.begin(), grown.begin() + static_cast<std::ptrdiff_t>(size));
    const AgentId head = family[0];
    for (AgentId m : family) unpair(s, m);
    if (partner) {
        s.pop.partner[head] = family[1];
        s.pop.partner[family[1]] = head;
    }
    for (AgentId m = 0; m < s.pop.size(); ++m) {
        if (s.pop.mother[m] == head) s.pop.mother[m] = kNoAgent;
        if (s.pop.father[m] == head) s.pop.father[m] = kNoAgent;
    }
    for (std::size_t i = partner ? 2 : 1; i < family.size(); ++i) {
        s.pop.age_years[family[i]] = 8.0f;
        s.pop.father[family[i]] = head;
    }
    for (AgentId m : family) {
        s.pop.home[m] = kNoBuilding;
        s.pop.flat[m] = 0;
        s.pop.pos[m] = s.world.plaza();
    }
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    s.modern.spot_cache = ProductionSpotCache{};
    return family;
}

Decision build(BuildingKind k) {
    Decision d;
    d.action = ActionType::Build;
    d.build_kind = k;
    return d;
}

std::optional<BuildingKind> laid_out_home(const AgentObservation& o) {
    for (const Option& opt : instinct_options(o))
        if (opt.decision.action == ActionType::Build && !opt.decision.has_place && row_of(opt.decision.build_kind).family == Family::Housing)
            return opt.decision.build_kind;
    return std::nullopt;
}

std::size_t home_index(BuildingKind k) {
    return static_cast<std::size_t>(std::ranges::find(kHomeKinds, k) - kHomeKinds.begin());
}

// An unfinished site of `kind` owned by `owner` on the street lot nearest the town centre, with every material in.
Building& stocked_site(WorldState& s, BuildingKind kind, AgentId owner, int labour) {
    const auto lot = housing_lot(s, s.world.plaza());
    EXPECT_TRUE(lot.has_value());
    const BuildingId id = s.world.add_building(kind, *lot, owner, s.now());
    Building& site = *s.world.building(id);
    site.complete = false;
    const BuildingSpec spec = spec_of(kind);
    for (auto [r, n] : {std::pair{Resource::Wood, spec.wood}, std::pair{Resource::Stone, spec.stone}}) {
        site.delivered[idx(r)] = n;
        s.ledger.imported[idx(r)] += n;
        s.ledger.transformed[idx(r)] += n;
    }
    site.labour = static_cast<std::uint16_t>(labour);
    return site;
}

AgentId town_builder(WorldState& s, const std::vector<AgentId>& family, Vec2i at) {
    AgentId builder = kNoAgent;
    for (AgentId a : adults(s))
        if (builder == kNoAgent && std::ranges::find(family, a) == family.end() && s.modern.people[a].job != Occupation::Shopkeeper) builder = a;
    for (AgentId a : adults(s))
        if (a != builder && s.modern.people[a].job == Occupation::Builder) s.modern.people[a].job = Occupation::None;
    s.modern.people[builder].job = Occupation::Builder;
    s.modern.people[builder].education = 0.0f;
    s.pop.skills[builder].building = 0.0f;
    s.pop.pos[builder] = at;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    return builder;
}

}  // namespace

TEST(Housing, AFamilyBuildsTheSmallestHomeThatFitsThem) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    set_money(s, head, 100000);
    EXPECT_EQ(choose_home_kind(s, head), BuildingKind::House) << "three move, so four places: house_small holds only 3";

    const auto o = observe(s, head, Trigger::Idle, ObservationLimits{});
    for (BuildingKind k : {BuildingKind::House, BuildingKind::HouseSmall, BuildingKind::Townhouse}) {
        EXPECT_TRUE(o.modern.can_build_home[home_index(k)]) << to_string(k);
        EXPECT_EQ(o.modern.home_bill[home_index(k)], home_bill(s, k)) << to_string(k);
    }
    EXPECT_FALSE(o.modern.can_build_home[home_index(BuildingKind::Apartment)]);
    EXPECT_EQ(laid_out_home(o), std::optional{BuildingKind::House});
    EXPECT_TRUE(validate(s, head, build(BuildingKind::House)).ok) << validate(s, head, build(BuildingKind::House)).why;
}

TEST(Housing, APoorFamilyBuildsWhatItCanAfford) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    ASSERT_LT(home_bill(s, BuildingKind::HouseSmall), home_bill(s, BuildingKind::House));
    set_money(s, head, home_bill(s, BuildingKind::HouseSmall) + living_reserve(s, head));
    EXPECT_EQ(choose_home_kind(s, head), BuildingKind::HouseSmall);

    const auto o = observe(s, head, Trigger::Idle, ObservationLimits{});
    EXPECT_TRUE(o.modern.can_build_home[home_index(BuildingKind::HouseSmall)]);
    EXPECT_FALSE(o.modern.can_build_home[home_index(BuildingKind::House)]);
    EXPECT_FALSE(o.modern.can_build_home[home_index(BuildingKind::Townhouse)]);
    EXPECT_EQ(laid_out_home(o), std::optional{BuildingKind::HouseSmall});
    EXPECT_TRUE(validate(s, head, build(BuildingKind::HouseSmall)).ok) << validate(s, head, build(BuildingKind::HouseSmall)).why;
    EXPECT_FALSE(validate(s, head, build(BuildingKind::House)).ok);
}

TEST(Housing, NobodyBuildsWhatTheyCannotPay) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    set_money(s, head, home_bill(s, BuildingKind::HouseSmall) + living_reserve(s, head) - 1);

    const auto o = observe(s, head, Trigger::Idle, ObservationLimits{});
    for (bool can : o.modern.can_build_home) EXPECT_FALSE(can);
    EXPECT_EQ(laid_out_home(o), std::nullopt) << "an unaffordable home is never offered, so it cannot be refused over and over";
    const Validation v = validate(s, head, build(BuildingKind::HouseSmall));
    EXPECT_FALSE(v.ok);
    EXPECT_TRUE(v.why.starts_with("a house_small costs about ")) << v.why;

    std::string failed;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == head && e.kind == EventKind::ActionFailed) failed = e.note;
    };
    const auto count = s.world.buildings().size();
    run_action(s, head, build(BuildingKind::House));
    s.on_event = nullptr;
    EXPECT_TRUE(failed.starts_with("a house costs about ")) << failed;
    EXPECT_EQ(s.world.buildings().size(), count);
    EXPECT_EQ(s.modern.lot_refusals_recent(), 0) << "a lack of money owes the town no street";
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Housing, AHouseholdTooBigForAnyHomeTakesTheLargestItCanPay) {
    auto sim = make_village(14, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 7);
    const AgentId head = family[0];
    set_money(s, head, 100000);
    EXPECT_EQ(choose_home_kind(s, head), BuildingKind::Townhouse) << "nine move and the townhouse holds 8";
    set_money(s, head, home_bill(s, BuildingKind::House) + living_reserve(s, head));
    EXPECT_EQ(choose_home_kind(s, head), BuildingKind::House);
}

TEST(Housing, TheOwnerPaysTheBuildersLabour) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, false, 0);
    const AgentId owner = family[0];
    set_money(s, owner, 10000);
    Building& site = stocked_site(s, BuildingKind::House, owner, 0);
    const BuildingId id = site.id;
    const AgentId builder = town_builder(s, family, site.pos);
    EXPECT_EQ(labour_price(s), 4) << "85 a shift for 24 labour, rounded up";

    const auto owner_money = s.modern.people[owner].money;
    const auto treasury = s.modern.town.treasury;
    const auto builder_money = s.modern.people[builder].money;
    const auto builder_earned = s.modern.people[builder].earned;
    const std::string outcome = builder_shift(s, builder);
    const int labour = s.world.building(id)->labour;
    EXPECT_EQ(labour, kBuilderShiftLabour) << outcome;
    EXPECT_EQ(s.modern.people[builder].earned - builder_earned, kBuilderWage) << "the shift pays the Builder's base wage";
    EXPECT_EQ(owner_money - s.modern.people[owner].money, labour * labour_price(s));
    EXPECT_EQ((s.modern.town.treasury - treasury) + (s.modern.people[builder].money - builder_money), labour * labour_price(s))
        << "the treasury gets the labour and pays the Builder";
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));

    set_money(s, owner, labour_price(s) - 1);
    EXPECT_EQ(site_any_near(s, s.world.building(id)->pos, 2, true), nullptr)
        << "with the materials in and no money for labour, the Builder does not keep coming back";
    builder_shift(s, builder);
    EXPECT_EQ(s.world.building(id)->labour, labour) << "an owner who cannot pay the next unit gets no labour";
    EXPECT_EQ(s.modern.people[owner].money, labour_price(s) - 1);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Housing, TheBuilderFinishesAHomeAndTheFamilyMovesIn) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    set_money(s, head, 10000);
    Building& site = stocked_site(s, BuildingKind::HouseSmall, head, spec_of(BuildingKind::HouseSmall).labour - 1);
    const BuildingId id = site.id;
    const AgentId builder = town_builder(s, family, site.pos);
    s.pop.home[builder] = kNoBuilding;

    const std::string outcome = builder_shift(s, builder);
    const Building& home = *s.world.building(id);
    EXPECT_TRUE(home.complete) << outcome;
    EXPECT_NE(outcome.find("finished building the house_small"), std::string::npos) << outcome;
    for (AgentId m : family) EXPECT_EQ(s.pop.home[m], id) << "#" << m;
    EXPECT_EQ(home.owner, head);
    EXPECT_EQ(s.pop.home[builder], kNoBuilding) << "the Builder was paid for the work; the home is the family's";
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
}

TEST(Housing, AHomeSiteWhoseOwnerIsGoneStaysUnfinished) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, false, 0);
    const AgentId owner = family[0];
    Building& site = stocked_site(s, BuildingKind::House, owner, 0);
    site.delivered[idx(Resource::Wood)] = 0;
    s.ledger.imported[idx(Resource::Wood)] -= spec_of(BuildingKind::House).wood;
    s.ledger.transformed[idx(Resource::Wood)] -= spec_of(BuildingKind::House).wood;
    const BuildingId id = site.id;
    s.pop.alive[owner] = 0;
    EXPECT_EQ(site_any_near(s, site.pos, 2, true), nullptr);
    const auto treasury = s.modern.town.treasury;
    EXPECT_EQ(supply_site(s, *s.world.building(id)), 0);
    EXPECT_EQ(s.modern.town.treasury, treasury) << "the town does not pay for a private home";
}

TEST(Housing, ControlBuildsOnlyHouses) {
    auto sim = make_village(10, false);
    auto& s = sim->state();
    const auto family = homeless_family(s, false, 0);
    const AgentId head = family[0];
    set_money(s, head, 100000);
    EXPECT_EQ(choose_home_kind(s, head), BuildingKind::House) << "with the switch on a single would take house_small";
    const auto o = observe(s, head, Trigger::Idle, ObservationLimits{});
    EXPECT_TRUE(o.modern.can_build_home[home_index(BuildingKind::House)]);
    for (BuildingKind k : {BuildingKind::HouseSmall, BuildingKind::Townhouse, BuildingKind::Apartment})
        EXPECT_FALSE(o.modern.can_build_home[home_index(k)]) << to_string(k);
    EXPECT_EQ(laid_out_home(o), std::optional{BuildingKind::House});
    EXPECT_EQ(validate(s, head, build(BuildingKind::HouseSmall)).why, "cannot build that");

    set_money(s, head, home_bill(s, BuildingKind::HouseSmall) + living_reserve(s, head));
    EXPECT_EQ(choose_home_kind(s, head), BuildingKind::House);
    EXPECT_EQ(laid_out_home(observe(s, head, Trigger::Idle, ObservationLimits{})), std::nullopt);
}

TEST(Housing, ACrowdedOwnersNewHomeIsNotTakenByAHomelessNeighbour) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    std::vector<AgentId> others;
    for (AgentId a : adults(s))
        if (std::ranges::find(family, a) == family.end()) others.push_back(a);
    ASSERT_GE(others.size(), 3u);
    const AgentId grown_child = others[0], neighbour = others[1];
    unpair(s, grown_child);
    unpair(s, neighbour);
    s.pop.father[grown_child] = head;
    const BuildingId old_home = place(s, BuildingKind::HouseSmall);
    for (AgentId m : family) live_in(s, m, old_home);
    live_in(s, grown_child, old_home);
    ASSERT_TRUE(home_crowded(s, head)) << "four live where three fit";
    set_money(s, head, 10000);
    Building& site = stocked_site(s, BuildingKind::House, head, spec_of(BuildingKind::House).labour - 1);
    const BuildingId id = site.id;
    live_in(s, neighbour, kNoBuilding);
    s.pop.pos[neighbour] = site.pos;
    std::vector<AgentId> busy = family;
    busy.push_back(grown_child);
    busy.push_back(neighbour);
    const AgentId builder = town_builder(s, busy, site.pos);

    const std::string outcome = builder_shift(s, builder);
    ASSERT_TRUE(s.world.building(id)->complete) << outcome;
    for (AgentId m : family) EXPECT_EQ(s.pop.home[m], id) << "#" << m;
    EXPECT_EQ(s.pop.home[grown_child], old_home);
    EXPECT_EQ(s.pop.home[neighbour], kNoBuilding);
    EXPECT_EQ(s.world.building(id)->owner, head);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Housing, AHomelessHelperDoesNotTakeAPaidHome) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 0);
    const AgentId head = family[0];
    set_money(s, head, 10000);
    Building& site = stocked_site(s, BuildingKind::House, head, spec_of(BuildingKind::House).labour - 1);
    const BuildingId id = site.id;
    AgentId helper = kNoAgent;
    for (AgentId a : adults(s))
        if (helper == kNoAgent && std::ranges::find(family, a) == family.end()) helper = a;
    ASSERT_NE(helper, kNoAgent);
    unpair(s, helper);
    live_in(s, helper, kNoBuilding);
    s.pop.pos[helper] = site.pos;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    Decision work = build(BuildingKind::House);
    work.has_place = true;
    work.place = site.pos;
    ASSERT_TRUE(validate(s, helper, work).ok) << validate(s, helper, work).why;

    run_action(s, helper, work);
    ASSERT_TRUE(s.world.building(id)->complete);
    for (AgentId m : family) EXPECT_EQ(s.pop.home[m], id) << "#" << m;
    EXPECT_EQ(s.pop.home[helper], kNoBuilding) << "the last session's helper did not pay for the home";
    EXPECT_EQ(s.world.building(id)->owner, head);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, ABrokeAgentOwesTheTownNoStreet) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, false, 0);
    const AgentId head = family[0];
    set_money(s, head, 0);
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) s.world.at(tile(x, y)).road = kNoRoad;
    s.modern.spot_cache = ProductionSpotCache{};
    const Validation v = validate(s, head, build(BuildingKind::House));
    EXPECT_TRUE(v.why.starts_with("a house costs about ")) << v.why;
    run_action(s, head, build(BuildingKind::House));
    EXPECT_EQ(s.modern.lot_refusals_recent(), 0);
    EXPECT_EQ(s.modern.lot_extensions_owed, 0);
}

TEST(Housing, AFullHomeIsCrowdedOnlyWithABiggerHomeItCanPayOrAGrownChild) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    const BuildingId small = place(s, BuildingKind::HouseSmall);
    for (AgentId m : family) live_in(s, m, small);
    auto laid_out = [&] { return laid_out_home(observe(s, head, Trigger::Idle, ObservationLimits{})); };

    set_money(s, head, 100000);
    EXPECT_TRUE(home_crowded(s, head)) << "three in a home for three, and a house for six is affordable";
    EXPECT_TRUE(observe(s, head, Trigger::Idle, ObservationLimits{}).modern.crowded);
    EXPECT_EQ(laid_out(), std::optional{BuildingKind::House});

    set_money(s, head, home_bill(s, BuildingKind::HouseSmall) + living_reserve(s, head));
    ASSERT_EQ(choose_home_kind(s, head), BuildingKind::HouseSmall);
    EXPECT_FALSE(home_crowded(s, head)) << "only another home for three is affordable";
    EXPECT_EQ(laid_out(), std::nullopt);
    set_money(s, head, 0);
    EXPECT_FALSE(home_crowded(s, head)) << "nothing is affordable";

    const BuildingId house = place(s, BuildingKind::House);
    for (AgentId m : family) live_in(s, m, house);
    EXPECT_FALSE(home_crowded(s, head)) << "three in a home for six";
    AgentId grown_child = kNoAgent;
    for (AgentId a : adults(s))
        if (grown_child == kNoAgent && std::ranges::find(family, a) == family.end()) grown_child = a;
    ASSERT_NE(grown_child, kNoAgent);
    unpair(s, grown_child);
    s.pop.father[grown_child] = head;
    live_in(s, grown_child, house);
    EXPECT_TRUE(home_crowded(s, head)) << "four of six with a grown child at home, even with no money";
}

TEST(Housing, AFullFamilyThatSpentItsMoneyStillMovesIntoItsBiggerHome) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    const BuildingId small = place(s, BuildingKind::HouseSmall);
    for (AgentId m : family) live_in(s, m, small);
    std::vector<AgentId> busy = family;
    AgentId neighbour = kNoAgent;
    for (AgentId a : adults(s))
        if (neighbour == kNoAgent && std::ranges::find(family, a) == family.end()) neighbour = a;
    ASSERT_NE(neighbour, kNoAgent);
    unpair(s, neighbour);
    busy.push_back(neighbour);
    Building& site = stocked_site(s, BuildingKind::House, head, spec_of(BuildingKind::House).labour - 1);
    const BuildingId id = site.id;
    live_in(s, neighbour, kNoBuilding);
    s.pop.pos[neighbour] = site.pos;
    const AgentId builder = town_builder(s, busy, site.pos);
    set_money(s, head, labour_price(s));
    ASSERT_FALSE(home_crowded(s, head)) << "with no money left nothing bigger is affordable any more";

    const std::string outcome = builder_shift(s, builder);
    ASSERT_TRUE(s.world.building(id)->complete) << outcome;
    for (AgentId m : family) EXPECT_EQ(s.pop.home[m], id) << "#" << m;
    EXPECT_EQ(s.pop.home[neighbour], kNoBuilding);
    EXPECT_EQ(s.world.building(id)->owner, head);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
}

namespace {

bool lays_out(const AgentObservation& o, BuildingKind k) {
    for (const Option& opt : instinct_options(o))
        if (opt.decision.action == ActionType::Build && !opt.decision.has_place && opt.decision.build_kind == k) return true;
    return false;
}

std::int64_t expected_rent(const WorldState& s) {
    const std::int64_t days = static_cast<std::int64_t>(row_of(BuildingKind::Apartment).flats) * s.cfg.modern.rent_payback_days;
    return (home_bill(s, BuildingKind::Apartment) + days - 1) / days;
}

// A finished block on the street lot nearest the town centre, its flats open for rent.
BuildingId finished_block(WorldState& s, AgentId owner) {
    const auto lot = housing_lot(s, s.world.plaza());
    EXPECT_TRUE(lot.has_value());
    const BuildingId id = s.world.add_building(BuildingKind::Apartment, *lot, owner, s.now());
    s.modern.spot_cache = ProductionSpotCache{};
    open_flats(s, *s.world.building(id));
    return id;
}

// settle_households prefers an empty home to a flat; turning the empty homes into something else leaves the flats as
// the only free homes.
void no_empty_house(WorldState& s) {
    for (auto& b : s.world.buildings())
        if (b.complete && row_of(b.kind).family == Family::Housing && row_of(b.kind).flats < 2 && residents(s, b.id) == 0) b.kind = BuildingKind::Plaza;
}

AgentId outsider(const WorldState& s, const std::vector<AgentId>& taken) {
    for (AgentId a : adults(s))
        if (std::ranges::find(taken, a) == taken.end()) return a;
    return kNoAgent;
}

const Lease* lease_of(const WorldState& s, BuildingId block, std::uint8_t flat) {
    for (const Lease& l : leases(s))
        if (l.building == block && l.flat == flat) return &l;
    return nullptr;
}

std::size_t lease_index(const WorldState& s, BuildingId block, std::uint8_t flat) {
    return static_cast<std::size_t>(lease_of(s, block, flat) - leases(s).data());
}

// A homeless family rents the first flat of a finished block owned by `landlord`.
struct Tenancy {
    std::vector<AgentId> family;
    AgentId landlord = kNoAgent;
    BuildingId block = kNoBuilding;
};

Tenancy rented_flat(WorldState& s, bool partner, int children) {
    Tenancy t;
    t.family = homeless_family(s, partner, children);
    t.landlord = outsider(s, t.family);
    unpair(s, t.landlord);
    t.block = finished_block(s, t.landlord);
    no_empty_house(s);
    set_money(s, t.family[0], 1000);
    settle_households(s);
    return t;
}

}  // namespace

TEST(Housing, AnInvestorBuildsAnApartmentWhenPeopleNeedHomes) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const auto grown = adults(s);
    ASSERT_GE(grown.size(), 7u);
    const AgentId investor = grown[0];
    s.pop.pos[investor] = s.world.plaza();
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    const std::int64_t enough = home_bill(s, BuildingKind::Apartment) + living_reserve(s, investor);
    set_money(s, investor, enough);
    const std::size_t apartment = home_index(BuildingKind::Apartment);
    auto can_build = [&] {
        s.modern.spot_cache = ProductionSpotCache{};
        return observe(s, investor, Trigger::Idle, ObservationLimits{}).modern.can_build_home[apartment];
    };
    ASSERT_LT(home_seekers(s), 3);
    std::size_t next = 1;
    while (home_seekers(s) < 3 && next < grown.size()) live_in(s, grown[next++], kNoBuilding);
    ASSERT_EQ(home_seekers(s), 3);
    EXPECT_FALSE(can_build()) << "three people looking for a home are not enough for a block";
    EXPECT_EQ(validate(s, investor, build(BuildingKind::Apartment)).why, kFewSeekersReason) << "the world holds the same rule";
    while (home_seekers(s) < 4 && next < grown.size()) live_in(s, grown[next++], kNoBuilding);
    ASSERT_EQ(home_seekers(s), 4);
    EXPECT_TRUE(can_build());
    const auto o = observe(s, investor, Trigger::Idle, ObservationLimits{});
    EXPECT_EQ(o.modern.home_bill[apartment], home_bill(s, BuildingKind::Apartment));
    EXPECT_TRUE(lays_out(o, BuildingKind::Apartment));
    set_money(s, investor, enough - 1);
    EXPECT_FALSE(can_build()) << "the bill plus the living reserve";
    set_money(s, investor, enough);

    ASSERT_TRUE(validate(s, investor, build(BuildingKind::Apartment)).ok) << validate(s, investor, build(BuildingKind::Apartment)).why;
    const auto money = s.modern.people[investor].money;
    run_action(s, investor, build(BuildingKind::Apartment));
    BuildingId id = kNoBuilding;
    for (const auto& b : s.world.buildings())
        if (b.kind == BuildingKind::Apartment) id = b.id;
    ASSERT_NE(id, kNoBuilding);
    EXPECT_FALSE(s.world.building(id)->complete);
    EXPECT_EQ(s.world.building(id)->owner, investor);
    EXPECT_EQ(s.world.building(id)->labour, 0) << "the village builder builds a block";
    EXPECT_EQ(s.modern.people[investor].money, money);

    const AgentId rival = grown[next];
    s.pop.pos[rival] = s.world.plaza();
    set_money(s, rival, 100000);
    const Validation herd = validate(s, rival, build(BuildingKind::Apartment));
    EXPECT_FALSE(herd.ok);
    EXPECT_TRUE(herd.why.starts_with("a apartment is already being built at")) << herd.why;
    EXPECT_FALSE(observe(s, rival, Trigger::Idle, ObservationLimits{}).modern.can_build_home[apartment]);

    Building& site = *s.world.building(id);
    const BuildingSpec spec = spec_of(BuildingKind::Apartment);
    for (auto [r, n] : {std::pair{Resource::Wood, spec.wood}, std::pair{Resource::Stone, spec.stone}}) {
        site.delivered[idx(r)] = n;
        s.ledger.imported[idx(r)] += n;
        s.ledger.transformed[idx(r)] += n;
    }
    s.modern.site_brick.emplace_back(id, spec.brick);
    s.modern.materials.brick_imported += spec.brick;
    site.labour = static_cast<std::uint16_t>(spec.labour - 1);
    const AgentId builder = town_builder(s, {investor, rival}, site.pos);
    const std::string outcome = builder_shift(s, builder);
    const Building& block = *s.world.building(id);
    ASSERT_TRUE(block.complete) << outcome;
    EXPECT_EQ(block.owner, investor);
    EXPECT_EQ(s.modern.people[investor].money, money - labour_price(s)) << "the investor paid the last labour unit";
    ASSERT_EQ(leases(s).size(), row_of(BuildingKind::Apartment).flats);
    for (const Lease& l : leases(s)) {
        EXPECT_EQ(l.building, id);
        EXPECT_FALSE(l.live);
        EXPECT_EQ(l.rent, expected_rent(s));
        EXPECT_EQ(residents(s, id, l.flat), 0) << "nobody moves in until a flat is let";
    }
    const std::int64_t flat_days = 6 * 20;
    EXPECT_GE(expected_rent(s) * flat_days, home_bill(s, BuildingKind::Apartment)) << "six flats repay the bill in twenty days";
    EXPECT_LT((expected_rent(s) - 1) * flat_days, home_bill(s, BuildingKind::Apartment));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
}

TEST(Housing, AFamilyRentsAFlatAndPaysTheLandlord) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    const AgentId landlord = outsider(s, family);
    const BuildingId block = finished_block(s, landlord);
    no_empty_house(s);
    const std::int64_t rent = expected_rent(s);
    set_money(s, family[1], 0);
    set_money(s, head, 3 * rent - 1);
    settle_households(s);
    for (AgentId m : family) EXPECT_EQ(s.pop.home[m], kNoBuilding) << "less than three days of rent";

    set_money(s, head, 3 * rent);
    std::vector<SimEvent> signed_up;
    s.on_event = [&](const SimEvent& e) {
        if (e.kind == EventKind::LeaseSigned) signed_up.push_back(e);
    };
    settle_households(s);
    s.on_event = nullptr;
    ASSERT_EQ(signed_up.size(), 1u);
    EXPECT_EQ(signed_up[0].a, head);
    EXPECT_EQ(signed_up[0].b, landlord);
    EXPECT_EQ(signed_up[0].extra, block);
    EXPECT_EQ(signed_up[0].amount, rent);
    for (AgentId m : family) {
        EXPECT_EQ(s.pop.home[m], block) << "#" << m;
        EXPECT_EQ(s.pop.flat[m], 0) << "#" << m;
    }
    const Lease* lease = lease_of(s, block, 0);
    ASSERT_NE(lease, nullptr);
    EXPECT_TRUE(lease->live);
    EXPECT_EQ(lease->tenant, head);
    EXPECT_EQ(lease->unpaid_days, 0);
    EXPECT_EQ(s.world.building(block)->owner, landlord) << "the landlord keeps the block";

    const auto total = modern_money_total(s);
    for (int day = 1; day <= 2; ++day) {
        const auto tenant_money = s.modern.people[head].money, landlord_money = s.modern.people[landlord].money;
        housing_daily(s);
        EXPECT_EQ(tenant_money - s.modern.people[head].money, rent) << "day " << day;
        EXPECT_EQ(s.modern.people[landlord].money - landlord_money, rent) << "day " << day;
        EXPECT_EQ(modern_money_total(s), total);
        EXPECT_TRUE(modern_money_ok(s));
    }
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, ATenantWhoCannotPayIsEvictedButStaysInTown) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const Tenancy t = rented_flat(s, true, 1);
    const AgentId head = t.family[0];
    ASSERT_EQ(s.pop.home[head], t.block);
    for (AgentId m : t.family) set_money(s, m, 0);
    const auto landlord_money = s.modern.people[t.landlord].money;
    for (int day = 1; day < s.cfg.modern.evict_after_days; ++day) {
        housing_daily(s);
        EXPECT_EQ(lease_of(s, t.block, 0)->unpaid_days, day);
        for (AgentId m : t.family) EXPECT_EQ(s.pop.home[m], t.block) << "day " << day;
    }
    std::vector<SimEvent> evicted;
    s.on_event = [&](const SimEvent& e) {
        if (e.kind == EventKind::Evicted) evicted.push_back(e);
    };
    housing_daily(s);
    s.on_event = nullptr;
    ASSERT_EQ(evicted.size(), 1u);
    EXPECT_EQ(evicted[0].a, head);
    EXPECT_EQ(evicted[0].extra, t.block);
    for (AgentId m : t.family) {
        EXPECT_TRUE(s.pop.alive[m]) << "#" << m;
        EXPECT_EQ(s.pop.home[m], kNoBuilding) << "#" << m;
        EXPECT_EQ(s.pop.flat[m], 0) << "#" << m;
    }
    EXPECT_FALSE(lease_of(s, t.block, 0)->live);
    EXPECT_EQ(residents(s, t.block, 0), 0);
    EXPECT_EQ(s.modern.people[t.landlord].money, landlord_money);
    EXPECT_EQ(s.modern.people[head].money, 0);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();

    settle_households(s);
    for (AgentId m : t.family) EXPECT_EQ(s.pop.home[m], kNoBuilding) << "no money for a flat and no empty house";
}

TEST(Housing, RentGoesToTheHeirWhenTheLandlordDies) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const Tenancy t = rented_flat(s, false, 0);
    ASSERT_EQ(s.pop.home[t.family[0]], t.block);
    std::vector<AgentId> taken = t.family;
    taken.push_back(t.landlord);
    const AgentId heir = outsider(s, taken);
    ASSERT_NE(heir, kNoAgent);
    unpair(s, heir);
    s.pop.partner[t.landlord] = heir;
    s.pop.partner[heir] = t.landlord;
    die(s, t.landlord, Resource::Count, "old age");
    EXPECT_EQ(s.world.building(t.block)->owner, heir);
    EXPECT_TRUE(lease_of(s, t.block, 0)->live) << "the lease goes on";

    const auto heir_money = s.modern.people[heir].money, treasury = s.modern.town.treasury;
    housing_daily(s);
    EXPECT_EQ(s.modern.people[heir].money - heir_money, expected_rent(s));
    EXPECT_EQ(s.modern.town.treasury, treasury);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, RentGoesToTheTreasuryWhenTheLandlordLeaves) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const Tenancy t = rented_flat(s, false, 0);
    ASSERT_EQ(s.pop.home[t.family[0]], t.block);
    s.cfg.modern.departure = 1.0f;
    for (AgentId a = 0; a < s.pop.size(); ++a) s.pop.needs[a].hunger = 0.0f;
    s.pop.needs[t.landlord].hunger = 90.0f;
    s.pop.age_years[t.landlord] = 30.0f;
    set_money(s, t.landlord, 0);
    modern_departures(s);
    ASSERT_FALSE(s.pop.alive[t.landlord]) << "a hungry landlord with no money moves away";
    EXPECT_EQ(s.world.building(t.block)->owner, kNoAgent);
    EXPECT_TRUE(lease_of(s, t.block, 0)->live);

    const auto treasury = s.modern.town.treasury, tenant_money = s.modern.people[t.family[0]].money;
    housing_daily(s);
    EXPECT_EQ(s.modern.town.treasury - treasury, expected_rent(s));
    EXPECT_EQ(tenant_money - s.modern.people[t.family[0]].money, expected_rent(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, SnapshotMidLeaseSameHash) {
    auto sim = make_village(12, true);
    auto& s = sim->state();
    const Tenancy t = rented_flat(s, false, 0);
    const AgentId tenant = t.family[0];
    ASSERT_EQ(s.pop.home[tenant], t.block);
    // Into flat 3, which the lease follows.
    sign_lease(s, lease_index(s, t.block, 3), tenant);
    s.modern.leases[lease_index(s, t.block, 0)].live = false;
    live_in(s, tenant, t.block, 3);
    s.modern.leases[lease_index(s, t.block, 3)].unpaid_days = 1;
    set_money(s, tenant, 0);

    std::vector<AgentId> taken = t.family;
    taken.push_back(t.landlord);
    const AgentId investor = outsider(s, taken);
    set_money(s, investor, 20000);
    const auto lot = housing_lot(s, s.world.plaza());
    ASSERT_TRUE(lot.has_value());
    const BuildingId site = s.world.add_building(BuildingKind::Apartment, *lot, investor, s.now());
    s.world.building(site)->complete = false;
    s.world.building(site)->delivered[idx(Resource::Wood)] = 10;
    s.ledger.imported[idx(Resource::Wood)] += 10;
    s.ledger.transformed[idx(Resource::Wood)] += 10;
    s.modern.site_brick.emplace_back(site, 30);
    s.modern.materials.brick_imported += 30;
    s.modern.spot_cache = ProductionSpotCache{};
    ASSERT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    ASSERT_TRUE(modern_materials_ok(s));

    const auto path = test::temp_dir("housing-lease-snap") / "s.snap";
    sim->save(path);
    sim->run_ticks(kTicksPerDay + 7);
    const auto straight = state_hash(s);

    auto resumed = make_sim(false, 99);
    resumed->load(path);
    const auto& r = resumed->state();
    ASSERT_NE(lease_of(r, t.block, 3), nullptr);
    EXPECT_TRUE(lease_of(r, t.block, 3)->live);
    EXPECT_EQ(lease_of(r, t.block, 3)->unpaid_days, 1);
    EXPECT_EQ(r.pop.flat[tenant], 3);
    EXPECT_EQ(site_brick_delivered(r, site), 30);
    resumed->run_ticks(kTicksPerDay + 7);
    EXPECT_EQ(state_hash(resumed->state()), straight);
    EXPECT_TRUE(resumed->conservation_ok()) << resumed->conservation_report();
    EXPECT_TRUE(modern_money_ok(resumed->state()));
}

TEST(Housing, ControlHasNoApartments) {
    auto sim = make_village(16, false);
    auto& s = sim->state();
    const auto grown = adults(s);
    ASSERT_GE(grown.size(), 6u);
    const AgentId investor = grown[0];
    s.pop.pos[investor] = s.world.plaza();
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    set_money(s, investor, 100000);
    for (std::size_t i = 1; i <= 5; ++i) live_in(s, grown[i], kNoBuilding);
    ASSERT_GE(home_seekers(s), 4);
    const auto o = observe(s, investor, Trigger::Idle, ObservationLimits{});
    EXPECT_FALSE(o.modern.can_build_home[home_index(BuildingKind::Apartment)]);
    EXPECT_FALSE(lays_out(o, BuildingKind::Apartment));
    EXPECT_EQ(validate(s, investor, build(BuildingKind::Apartment)).why, "cannot build that");

    const BuildingId block = finished_block(s, investor);
    EXPECT_TRUE(leases(s).empty()) << "no flat is let with the switch off";
    no_empty_house(s);
    settle_households(s);
    housing_daily(s);
    for (std::size_t i = 1; i <= 5; ++i) EXPECT_NE(s.pop.home[grown[i]], block);
    EXPECT_TRUE(leases(s).empty());
}

TEST(Housing, ACoupleInAFlatAreNotLodgersOfTheLandlord) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const Tenancy t = rented_flat(s, true, 1);
    for (AgentId m : t.family) ASSERT_EQ(s.pop.home[m], t.block);
    ASSERT_GE(residents(s, t.block, 0), std::max(2, home_capacity(s, t.block) - 2)) << "full enough to count lodgers";
    EXPECT_EQ(flat_head(s, t.block, 0), t.family[0]);
    const BuildingId house = place(s, BuildingKind::House);
    for (AgentId m : t.family) s.pop.pos[m] = s.world.building(house)->pos;
    settle_households(s);
    for (AgentId m : t.family) EXPECT_EQ(s.pop.home[m], t.block) << "the tenant heads the flat, not the landlord";
}

TEST(Housing, AChildDoesNotSpendTheMoneyOfAParentInAnotherFlat) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, false, 1);
    const AgentId parent = family[0], child = family[1];
    const BuildingId block = place(s, BuildingKind::Apartment);
    set_money(s, parent, 5000);
    set_money(s, child, 0);
    live_in(s, parent, block, 1);
    live_in(s, child, block, 2);
    EXPECT_EQ(observe(s, child, Trigger::Idle, ObservationLimits{}).modern.spendable, 0);
    live_in(s, child, block, 1);
    EXPECT_EQ(observe(s, child, Trigger::Idle, ObservationLimits{}).modern.spendable, 5000);
}

TEST(Housing, AFlatDoesNotCountTheBlocksStorageAsItsFood) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    AgentId w = kNoAgent, m = kNoAgent;
    for (AgentId a : adults(s)) {
        if (s.pop.sex[a] == Sex::Female && w == kNoAgent && wanted_children(s.cfg.simulation.seed, a) > 0) w = a;
        else if (s.pop.sex[a] == Sex::Male && m == kNoAgent) m = a;
    }
    ASSERT_NE(w, kNoAgent);
    ASSERT_NE(m, kNoAgent);
    unpair(s, w);
    unpair(s, m);
    s.pop.partner[w] = m;
    s.pop.partner[m] = w;
    s.pop.age_years[w] = 25.0f;
    s.pop.pregnant_since[w] = kNever;
    for (AgentId x : {w, m}) {
        s.pop.needs[x] = Needs{};
        s.pop.inventory[x][idx(Resource::Food)] = 0;
    }
    for (AgentId k = 0; k < s.pop.size(); ++k)
        if (s.pop.mother[k] == w) s.pop.mother[k] = kNoAgent;
    const BuildingId house = place(s, BuildingKind::House);
    s.world.building(house)->storage[idx(Resource::Food)] = 10;
    live_in(s, w, house);
    live_in(s, m, house);
    ASSERT_EQ(conception_gate(s, w), ConceptionGate::Ok) << "a house's storage is its family's food";

    const BuildingId block = place(s, BuildingKind::Apartment);
    s.world.building(block)->storage[idx(Resource::Food)] = 100;
    live_in(s, w, block, 2);
    live_in(s, m, block, 2);
    EXPECT_EQ(conception_gate(s, w), ConceptionGate::NoFoodAtHome) << "the block's storage is not this flat's";
    s.world.building(house)->storage[idx(Resource::Food)] = 0;
    s.pop.inventory[w][idx(Resource::Food)] = 10;
    EXPECT_EQ(conception_gate(s, w), ConceptionGate::Ok);
}

namespace {

BuildingId apartment_site(WorldState& s, AgentId owner) {
    const auto lot = housing_lot(s, s.world.plaza());
    EXPECT_TRUE(lot.has_value());
    const BuildingId id = s.world.add_building(BuildingKind::Apartment, *lot, owner, s.now());
    s.world.building(id)->complete = false;
    s.modern.spot_cache = ProductionSpotCache{};
    return id;
}

void stock_block_site(WorldState& s, BuildingId id) {
    Building& site = *s.world.building(id);
    const BuildingSpec spec = spec_of(BuildingKind::Apartment);
    for (auto [r, n] : {std::pair{Resource::Wood, spec.wood}, std::pair{Resource::Stone, spec.stone}}) {
        site.delivered[idx(r)] = n;
        s.ledger.imported[idx(r)] += n;
        s.ledger.transformed[idx(r)] += n;
    }
    s.modern.site_brick.emplace_back(id, spec.brick);
    s.modern.materials.brick_imported += spec.brick;
}

// Adults outside `keep` lose their homes until four people look for one; the last of them, at the town centre, gets
// the money for a block.
AgentId next_investor(WorldState& s, const std::vector<AgentId>& keep) {
    std::vector<AgentId> others;
    for (AgentId a : adults(s))
        if (std::ranges::find(keep, a) == keep.end()) others.push_back(a);
    EXPECT_GE(others.size(), 5u);
    const AgentId investor = others.back();
    for (std::size_t i = 0; home_seekers(s) < kApartmentSeekers && i + 1 < others.size(); ++i) live_in(s, others[i], kNoBuilding);
    EXPECT_GE(home_seekers(s), kApartmentSeekers);
    s.pop.pos[investor] = s.world.plaza();
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    set_money(s, investor, home_bill(s, BuildingKind::Apartment) + living_reserve(s, investor));
    s.modern.spot_cache = ProductionSpotCache{};
    return investor;
}

}  // namespace

TEST(Housing, AnInvestorWhoDiesMidBuildLeavesTheSiteToTheHeir) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const auto grown = adults(s);
    const AgentId investor = grown[0], heir = grown[1];
    unpair(s, investor);
    unpair(s, heir);
    s.pop.partner[investor] = heir;
    s.pop.partner[heir] = investor;
    set_money(s, investor, 20000);
    set_money(s, heir, 20000);
    const BuildingId site = apartment_site(s, investor);
    stock_block_site(s, site);
    const AgentId rival = next_investor(s, {investor, heir});
    EXPECT_FALSE(validate(s, rival, build(BuildingKind::Apartment)).ok) << "the investor is still paying for a block";

    die(s, investor, Resource::Count, "old age");
    EXPECT_EQ(s.world.building(site)->owner, heir);
    EXPECT_EQ(site_brick_delivered(s, site), spec_of(BuildingKind::Apartment).brick) << "the site keeps what was delivered";
    EXPECT_FALSE(validate(s, rival, build(BuildingKind::Apartment)).ok) << "the heir's block is still under way";

    const AgentId builder = town_builder(s, {heir, rival}, s.world.building(site)->pos);
    const auto heir_money = s.modern.people[heir].money;
    builder_shift(s, builder);
    EXPECT_EQ(s.world.building(site)->labour, kBuilderShiftLabour) << "the heir's site goes on";
    EXPECT_EQ(heir_money - s.modern.people[heir].money, kBuilderShiftLabour * labour_price(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, AnInvestorWhoLeavesMidBuildDoesNotHoldBackTheNextBlock) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const AgentId investor = adults(s)[0];
    unpair(s, investor);
    for (AgentId k = 0; k < s.pop.size(); ++k)
        if (s.pop.mother[k] == investor || s.pop.father[k] == investor) s.pop.mother[k] = s.pop.father[k] = kNoAgent;
    const BuildingId site = apartment_site(s, investor);
    const AgentId rival = next_investor(s, {investor});
    // Short of a day's food, yet enough for the next unit of labour on the site.
    set_money(s, investor, s.modern.districts[district_index(s, investor)].food_price - 1);
    ASSERT_GE(s.modern.people[investor].money, labour_price(s));
    ASSERT_TRUE(site_fundable(s, *s.world.building(site)));
    EXPECT_FALSE(validate(s, rival, build(BuildingKind::Apartment)).ok);

    s.cfg.modern.departure = 1.0f;
    for (AgentId a = 0; a < s.pop.size(); ++a) s.pop.needs[a].hunger = 0.0f;
    s.pop.needs[investor].hunger = 90.0f;
    s.pop.age_years[investor] = 30.0f;
    modern_departures(s);
    ASSERT_FALSE(s.pop.alive[investor]);
    EXPECT_FALSE(site_fundable(s, *s.world.building(site)));
    const Validation v = validate(s, rival, build(BuildingKind::Apartment));
    EXPECT_TRUE(v.ok) << v.why;
    EXPECT_TRUE(observe(s, rival, Trigger::Idle, ObservationLimits{}).modern.can_build_home[home_index(BuildingKind::Apartment)]);
}

TEST(Housing, ABrokeInvestorDoesNotHoldBackTheNextBlock) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const AgentId investor = adults(s)[0];
    const BuildingId site = apartment_site(s, investor);
    const AgentId rival = next_investor(s, {investor});
    set_money(s, investor, 0);
    EXPECT_FALSE(site_fundable(s, *s.world.building(site)));
    const Validation v = validate(s, rival, build(BuildingKind::Apartment));
    EXPECT_TRUE(v.ok) << v.why;
    set_money(s, investor, 20000);
    EXPECT_FALSE(validate(s, rival, build(BuildingKind::Apartment)).ok) << "with money again the investor's block comes first";
}

TEST(Housing, ATenantsPartnerPaysTheRentTheTenantCannot) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const Tenancy t = rented_flat(s, true, 0);
    const AgentId head = t.family[0], partner = t.family[1];
    ASSERT_EQ(s.pop.home[partner], t.block);
    const std::int64_t rent = expected_rent(s);
    set_money(s, head, rent / 2);
    set_money(s, partner, 100);
    const auto landlord_money = s.modern.people[t.landlord].money;
    const auto total = modern_money_total(s);
    for (int day = 0; day < s.cfg.modern.evict_after_days + 1; ++day) housing_daily(s);
    for (AgentId m : t.family) EXPECT_EQ(s.pop.home[m], t.block) << "#" << m;
    EXPECT_EQ(lease_of(s, t.block, 0)->unpaid_days, 0);
    EXPECT_EQ(s.modern.people[head].money, 0) << "the tenant pays first";
    const std::int64_t paid = rent * (s.cfg.modern.evict_after_days + 1);
    EXPECT_EQ(s.modern.people[partner].money, 100 - (paid - rent / 2));
    EXPECT_EQ(s.modern.people[t.landlord].money - landlord_money, paid);
    EXPECT_EQ(modern_money_total(s), total);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, HomeSeekersAreTheHomelessAndTheCrowdedAdults) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const auto grown = adults(s);
    ASSERT_GE(grown.size(), 8u);
    for (std::size_t i = 0; i < 8; ++i) unpair(s, grown[i]);
    auto couple = [&](AgentId x, AgentId y) {
        s.pop.partner[x] = y;
        s.pop.partner[y] = x;
    };
    auto child_of = [&](AgentId c, AgentId parent, float age) {
        s.pop.age_years[c] = age;
        s.pop.mother[c] = kNoAgent;
        s.pop.father[c] = parent;
    };
    live_in(s, grown[0], kNoBuilding);
    // A full house_small whose family can pay for a house.
    const BuildingId small = place(s, BuildingKind::HouseSmall);
    couple(grown[1], grown[2]);
    child_of(grown[3], grown[1], 8.0f);
    for (std::size_t i = 1; i <= 3; ++i) live_in(s, grown[i], small);
    set_money(s, grown[1], 100000);
    // A house with a grown child and a young one, and no money.
    const BuildingId house = place(s, BuildingKind::House);
    couple(grown[4], grown[5]);
    child_of(grown[6], grown[4], 25.0f);
    child_of(grown[7], grown[4], 8.0f);
    for (std::size_t i = 4; i <= 7; ++i) {
        live_in(s, grown[i], house);
        set_money(s, grown[i], 0);
    }
    int homeless = 0, crowded = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult) continue;
        if (s.pop.home[a] == kNoBuilding) ++homeless;
        else crowded += home_crowded(s, a);
    }
    EXPECT_GE(homeless, 1);
    EXPECT_GE(crowded, 4) << "the small home's head and the house's three adults";
    EXPECT_EQ(home_seekers(s), homeless + crowded);
}

TEST(Housing, IllnessAtHomeStaysInItsFlat) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    auto& cfg = s.cfg.modern;
    cfg.disease = true;
    cfg.disease_household = 1.0f;
    cfg.disease_arrival = 0.0f;
    cfg.disease_recovery = 0.0f;
    cfg.infant_death = 0.0f;
    const auto grown = adults(s);
    const AgentId ill = grown[0], same = grown[1], next_door = grown[2];
    for (auto& c : s.modern.people) {
        c.sick_days = 0;
        c.immune_days = 0;
    }
    const BuildingId block = place(s, BuildingKind::Apartment);
    live_in(s, ill, block, 0);
    live_in(s, same, block, 0);
    live_in(s, next_door, block, 1);
    s.modern.people[ill].sick_days = 1;
    modern_daily(s);
    EXPECT_TRUE(s.modern.people[same].sick()) << "the same flat catches it";
    EXPECT_FALSE(s.modern.people[next_door].sick()) << "the flat next door is another home";
}

TEST(Housing, AnInfantInAFlatDoesNotEatTheBlocksStorage) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto grown = adults(s);
    const AgentId mother = grown[0], baby = grown[1];
    s.pop.age_years[baby] = 0.2f;
    s.pop.mother[baby] = mother;
    s.pop.father[baby] = kNoAgent;
    unpair(s, baby);
    s.pop.inventory[mother][idx(Resource::Food)] = 0;
    const BuildingId block = place(s, BuildingKind::Apartment);
    s.world.building(block)->storage[idx(Resource::Food)] = 10;
    live_in(s, mother, block, 2);
    live_in(s, baby, block, 2);
    s.pop.pos[mother] = s.world.building(block)->pos;
    s.pop.needs[baby].hunger = 80.0f;
    tick_births_and_care(s);
    EXPECT_EQ(s.world.building(block)->storage[idx(Resource::Food)], 10);
    EXPECT_FLOAT_EQ(s.pop.needs[baby].hunger, 80.0f);

    const BuildingId house = place(s, BuildingKind::House);
    s.world.building(house)->storage[idx(Resource::Food)] = 10;
    live_in(s, mother, house);
    live_in(s, baby, house);
    s.pop.pos[mother] = s.world.building(house)->pos;
    tick_births_and_care(s);
    EXPECT_EQ(s.world.building(house)->storage[idx(Resource::Food)], 9) << "a house's storage feeds its baby";
    EXPECT_LT(s.pop.needs[baby].hunger, 80.0f);
}

TEST(Housing, AnOwnerLivesInTheirOwnBlockRentFree) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const AgentId owner = adults(s)[0];
    unpair(s, owner);
    live_in(s, owner, kNoBuilding);
    const BuildingId block = finished_block(s, owner);
    no_empty_house(s);
    set_money(s, owner, 0);
    std::vector<SimEvent> signed_up;
    s.on_event = [&](const SimEvent& e) {
        if (e.kind == EventKind::LeaseSigned) signed_up.push_back(e);
    };
    settle_households(s);
    ASSERT_EQ(s.pop.home[owner], block) << "no deposit needed in one's own block";
    const std::uint8_t flat = s.pop.flat[owner];
    EXPECT_TRUE(signed_up.empty());
    EXPECT_FALSE(lease_of(s, block, flat)->live);

    const auto total = modern_money_total(s);
    for (int day = 0; day < s.cfg.modern.evict_after_days + 1; ++day) housing_daily(s);
    s.on_event = nullptr;
    EXPECT_EQ(s.pop.home[owner], block) << "nothing to pay, so nothing to be evicted for";
    EXPECT_FALSE(lease_of(s, block, flat)->live);
    EXPECT_TRUE(signed_up.empty());
    EXPECT_EQ(s.modern.housing.leases_signed, 0u);
    EXPECT_EQ(s.modern.housing.rent_paid, 0);
    EXPECT_EQ(s.modern.housing.evictions, 0u);
    EXPECT_EQ(modern_money_total(s), total);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Housing, AHouseholdLeftInABlockThatIsNoLongerItsOwnStartsPayingRent) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto grown = adults(s);
    const AgentId owner = grown[0];
    unpair(s, owner);
    live_in(s, owner, kNoBuilding);
    const BuildingId block = finished_block(s, owner);
    no_empty_house(s);
    settle_households(s);
    ASSERT_EQ(s.pop.home[owner], block);
    const std::uint8_t flat = s.pop.flat[owner];
    const AgentId buyer = outsider(s, {owner});
    set_money(s, owner, 1000);

    hand_over_blocks(s, owner, buyer);
    ASSERT_EQ(s.world.building(block)->owner, buyer);
    std::vector<SimEvent> signed_up;
    s.on_event = [&](const SimEvent& e) {
        if (e.kind == EventKind::LeaseSigned) signed_up.push_back(e);
    };
    const auto buyer_money = s.modern.people[buyer].money;
    housing_daily(s);
    s.on_event = nullptr;
    ASSERT_EQ(signed_up.size(), 1u);
    EXPECT_EQ(signed_up[0].a, owner);
    EXPECT_EQ(signed_up[0].b, buyer);
    const Lease* lease = lease_of(s, block, flat);
    EXPECT_TRUE(lease->live);
    EXPECT_EQ(lease->tenant, owner);
    EXPECT_EQ(s.modern.people[owner].money, 1000 - expected_rent(s)) << "at the block's current rent, from that day";
    EXPECT_EQ(s.modern.people[buyer].money - buyer_money, expected_rent(s));
    EXPECT_TRUE(modern_money_ok(s));

    hand_over_blocks(s, buyer, owner);
    housing_daily(s);
    EXPECT_FALSE(lease_of(s, block, flat)->live) << "a tenant who comes to own the block stops paying";
    EXPECT_EQ(s.pop.home[owner], block);
}

TEST(Housing, AnHeirWithAnInheritedBlockSiteCanStillLayOutTheirOwnHome) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const auto grown = adults(s);
    const AgentId investor = grown[0], heir = grown[1];
    unpair(s, investor);
    unpair(s, heir);
    s.pop.partner[investor] = heir;
    s.pop.partner[heir] = investor;
    const BuildingId site = apartment_site(s, investor);
    die(s, investor, Resource::Count, "old age");
    ASSERT_EQ(s.world.building(site)->owner, heir);
    ASSERT_FALSE(s.world.building(site)->complete);
    live_in(s, heir, kNoBuilding);
    set_money(s, heir, 100000);
    s.modern.spot_cache = ProductionSpotCache{};

    const BuildingKind kind = choose_home_kind(s, heir);
    const Validation v = validate(s, heir, build(kind));
    EXPECT_TRUE(v.ok) << v.why;
    EXPECT_TRUE(observe(s, heir, Trigger::Idle, ObservationLimits{}).modern.can_build_home[home_index(kind)]);

    const auto lot = housing_lot(s, s.pop.pos[heir]);
    ASSERT_TRUE(lot.has_value());
    const BuildingId house = s.world.add_building(kind, *lot, heir, s.now());
    s.world.building(house)->complete = false;
    s.modern.spot_cache = ProductionSpotCache{};
    // Out of reach of the site, so the build is a new home rather than work on this one.
    s.pop.pos[heir] = Vec2i{lot->x + 3 < s.world.width() ? lot->x + 3 : lot->x - 3, lot->y};
    const Validation own = validate(s, heir, build(kind));
    EXPECT_TRUE(own.why.starts_with("you already started a house")) << own.why;
}

TEST(Housing, TheSummaryHasOneHousingSampleADay) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    sim->run_ticks(3 * kTicksPerDay);
    const auto& days = s.modern.housing_days;
    ASSERT_FALSE(days.empty());
    ASSERT_EQ(days.size() + 1, s.modern.macro.size()) << "the macro series also holds the opening day";
    for (std::size_t i = 0; i < days.size(); ++i) EXPECT_EQ(days[i].day, s.modern.macro[i + 1].day);
    const auto j = housing_json(s);
    ASSERT_EQ(j["days"].size(), days.size());
    EXPECT_EQ(j["days"].back()["day"], days.back().day);
    EXPECT_EQ(j["days"].back()["over_capacity"], days.back().over_capacity);

    const HousingDay now = housing_day(s);
    EXPECT_EQ(now.homeless, homeless_adults(s));
    EXPECT_EQ(now.home_seekers, home_seekers(s));
    int homes = 0, finished = 0, people = 0;
    for (const int n : now.homes) homes += n;
    for (const auto& b : s.world.buildings()) finished += b.complete && row_of(b.kind).family == Family::Housing;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.home[a] != kNoBuilding) {
            const Building* b = s.world.building(s.pop.home[a]);
            people += b->complete && row_of(b->kind).family == Family::Housing;
        }
    EXPECT_EQ(homes, finished);
    EXPECT_EQ(now.residents, people);
    EXPECT_GT(now.capacity, 0);
}

TEST(Housing, CrowdingIsTheMeanOverDaysTenToFiftyNine) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    s.modern.housing_days.clear();
    EXPECT_TRUE(housing_json(s)["crowding_mean_10_59"].is_null()) << "no day in the window";
    double over = 0, homeless = 0;
    for (int d = 0; d <= 70; ++d) {
        HousingDay h;
        h.day = d;
        h.over_capacity = d;
        h.homeless = d % 2 == 0 ? 3 : 0;
        s.modern.housing_days.push_back(h);
        if (d >= 10 && d <= 59) {
            over += h.over_capacity;
            homeless += h.homeless;
        }
    }
    const auto j = housing_json(s);
    EXPECT_EQ(j["days_10_59"], 50);
    EXPECT_DOUBLE_EQ(j["over_capacity_mean_10_59"].get<double>(), over / 50);
    EXPECT_DOUBLE_EQ(j["homeless_mean_10_59"].get<double>(), homeless / 50);
    EXPECT_DOUBLE_EQ(j["crowding_mean_10_59"].get<double>(), (over + homeless) / 50);
}

TEST(Housing, AResumedRunKeepsTheHousingSeries) {
    auto sim = make_village(10, true);
    sim->run_ticks(12 * kTicksPerDay);
    ASSERT_FALSE(sim->state().modern.housing_days.empty());
    const auto path = test::temp_dir("housing-days-snap") / "s.snap";
    sim->save(path);
    sim->run_ticks(3 * kTicksPerDay);
    const auto straight = housing_json(sim->state());
    ASSERT_GT(straight["days_10_59"].get<int>(), 0);

    auto resumed = make_sim(false, 99);
    resumed->load(path);
    resumed->run_ticks(3 * kTicksPerDay);
    const auto again = housing_json(resumed->state());
    EXPECT_EQ(again["days"], straight["days"]);
    EXPECT_EQ(again["days_10_59"], straight["days_10_59"]);
    EXPECT_EQ(again["crowding_mean_10_59"], straight["crowding_mean_10_59"]);
    EXPECT_EQ(state_hash(resumed->state()), state_hash(sim->state()));
    std::filesystem::remove(path);
}

TEST(Housing, MeanRentCountsOnlyLiveLeases) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    finished_block(s, adults(s)[0]);
    ASSERT_GE(s.modern.leases.size(), 3u);
    EXPECT_EQ(mean_rent(s), 0.0) << "nothing let";
    for (auto& l : s.modern.leases) l.rent = 90;
    s.modern.leases[0].live = true;
    s.modern.leases[0].rent = 10;
    s.modern.leases[1].live = true;
    s.modern.leases[1].rent = 20;
    EXPECT_DOUBLE_EQ(mean_rent(s), 15.0);
    EXPECT_DOUBLE_EQ(housing_json(s)["mean_rent"].get<double>(), 15.0);
}

TEST(Housing, ATownWithNoLotNearAHomelessFamilyGrowsAStreetWithoutARefusal) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    // A couple, so neither pairs up into someone else's home.
    const auto family = homeless_family(s, true, 0);
    const AgentId head = family[0];
    set_money(s, head, 100000);
    town_builder(s, family, s.world.plaza());
    no_empty_house(s);
    const std::vector<Vec2i> lots = roadside_lots(s);
    for (Vec2i p : lots) flood(s, p);
    s.modern.spot_cache = ProductionSpotCache{};
    ASSERT_FALSE(housing_lot(s, s.pop.pos[head]).has_value());
    ASSERT_TRUE(std::ranges::any_of(street_ends(s), [&](const StreetEnd& e) { return open_grass(s, e.ahead); }));
    EXPECT_FALSE(observe(s, head, Trigger::Idle, ObservationLimits{}).modern.can_build_home[home_index(BuildingKind::House)])
        << "with no lot the Build is never offered, so it is never refused";

    std::vector<std::string> extended;
    s.on_event = [&](const SimEvent& e) {
        if (e.kind == EventKind::ActionCompleted && e.note.find("extended the street") != std::string::npos) extended.push_back(e.note);
    };
    const auto paved_before = paved_tiles(s).size();
    sim->run_ticks(3 * kTicksPerDay);
    s.on_event = nullptr;
    EXPECT_FALSE(extended.empty());
    EXPECT_GT(paved_tiles(s).size(), paved_before);
    const auto j = housing_json(s);
    EXPECT_EQ(j["lot_extensions_owed"].get<int>(), s.modern.lot_extensions_owed);
    EXPECT_EQ(j["lot_refusals_recent"].get<int>(), s.modern.lot_refusals_recent());
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Housing, TheTileStraightOnFromAStreetEndIsNotALot) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    std::optional<StreetEnd> open;
    for (const auto& e : street_ends(s))
        if (!open && open_grass(s, e.ahead) && s.world.at(e.ahead).road == kNoRoad) open = e;
    ASSERT_TRUE(open.has_value());
    ASSERT_TRUE(free_lot(s, open->ahead) && lot_beside_road(s, open->ahead)) << "beside a street, so a lot but for the end";
    s.modern.spot_cache = ProductionSpotCache{};
    const auto& lots = roadside_lots(s);
    EXPECT_EQ(std::ranges::find(lots, open->ahead), lots.end());
    const auto lot = housing_lot(s, open->ahead);
    ASSERT_TRUE(lot.has_value());
    EXPECT_FALSE(*lot == open->ahead);
}

TEST(Housing, AStalledBlockNearbyDoesNotStopARivalLayingOutTheNext) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const AgentId investor = adults(s)[0];
    const BuildingId site = apartment_site(s, investor);
    const AgentId rival = next_investor(s, {investor});
    set_money(s, investor, 0);
    ASSERT_FALSE(site_fundable(s, *s.world.building(site)));
    const auto o = observe(s, rival, Trigger::Idle, ObservationLimits{});
    ASSERT_TRUE(std::ranges::any_of(o.sites, [](const SeenSite& st) { return st.kind == BuildingKind::Apartment && st.distance <= 5; }));
    ASSERT_TRUE(o.modern.can_build_home[home_index(BuildingKind::Apartment)]);
    EXPECT_TRUE(lays_out(o, BuildingKind::Apartment));
}

TEST(Housing, ADeadOwnersHomeSiteNearbyDoesNotStopAHomelessFamilyLayingOutItsOwn) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, true, 1);
    const AgentId head = family[0];
    set_money(s, head, 100000);
    ASSERT_EQ(choose_home_kind(s, head), BuildingKind::House);
    const AgentId owner = outsider(s, family);
    stocked_site(s, BuildingKind::House, owner, 0);
    s.pop.alive[owner] = 0;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    s.modern.spot_cache = ProductionSpotCache{};
    const auto o = observe(s, head, Trigger::Idle, ObservationLimits{});
    ASSERT_TRUE(std::ranges::any_of(o.sites, [](const SeenSite& st) { return st.kind == BuildingKind::House; }));
    EXPECT_EQ(laid_out_home(o), std::optional{BuildingKind::House});
}

TEST(Housing, AnEmptySmallHouseTakesInAHomelessAdult) {
    auto sim = make_village(10, true);
    auto& s = sim->state();
    const auto family = homeless_family(s, false, 0);
    const AgentId head = family[0];
    no_empty_house(s);
    const auto lot = housing_lot(s, s.world.plaza());
    ASSERT_TRUE(lot.has_value());
    const BuildingId small = s.world.add_building(BuildingKind::HouseSmall, *lot, kNoAgent, s.now());
    s.modern.spot_cache = ProductionSpotCache{};
    settle_households(s);
    EXPECT_EQ(s.pop.home[head], small);
    EXPECT_EQ(s.pop.flat[head], 0);
}

namespace {

// A tenant alone in flat 0 of a block and a single adult alone in a house_small, each holding 1000.
struct UtilityTown {
    std::unique_ptr<Simulation> sim;
    AgentId tenant = kNoAgent, small_owner = kNoAgent;
};

UtilityTown utility_town(int utilities) {
    UtilityTown t{make_village(10, true)};
    auto& s = t.sim->state();
    s.cfg.modern.utilities = utilities;
    s.cfg.modern.departure = 0.0f;
    s.cfg.modern.partner_arrival = 0.0f;
    const Tenancy flat = rented_flat(s, false, 0);
    t.tenant = flat.family[0];
    t.small_owner = outsider(s, {t.tenant, flat.landlord});
    unpair(s, t.small_owner);
    const auto lot = housing_lot(s, s.world.plaza());
    EXPECT_TRUE(lot.has_value());
    const BuildingId small = s.world.add_building(BuildingKind::HouseSmall, *lot, t.small_owner, s.now());
    s.modern.spot_cache = ProductionSpotCache{};
    live_in(s, t.small_owner, small);
    set_money(s, t.small_owner, 1000);
    EXPECT_EQ(s.pop.home[t.tenant], flat.block);
    EXPECT_EQ(residents(s, flat.block, s.pop.flat[t.tenant]), 1);
    return t;
}

}  // namespace

TEST(Housing, ASmallHouseAndAnOccupiedFlatPayUtilities) {
    auto billed = utility_town(15);
    auto unbilled = utility_town(0);
    auto& s = billed.sim->state();
    auto& f = unbilled.sim->state();
    ASSERT_EQ(billed.tenant, unbilled.tenant);
    ASSERT_EQ(billed.small_owner, unbilled.small_owner);
    modern_daily(s);
    modern_daily(f);
    for (AgentId a : {billed.tenant, billed.small_owner})
        EXPECT_EQ(f.modern.people[a].money - s.modern.people[a].money, 15) << "#" << a;
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(billed.sim->conservation_ok()) << billed.sim->conservation_report();
}

TEST(Housing, AChildCannotHaveAHomeOrABlockBuilt) {
    auto sim = make_village(16, true);
    auto& s = sim->state();
    const AgentId child = next_investor(s, {});
    s.pop.age_years[child] = kAdultAge - 2.0f;
    live_in(s, child, kNoBuilding);
    set_money(s, child, 1'000'000);
    s.modern.spot_cache = ProductionSpotCache{};
    for (BuildingKind k : kHomeKinds) EXPECT_FALSE(validate(s, child, build(k)).ok) << to_string(k);
    for (bool can : observe(s, child, Trigger::Idle, ObservationLimits{}).modern.can_build_home) EXPECT_FALSE(can);
}

TEST(Housing, WithoutHomeKindsTheMarketImportsNoBrick) {
    for (bool housing : {false, true}) {
        auto sim = make_village(10, housing);
        auto& s = sim->state();
        s.cfg.modern.commerce = false;
        AgentId shop = kNoAgent;
        for (AgentId a : adults(s))
            if (shop == kNoAgent && s.modern.people[a].job == Occupation::Shopkeeper) shop = a;
        ASSERT_NE(shop, kNoAgent);
        s.modern.ledger.initial += 1'000'000;
        s.modern.people[shop].money += 1'000'000;
        EXPECT_EQ(brick_has_a_use(s), housing);
        restock_materials(s, shop, 0);
        EXPECT_EQ(s.modern.materials.brick_imported > 0, housing) << "housing " << housing;
        EXPECT_GT(market_stock(s, Material::Wood), 0);
        EXPECT_TRUE(modern_money_ok(s));
    }
}

TEST(Housing, ASnapshotWithALeaseOnAFlatNoBuildingHasIsRejected) {
    for (bool missing_building : {false, true}) {
        auto sim = make_village(10, true);
        auto& s = sim->state();
        finished_block(s, adults(s)[0]);
        ASSERT_FALSE(s.modern.leases.empty());
        Lease& l = s.modern.leases.back();
        if (missing_building) l.building = static_cast<BuildingId>(s.world.buildings().size() + 7);
        else l.flat = static_cast<std::uint8_t>(row_of(BuildingKind::Apartment).flats);
        const auto path = test::temp_dir("housing-bad-lease") / "s.snap";
        sim->save(path);
        auto other = make_sim(false, 99);
        EXPECT_THROW(other->load(path), std::runtime_error) << "missing building " << missing_building;
    }
}
