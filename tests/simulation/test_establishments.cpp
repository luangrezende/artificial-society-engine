#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "modern/establishments.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

std::unique_ptr<Simulation> make_sim(EngineConfig cfg) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

EngineConfig modern_config(std::uint64_t seed = 42) {
    auto cfg = test::small_config(10, seed);
    cfg.world.scenario = "modern_village";
    return cfg;
}

void grant(WorldState& s, AgentId a, std::int64_t money) {
    s.modern.ledger.initial += money - s.modern.people[a].money;
    s.modern.people[a].money = money;
}

void stock_market(WorldState& s) {
    auto* mk = s.world.building(s.modern.market_id);
    const std::uint16_t want[2] = {static_cast<std::uint16_t>(kMaterialTarget[0]), static_cast<std::uint16_t>(kMaterialTarget[1])};
    int i = 0;
    for (Resource r : {Resource::Wood, Resource::Stone}) {
        if (want[i] > mk->storage[idx(r)]) s.ledger.imported[idx(r)] += want[i] - mk->storage[idx(r)];
        mk->storage[idx(r)] = want[i++];
    }
    update_material_prices(s);
}

AgentId shopkeeper(const WorldState& s) { return holder(s, Occupation::Shopkeeper); }

// An adult who runs nothing essential, so the tests can make an owner or a worker of them.
AgentId free_adult(const WorldState& s, AgentId except = kNoAgent) {
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const Occupation j = s.modern.people[a].job;
        if (a != except && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult &&
            (j == Occupation::None || j == Occupation::Farmer || j == Occupation::Remote))
            return a;
    }
    return kNoAgent;
}

// Terrain and stock set together with the resource ledger so conservation keeps holding.
void set_tile(WorldState& s, Vec2i p, Terrain t, int amount) {
    Tile& tile = s.world.at(p);
    if (Resource r = terrain_resource(tile.terrain); r != Resource::Count) s.ledger.consumed[idx(r)] += tile.amount;
    tile.terrain = t;
    tile.amount = static_cast<std::uint16_t>(amount);
    tile.capacity = static_cast<std::uint16_t>(amount);
    s.modern.spot_cache = ProductionSpotCache{};
    if (Resource r = terrain_resource(t); r != Resource::Count) s.ledger.initial[idx(r)] += amount;
}

void clear_around(WorldState& s, Vec2i c, int r) {
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
            if (s.world.in_bounds(p) && s.world.at(p).building == kNoBuilding && chebyshev(p, c) > 0) set_tile(s, p, Terrain::Grass, 0);
        }
}

int total_on_tiles_near(const WorldState& s, Vec2i c, int r, Terrain t) {
    int sum = 0;
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
            if (s.world.in_bounds(p) && s.world.at(p).terrain == t) sum += s.world.at(p).amount;
        }
    return sum;
}

Vec2i offset(Vec2i p, int dx, int dy) { return Vec2i{static_cast<std::int16_t>(p.x + dx), static_cast<std::int16_t>(p.y + dy)}; }

struct Place {
    AgentId owner = kNoAgent;
    BuildingId id = kNoBuilding;
    Vec2i pos{};
};

// Completes a production site the way a Build does and returns the establishment's place.
Place open(WorldState& s, BuildingKind kind, AgentId owner) {
    const auto spot = free_spot_near(s, s.world.plaza(), 8);
    const BuildingId id = s.world.add_building(kind, *spot, owner, 0);
    Building* site = s.world.building(id);
    site->complete = false;
    finish_site(s, owner, *site, 0);
    return {owner, id, *spot};
}

AgentId hire(WorldState& s, AgentId w, Occupation job, BuildingId at) {
    s.modern.people[w].job = job;
    s.modern.people[w].workplace = at;
    return w;
}

std::int64_t wage_for(const WorldState& s, AgentId w, Occupation job) {
    return production_wage(job, s.modern.people[w].education);
}

}  // namespace

TEST(Establishments, OpensWhenSawmillCompletes) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 5000);
    int opened = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        opened += e.kind == EventKind::EstablishmentOpened;
    };
    const Place p = open(s, BuildingKind::Sawmill, owner);
    ASSERT_EQ(s.modern.establishments.size(), 1u);
    const Establishment* e = establishment_at(s, p.id);
    ASSERT_NE(e, nullptr);
    EXPECT_TRUE(e->open());
    EXPECT_EQ(e->cash, 1500);
    EXPECT_EQ(e->owner, owner);
    EXPECT_EQ(s.modern.people[owner].money, 3500);
    EXPECT_EQ(opened, 1);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, UnemployedTakesProductionSlot) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    for (Occupation o : {Occupation::Shopkeeper, Occupation::Doctor, Occupation::Teacher, Occupation::Builder}) {
        if (holder(s, o) != kNoAgent) continue;
        const AgentId filler = free_adult(s, worker);
        ASSERT_NE(filler, kNoAgent);
        if (filler != owner) s.modern.people[filler].job = o;
    }
    s.modern.people[worker].job = Occupation::None;
    s.pop.pos[worker] = offset(p.pos, 1, 0);
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    s.world.clock.tick = 9 * kTicksPerHour;
    Decision work;
    work.action = ActionType::Work;
    ASSERT_TRUE(validate(s, worker, work).ok) << validate(s, worker, work).why;
    begin_action(s, worker, work);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 80 && s.pop.action[worker].type == ActionType::Work; ++i) tick_actions(s, ready);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::Sawyer);
    EXPECT_EQ(s.modern.people[worker].workplace, p.id);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, SawmillShiftHarvestsAndSells) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId shop = shopkeeper(s);
    ASSERT_NE(shop, kNoAgent);
    grant(s, shop, 10000);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    clear_around(s, p.pos, kGatherReach + 2);
    for (int dx : {2, 3, 4}) set_tile(s, offset(p.pos, dx, 0), Terrain::Forest, 10);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    const int forest_before = total_on_tiles_near(s, p.pos, kGatherReach, Terrain::Forest);
    const int market_wood = market_stock(s, Material::Wood);
    const std::int64_t unit = wholesale(s, material_price(s, Material::Wood));
    const std::int64_t wage = wage_for(s, worker, Occupation::Sawyer);
    const std::int64_t worker_before = s.modern.people[worker].money;
    const std::int64_t treasury_before = s.modern.town.treasury;

    const std::string outcome = production_shift(s, worker);
    const int wood = forest_before - total_on_tiles_near(s, p.pos, kGatherReach, Terrain::Forest);
    EXPECT_EQ(wood, row_of(BuildingKind::Sawmill).recipe.out_n) << outcome;
    EXPECT_EQ(market_stock(s, Material::Wood), market_wood + wood);
    const Establishment* e = establishment_at(s, p.id);
    EXPECT_EQ(e->cash, 1500 + wood * unit - wage);
    EXPECT_EQ(e->day_revenue, wood * unit);
    EXPECT_EQ(e->day_costs, wage);
    const std::int64_t tax = wage * s.modern.town.tax_pct / 100;
    EXPECT_EQ(s.modern.people[worker].money, worker_before + wage - tax);
    EXPECT_EQ(s.modern.town.treasury, treasury_before + tax);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, BrickworksMakesBrickFromClayAndWood) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    grant(s, shopkeeper(s), 20000);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Brickworks, owner);
    clear_around(s, p.pos, kClayReach + 2);
    set_tile(s, offset(p.pos, 3, 0), Terrain::Water, 0);
    auto* b = s.world.building(p.id);
    b->storage[idx(Resource::Wood)] = 3;
    s.ledger.imported[idx(Resource::Wood)] += 3;
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Brickmaker, p.id);

    const std::string outcome = production_shift(s, worker);
    const auto& l = s.modern.materials;
    const int made = row_of(BuildingKind::Brickworks).recipe.out_n;
    EXPECT_EQ(l.brick_made, made) << outcome;
    EXPECT_EQ(l.clay_dug, 4);
    EXPECT_EQ(l.clay_used, 4);
    EXPECT_EQ(b->storage[idx(Resource::Wood)], 2);
    EXPECT_EQ(modern_brick_total(s), made);
    EXPECT_EQ(s.modern.market.brick_stock, made);
    EXPECT_EQ(modern_clay_total(s), 0);
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, NoForestLeftYieldsNothingAndCloses) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    grant(s, shopkeeper(s), 10000);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    clear_around(s, p.pos, kGatherReach + 2);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    int closed = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        closed += e.kind == EventKind::EstablishmentClosed;
    };
    for (int day = 0; day < kCloseAfterLosingDays; ++day) {
        EXPECT_TRUE(establishment_at(s, p.id)->open()) << "day " << day;
        production_shift(s, worker);
        s.world.clock.tick += kTicksPerDay;
        establishments_daily(s);
    }
    const Establishment* e = establishment_at(s, p.id);
    EXPECT_FALSE(e->open());
    EXPECT_EQ(closed, 1);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::None);
    EXPECT_EQ(s.modern.people[worker].workplace, kNoBuilding);
    EXPECT_EQ(e->cash, 0);
    EXPECT_EQ(s.world.building(p.id)->owner, owner);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, UnpaidWorkerLeaves) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    clear_around(s, p.pos, kGatherReach + 2);
    Establishment* e = establishment_at(s, p.id);
    s.modern.people[owner].money += e->cash;
    e->cash = 0;
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    const auto unpaid = s.modern.counters.shifts_unpaid;
    production_shift(s, worker);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::None);
    EXPECT_EQ(s.modern.people[worker].workplace, kNoBuilding);
    EXPECT_EQ(s.modern.counters.shifts_unpaid, unpaid + 1);
    EXPECT_TRUE(modern_money_ok(s));
}

namespace {

// Moves money between the owner's purse and the till so the books stay balanced.
void set_till(WorldState& s, Establishment& e, std::int64_t cash) {
    s.modern.people[e.owner].money += e.cash - cash;
    e.cash = cash;
}

}  // namespace

TEST(Establishments, AVacancyIsOfferedOnlyWhenTheTillPaysThatWorker) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    const AgentId schooled = free_adult(s, owner);
    ASSERT_NE(schooled, kNoAgent);
    AgentId unschooled = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && unschooled == kNoAgent; ++a)
        if (a != owner && a != schooled && s.pop.alive[a]) unschooled = a;
    ASSERT_NE(unschooled, kNoAgent);
    s.modern.people[schooled].education = 1.0f;
    s.modern.people[unschooled].education = 0.0f;
    const std::int64_t base = wage_for(s, unschooled, Occupation::Sawyer);
    const std::int64_t dear = wage_for(s, schooled, Occupation::Sawyer);
    ASSERT_LT(base, dear);
    set_till(s, *establishment_at(s, p.id), (base + dear) / 2);

    EXPECT_FALSE(free_slot(s, schooled).has_value());
    const auto slot = free_slot(s, unschooled);
    ASSERT_TRUE(slot.has_value());
    EXPECT_EQ(slot->first, Occupation::Sawyer);
    EXPECT_EQ(slot->second, p.id);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, ABrickworksVacancyAlsoNeedsTheWoodForTheShift) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Brickworks, owner);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    s.modern.people[worker].education = 0.0f;
    ASSERT_EQ(s.world.building(p.id)->storage[idx(Resource::Wood)], 0);
    const std::int64_t wage = wage_for(s, worker, Occupation::Brickmaker);
    const std::int64_t wood = static_cast<std::int64_t>(row_of(BuildingKind::Brickworks).recipe.in2_n) * material_price(s, Material::Wood);
    Establishment& e = *establishment_at(s, p.id);

    set_till(s, e, wage + wood - 1);
    EXPECT_FALSE(free_slot(s, worker).has_value());
    set_till(s, e, wage + wood);
    EXPECT_TRUE(free_slot(s, worker).has_value());
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, ATillShortOfTheRealPayrollClosesOutOfCash) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    s.modern.people[worker].education = 1.0f;
    const JobSlots jobs = row_of(BuildingKind::Sawmill).jobs;
    const std::int64_t payroll = wage_for(s, worker, Occupation::Sawyer) + (jobs.count - 1) * base_wage_of(Occupation::Sawyer);
    Establishment& e = *establishment_at(s, p.id);
    set_till(s, e, payroll - 1);
    ASSERT_GE(e.cash, base_wage_of(Occupation::Sawyer) * jobs.count);

    establishments_daily(s);
    EXPECT_FALSE(establishment_at(s, p.id)->live());
    EXPECT_EQ(s.modern.people[worker].job, Occupation::None);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, AnIdleBrickworksWithUnsoldStockAndATillShortOfAShiftCloses) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Brickworks, owner);
    ASSERT_EQ(s.world.building(p.id)->storage[idx(Resource::Wood)], 0);
    constexpr std::uint16_t kUnsold = 50;
    establishment_at(s, p.id)->stock[static_cast<std::size_t>(Material::Brick)] = kUnsold;
    s.modern.materials.brick_made += kUnsold;
    const std::int64_t wood = static_cast<std::int64_t>(row_of(BuildingKind::Brickworks).recipe.in2_n) * material_price(s, Material::Wood);
    set_till(s, *establishment_at(s, p.id), production_wage(Occupation::Brickmaker, 0.0f) + wood - 1);
    int closed = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& ev) {
        if (previous) previous(ev);
        closed += ev.kind == EventKind::EstablishmentClosed;
    };

    for (int day = 0; day < kCloseAfterLosingDays; ++day) {
        EXPECT_TRUE(establishment_at(s, p.id)->open()) << "day " << day;
        s.world.clock.tick += kTicksPerDay;
        establishments_daily(s);
    }
    EXPECT_FALSE(establishment_at(s, p.id)->open());
    EXPECT_EQ(closed, 1);
    EXPECT_EQ(establishment_at(s, p.id)->cash, 0);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, AWorkerLeftUnpaidIsNotRehiredUntilTheTillCanPay) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    clear_around(s, p.pos, kGatherReach + 2);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    s.modern.people[worker].education = 1.0f;
    const std::int64_t wage = wage_for(s, worker, Occupation::Sawyer);
    Establishment& e = *establishment_at(s, p.id);
    set_till(s, e, base_wage_of(Occupation::Sawyer));
    ASSERT_LT(e.cash, wage);
    std::vector<std::string> notes;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& ev) {
        if (previous) previous(ev);
        if (ev.kind == EventKind::JobChanged && ev.a == worker) notes.push_back(ev.note);
    };

    production_shift(s, worker);
    ASSERT_EQ(notes, std::vector<std::string>{"left: unpaid"});
    ASSERT_EQ(s.modern.people[worker].job, Occupation::None);
    ++s.world.clock.tick;
    EXPECT_FALSE(free_slot(s, worker).has_value());

    set_till(s, e, wage);
    const auto slot = free_slot(s, worker);
    ASSERT_TRUE(slot.has_value());
    EXPECT_EQ(slot->second, p.id);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, OwnerDeathClosesAndCashGoesToHeirs) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    AgentId owner = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].job != Occupation::Shopkeeper && s.pop.partner[a] != kNoAgent && s.pop.alive[s.pop.partner[a]]) owner = a;
    ASSERT_NE(owner, kNoAgent);
    const AgentId partner = s.pop.partner[owner];
    grant(s, owner, 5000);
    const std::int64_t partner_before = s.modern.people[partner].money;
    const Place p = open(s, BuildingKind::Sawmill, owner);
    ASSERT_EQ(establishment_at(s, p.id)->cash, 1500);
    s.pop.alive[owner] = false;
    modern_on_death(s, owner);
    const Establishment* e = establishment_at(s, p.id);
    EXPECT_FALSE(e->open());
    EXPECT_EQ(s.modern.people[partner].money, partner_before + 5000);
    EXPECT_EQ(s.modern.people[owner].money, 0);
    EXPECT_EQ(s.world.building(p.id)->owner, kNoAgent);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, NoShopkeeperStockStaysWithProducer) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    clear_around(s, p.pos, kGatherReach + 2);
    for (int dx = -3; dx <= 3; ++dx) set_tile(s, offset(p.pos, dx, 2), Terrain::Forest, 100);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].job == Occupation::Shopkeeper) s.modern.people[a].job = Occupation::None;
    const auto& recipe = row_of(BuildingKind::Sawmill).recipe;
    const int cap = 2 * recipe.out_n * row_of(BuildingKind::Sawmill).jobs.count;
    const auto* b = s.world.building(p.id);
    std::string outcome;
    for (int i = 0; i < 8; ++i) outcome = production_shift(s, worker);
    EXPECT_LE(b->storage[idx(Resource::Wood)], cap);
    EXPECT_GT(b->storage[idx(Resource::Wood)] + recipe.out_n, cap);
    EXPECT_NE(outcome.find("storage full"), std::string::npos) << outcome;
    EXPECT_EQ(market_stock(s, Material::Wood), kMaterialTarget[0]);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, SnapshotMidRunSameHash) {
    struct Saved {
        BuildingId open = kNoBuilding, pending = kNoBuilding;
        AgentId worker = kNoAgent;
    };
    auto build = [] {
        auto sim = make_sim(modern_config(7));
        auto& s = sim->state();
        const AgentId owner = free_adult(s);
        grant(s, owner, 5000);
        open(s, BuildingKind::Sawmill, owner);
        return sim;
    };
    // The same hands-on state in both runs: a worker and stock at the open sawmill, a half-delivered escrowed quarry site.
    auto dress = [](Simulation& sim) {
        auto& s = sim.state();
        Saved out;
        for (const auto& e : s.modern.establishments)
            if (e.open() && s.world.building(e.building)->kind == BuildingKind::Sawmill) out.open = e.building;
        if (out.open == kNoBuilding) return out;
        const AgentId owner = establishment_at(s, out.open)->owner;
        out.worker = hire(s, free_adult(s, owner), Occupation::Sawyer, out.open);
        s.world.building(out.open)->storage[idx(Resource::Wood)] += 9;
        s.ledger.imported[idx(Resource::Wood)] += 9;
        AgentId starter = kNoAgent;
        for (AgentId a = 0; a < s.pop.size() && starter == kNoAgent; ++a)
            if (a != owner && a != out.worker && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.modern.people[a].job != Occupation::Shopkeeper)
                starter = a;
        if (starter == kNoAgent) return out;
        grant(s, starter, kStartCash);
        const auto spot = free_spot_near(s, s.world.plaza(), 10);
        out.pending = s.world.add_building(BuildingKind::Quarry, *spot, starter, s.now());
        Building* site = s.world.building(out.pending);
        site->complete = false;
        begin_production_site(s, starter, out.pending);
        site->delivered[idx(Resource::Wood)] = 3;
        s.ledger.imported[idx(Resource::Wood)] += 3;
        s.ledger.transformed[idx(Resource::Wood)] += 3;
        Establishment* e = establishment_at(s, out.pending);
        e->progress_mark = 3;
        e->progress_day = s.world.clock.day();
        return out;
    };
    auto straight = build();
    straight->run_ticks(3 * kTicksPerDay);
    auto interrupted = build();
    interrupted->run_ticks(3 * kTicksPerDay);
    ASSERT_EQ(state_hash(interrupted->state()), state_hash(straight->state()));
    const Saved kept = dress(*straight);
    const Saved saved = dress(*interrupted);
    ASSERT_EQ(state_hash(interrupted->state()), state_hash(straight->state()));

    const auto& s = interrupted->state();
    ASSERT_NE(saved.open, kNoBuilding);
    ASSERT_NE(saved.pending, kNoBuilding);
    ASSERT_EQ(saved.pending, kept.pending);
    const Establishment* running = establishment_at(s, saved.open);
    ASSERT_TRUE(running->open());
    EXPECT_EQ(s.modern.people[saved.worker].workplace, saved.open);
    EXPECT_EQ(s.modern.people[saved.worker].job, Occupation::Sawyer);
    EXPECT_GT(s.world.building(saved.open)->storage[idx(Resource::Wood)], 0);
    const Establishment* pending = establishment_at(s, saved.pending);
    ASSERT_NE(pending, nullptr);
    EXPECT_TRUE(pending->live());
    EXPECT_FALSE(pending->open());
    EXPECT_EQ(pending->cash, kStartCash);
    EXPECT_EQ(pending->progress_mark, 3);
    EXPECT_EQ(s.world.building(saved.pending)->delivered[idx(Resource::Wood)], 3);
    EXPECT_FALSE(s.world.building(saved.pending)->complete);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(interrupted->conservation_ok()) << interrupted->conservation_report();

    const auto path = test::temp_dir("establishments-snap") / "s.snap";
    interrupted->save(path);
    auto resumed = make_sim(modern_config(1234));
    resumed->load(path);
    ASSERT_EQ(resumed->state().modern.establishments.size(), straight->state().modern.establishments.size());
    EXPECT_EQ(state_hash(resumed->state()), state_hash(straight->state()));

    const Establishment* loaded = establishment_at(resumed->state(), saved.pending);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->progress_mark, 3);
    EXPECT_EQ(loaded->cash, kStartCash);

    straight->run_ticks(2 * kTicksPerDay);
    resumed->run_ticks(2 * kTicksPerDay);
    EXPECT_EQ(state_hash(resumed->state()), state_hash(straight->state()));
    EXPECT_TRUE(modern_money_ok(resumed->state()));
    EXPECT_TRUE(resumed->conservation_ok()) << resumed->conservation_report();
}

TEST(Establishments, DailyRetryOpensABuildingCompletedWithoutFunds) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, kStartCash - 1);
    int opened = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        opened += e.kind == EventKind::EstablishmentOpened;
    };
    const Place p = open(s, BuildingKind::Sawmill, owner);
    EXPECT_TRUE(s.modern.establishments.empty());
    s.world.clock.tick += kTicksPerDay;
    establishments_daily(s);
    EXPECT_TRUE(s.modern.establishments.empty()) << "still too poor";
    grant(s, owner, 5000);
    s.world.clock.tick += kTicksPerDay;
    establishments_daily(s);
    ASSERT_EQ(s.modern.establishments.size(), 1u);
    EXPECT_TRUE(establishment_at(s, p.id)->open());
    EXPECT_EQ(opened, 1);
    EXPECT_EQ(s.modern.people[owner].money, 5000 - kStartCash);
    s.world.clock.tick += kTicksPerDay;
    establishments_daily(s);
    EXPECT_EQ(s.modern.establishments.size(), 1u);
    EXPECT_EQ(opened, 1);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, DailyRetryNeverReopensAClosedEstablishment) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    Establishment* e = establishment_at(s, p.id);
    s.modern.people[owner].money += e->cash;
    e->cash = 0;
    e->closed_day = 0;
    s.world.clock.tick += kTicksPerDay;
    establishments_daily(s);
    ASSERT_EQ(s.modern.establishments.size(), 1u);
    EXPECT_FALSE(establishment_at(s, p.id)->open());
    EXPECT_EQ(s.modern.people[owner].money, 5000);
}

namespace {

void ground_for_sawmill(WorldState& s) {
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (s.world.at(p).terrain == Terrain::Forest) set_tile(s, p, Terrain::Grass, 0);
        }
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) {
            const Vec2i r{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (s.world.at(r).road == kNoRoad) continue;
            for (Vec2i n : {offset(r, 1, 0), offset(r, -1, 0), offset(r, 0, 1), offset(r, 0, -1)}) {
                if (!s.world.in_bounds(n) || s.world.at(n).terrain != Terrain::Grass || s.world.at(n).building != kNoBuilding ||
                    s.world.at(n).road != kNoRoad)
                    continue;
                for (Vec2i f : {offset(n, 2, 0), offset(n, -2, 0), offset(n, 0, 2), offset(n, 0, -2)}) {
                    if (!s.world.in_bounds(f) || s.world.at(f).terrain != Terrain::Grass || s.world.at(f).building != kNoBuilding ||
                        s.world.at(f).road != kNoRoad)
                        continue;
                    set_tile(s, f, Terrain::Forest, 50);
                    return;
                }
            }
        }
    FAIL() << "no road with open ground beside it";
}

Decision build_of(BuildingKind k) {
    Decision d;
    d.action = ActionType::Build;
    d.build_kind = k;
    return d;
}

}  // namespace

TEST(Establishments, WorldRefusesOpeningWithoutMoney) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 100);
    const auto v = validate(s, owner, build_of(BuildingKind::Sawmill));
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find(std::to_string(opening_bill(s, BuildingKind::Sawmill))), std::string::npos) << v.why;
}

TEST(Establishments, WorldRefusesSawmillWithoutForest) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (s.world.at(p).terrain == Terrain::Forest) set_tile(s, p, Terrain::Grass, 0);
        }
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    const auto v = validate(s, owner, build_of(BuildingKind::Sawmill));
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("no forest near a street"), std::string::npos) << v.why;
    EXPECT_FALSE(production_spot(s, BuildingKind::Sawmill, s.pop.pos[owner]).has_value());
}

TEST(Establishments, OneProjectPerOwner) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    ASSERT_TRUE(validate(s, owner, build_of(BuildingKind::Sawmill)).ok);
    const auto spot = free_spot_near(s, s.world.plaza(), 8);
    const BuildingId id = s.world.add_building(BuildingKind::Quarry, *spot, owner, 0);
    s.world.building(id)->complete = false;
    const auto v = validate(s, owner, build_of(BuildingKind::Sawmill));
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("already"), std::string::npos) << v.why;
}

TEST(Establishments, OpenEstablishmentCountsAsTheOwnersProject) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    open(s, BuildingKind::Quarry, owner);
    EXPECT_FALSE(modern_open_check(s, owner, BuildingKind::Sawmill).ok);
}

TEST(Establishments, ProductionSiteStartsBesideARoadOwnedByTheStarter) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    const Decision d = build_of(BuildingKind::Sawmill);
    const auto v = validate(s, owner, d);
    ASSERT_TRUE(v.ok) << v.why;
    const auto spot = production_spot(s, BuildingKind::Sawmill, s.pop.pos[owner]);
    ASSERT_TRUE(spot.has_value());
    begin_action(s, owner, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 200 && s.pop.action[owner].type == ActionType::Build; ++i) tick_actions(s, ready);
    const Building* site = nullptr;
    for (const auto& b : s.world.buildings())
        if (b.kind == BuildingKind::Sawmill && !b.complete) site = &b;
    ASSERT_NE(site, nullptr);
    EXPECT_EQ(site->pos, *spot);
    EXPECT_EQ(site->owner, owner);
    bool by_road = false;
    for (Vec2i n : {offset(*spot, 1, 0), offset(*spot, -1, 0), offset(*spot, 0, 1), offset(*spot, 0, -1)})
        by_road |= s.world.in_bounds(n) && s.world.at(n).road != kNoRoad;
    EXPECT_TRUE(by_road);
    EXPECT_EQ(s.modern.people[owner].money, 20000 - kStartCash);
    const Establishment* pending = establishment_at(s, site->id);
    ASSERT_NE(pending, nullptr);
    EXPECT_EQ(pending->cash, kStartCash);
    EXPECT_FALSE(pending->open());
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, ProductionOffRefusesOpening) {
    auto cfg = modern_config();
    cfg.modern.production = false;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    EXPECT_FALSE(modern_open_check(s, owner, BuildingKind::Sawmill).ok);
    EXPECT_FALSE(validate(s, owner, build_of(BuildingKind::Sawmill)).ok);
    ModernView v;
    modern_observe(s, owner, v);
    EXPECT_FALSE(v.can_open[0] || v.can_open[1] || v.can_open[2]);
}

TEST(Establishments, EstablishedVillageStillRefusesProductionKinds) {
    auto sim = make_sim(test::small_config(6, 5));
    auto& s = sim->state();
    const auto v = validate(s, 0, build_of(BuildingKind::Sawmill));
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("cannot build that"), std::string::npos) << v.why;
}

TEST(Establishments, PolicyOpensSawmillWhenWoodIsDear) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Ambition)] = 90;
    const auto sawmill_score = [&](int wood_price) {
        s.modern.market.material_price = {wood_price, s.cfg.modern.stone_price, s.cfg.modern.brick_price};
        const auto o = observe(s, owner, Trigger::Idle, {});
        float best = -1.0f;
        for (const auto& opt : instinct_options(o))
            if (opt.decision.action == ActionType::Build && opt.decision.build_kind == BuildingKind::Sawmill) best = std::max(best, opt.instinct);
        return best;
    };
    EXPECT_GT(sawmill_score(static_cast<int>(s.cfg.modern.wood_price * 1.4)), 0.5f);
    EXPECT_LT(sawmill_score(s.cfg.modern.wood_price), 0.0f);
}

namespace {

Building* start_site(WorldState& s, AgentId owner, BuildingKind kind) {
    const Decision d = build_of(kind);
    EXPECT_TRUE(validate(s, owner, d).ok) << validate(s, owner, d).why;
    begin_action(s, owner, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 200 && s.pop.action[owner].type == ActionType::Build; ++i) tick_actions(s, ready);
    for (auto& b : s.world.buildings())
        if (b.kind == kind && !b.complete && b.owner == owner) return &b;
    return nullptr;
}

void pass_days(WorldState& s, int days) {
    for (int i = 0; i < days; ++i) {
        s.world.clock.tick += kTicksPerDay;
        establishments_daily(s);
    }
}

}  // namespace

TEST(Establishments, SpacingIsCheckedAtTheSpotNotWhereTheStarterStands) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    const auto spot = production_spot(s, BuildingKind::Sawmill, s.pop.pos[owner]);
    ASSERT_TRUE(spot.has_value());
    std::optional<Vec2i> beside;
    for (int dy = -6; dy <= 6 && !beside; ++dy)
        for (int dx = -6; dx <= 6 && !beside; ++dx) {
            const Vec2i p = offset(*spot, dx, dy);
            if (chebyshev(p, *spot) >= 3 && chebyshev(p, s.pop.pos[owner]) > 3 && s.world.in_bounds(p) && s.world.at(p).terrain == Terrain::Grass &&
                s.world.at(p).building == kNoBuilding && s.world.at(p).road == kNoRoad)
                beside = p;
        }
    ASSERT_TRUE(beside.has_value());
    const BuildingId id = s.world.add_building(BuildingKind::Sawmill, *beside, kNoAgent, 0);
    s.world.building(id)->complete = false;
    const auto v = validate(s, owner, build_of(BuildingKind::Sawmill));
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("already being built"), std::string::npos) << v.why;
}

TEST(Establishments, OneSitePerKindWhenTwoAdultsDecideTogether) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId first = free_adult(s);
    const AgentId second = free_adult(s, first);
    ASSERT_NE(second, kNoAgent);
    grant(s, first, 20000);
    grant(s, second, 20000);
    const Decision d = build_of(BuildingKind::Sawmill);
    ASSERT_TRUE(validate(s, first, d).ok);
    ASSERT_TRUE(validate(s, second, d).ok);
    begin_action(s, first, d);
    begin_action(s, second, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 200 && (s.pop.action[first].type == ActionType::Build || s.pop.action[second].type == ActionType::Build); ++i)
        tick_actions(s, ready);
    int sites = 0;
    for (const auto& b : s.world.buildings()) sites += b.kind == BuildingKind::Sawmill && !b.complete;
    EXPECT_EQ(sites, 1);
    EXPECT_EQ(s.modern.people[first].money + s.modern.people[second].money, 40000 - kStartCash);
    const AgentId loser = s.modern.people[first].money == 20000 ? first : second;
    const auto v = validate(s, loser, d);
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("someone is already building a sawmill"), std::string::npos) << v.why;
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, PolicySkipsAKindBeingBuiltAndSharesTheRestWithRunningOnes) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId starter = free_adult(s);
    const AgentId watcher = free_adult(s, starter);
    grant(s, starter, 20000);
    grant(s, watcher, 20000);
    s.pop.personality[watcher].v[static_cast<std::size_t>(Trait::Ambition)] = 90;
    s.modern.market.material_price = {static_cast<int>(s.cfg.modern.wood_price * 1.4), s.cfg.modern.stone_price, s.cfg.modern.brick_price};
    const auto score = [&] {
        float best = -1.0f;
        for (const auto& opt : instinct_options(observe(s, watcher, Trigger::Idle, {})))
            if (opt.decision.action == ActionType::Build && opt.decision.build_kind == BuildingKind::Sawmill) best = std::max(best, opt.instinct);
        return best;
    };
    const float alone = score();
    ASSERT_GT(alone, 0.5f);
    const Place p = open(s, BuildingKind::Sawmill, starter);
    ASSERT_NE(establishment_at(s, p.id), nullptr);
    grant(s, starter, 20000);
    EXPECT_NEAR(score(), alone / 2.0f, 1e-4f);
    AgentId third = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && third == kNoAgent; ++a)
        if (a != starter && a != watcher && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.modern.people[a].job != Occupation::Shopkeeper) third = a;
    ASSERT_NE(third, kNoAgent);
    grant(s, third, 20000);
    ASSERT_NE(start_site(s, third, BuildingKind::Sawmill), nullptr);
    EXPECT_LT(score(), 0.0f);
}

TEST(Establishments, DepositMovesIntoEscrowAndBecomesTheTillWhenTheSiteIsFinished) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    Building* site = start_site(s, owner, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    const BuildingId id = site->id;
    EXPECT_EQ(s.modern.people[owner].money, 20000 - kStartCash);
    const Establishment* e = establishment_at(s, id);
    ASSERT_NE(e, nullptr);
    EXPECT_FALSE(e->open());
    EXPECT_EQ(e->cash, kStartCash);
    EXPECT_TRUE(modern_money_ok(s));
    finish_site(s, owner, *s.world.building(id), 0);
    e = establishment_at(s, id);
    EXPECT_TRUE(e->open());
    EXPECT_EQ(e->cash, kStartCash);
    EXPECT_EQ(s.modern.people[owner].money, 20000 - kStartCash);
    EXPECT_EQ(s.modern.establishments.size(), 1u);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, StalledSiteIsAbandonedAfterTwentyDaysAndTheDepositReturns) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    Building* site = start_site(s, owner, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    const BuildingId id = site->id;
    pass_days(s, kAbandonDays - 1);
    EXPECT_TRUE(establishment_at(s, id)->live());
    pass_days(s, 1);
    const Establishment* e = establishment_at(s, id);
    EXPECT_FALSE(e->live());
    EXPECT_EQ(e->cash, 0);
    EXPECT_EQ(s.modern.people[owner].money, 20000);
    EXPECT_EQ(s.world.building(id)->owner, kNoAgent);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, ProgressKeepsASiteFromBeingAbandoned) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    Building* site = start_site(s, owner, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    const BuildingId id = site->id;
    for (int round = 0; round < 3; ++round) {
        pass_days(s, kAbandonDays - 2);
        s.world.building(id)->delivered[idx(Resource::Wood)] = static_cast<std::uint16_t>(round + 1);
        pass_days(s, 1);
    }
    EXPECT_TRUE(establishment_at(s, id)->live());
}

TEST(Establishments, OwnerDyingMidBuildAbandonsTheSiteAndNeverOpensIt) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    AgentId owner = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].job != Occupation::Shopkeeper && s.pop.stage(a) >= LifeStage::Adult && s.pop.partner[a] != kNoAgent &&
            s.pop.alive[s.pop.partner[a]])
            owner = a;
    ASSERT_NE(owner, kNoAgent);
    const AgentId partner = s.pop.partner[owner];
    grant(s, owner, 20000);
    const std::int64_t partner_before = s.modern.people[partner].money;
    Building* site = start_site(s, owner, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    const BuildingId id = site->id;
    s.pop.alive[owner] = false;
    modern_on_death(s, owner);
    EXPECT_FALSE(establishment_at(s, id)->live());
    EXPECT_EQ(s.world.building(id)->owner, kNoAgent);
    EXPECT_EQ(s.modern.people[partner].money, partner_before + 20000);
    EXPECT_EQ(s.modern.people[owner].money, 0);
    finish_site(s, partner, *s.world.building(id), 0);
    EXPECT_EQ(s.modern.establishments.size(), 1u);
    EXPECT_FALSE(establishment_at(s, id)->open());
    pass_days(s, 2);
    EXPECT_FALSE(establishment_at(s, id)->open());
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, SpotSearchReusesTheTickCacheAndRebuildsOnTheNextTick) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const Vec2i from = s.pop.pos[free_adult(s)];
    const auto first = production_spot(s, BuildingKind::Sawmill, from);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(s.modern.spot_cache.filled[0]);
    auto& tiles = s.modern.spot_cache.tiles[0];
    ASSERT_GT(tiles.size(), 0u);
    const std::vector<Vec2i> kept = tiles;
    tiles = {*first};
    EXPECT_EQ(production_spot(s, BuildingKind::Sawmill, from), first);
    tiles.clear();
    EXPECT_FALSE(production_spot(s, BuildingKind::Sawmill, from).has_value());
    s.world.clock.tick += 1;
    EXPECT_EQ(production_spot(s, BuildingKind::Sawmill, from), first);
    EXPECT_EQ(s.modern.spot_cache.tiles[0], kept);
}

TEST(Establishments, SummaryReportsMaterialPricesLocalShareAndSurvivesASnapshot) {
    auto sim = make_sim(modern_config(5));
    auto& s = sim->state();
    stock_market(s);
    grant(s, shopkeeper(s), 10000);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, owner);
    clear_around(s, p.pos, kGatherReach + 2);
    for (int dx : {2, 3, 4}) set_tile(s, offset(p.pos, dx, 0), Terrain::Forest, 10);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Sawyer, p.id);
    production_shift(s, worker);
    const auto made = s.modern.material_flow.local[static_cast<std::size_t>(Material::Wood)];
    EXPECT_EQ(made, row_of(BuildingKind::Sawmill).recipe.out_n);

    sim->run_ticks(12 * kTicksPerDay);
    const auto mat = modern_json(sim->state())["materials"];
    EXPECT_GE(mat["price_window"]["samples"].get<int>(), 1);
    EXPECT_TRUE(mat["price_mean"]["wood"].is_number());
    EXPECT_EQ(mat["import_cost"]["wood"].get<int>(), material_import_cost(sim->state(), Material::Wood));
    EXPECT_GE(mat["establishments"]["opened"].get<int>(), 1);
    const double share = mat["local_share"]["wood"].get<double>();
    EXPECT_GT(share, 0.0);
    EXPECT_LE(share, 1.0);

    const auto path = test::temp_dir("materials-json-snap") / "s.snap";
    sim->save(path);
    auto resumed = make_sim(modern_config(99));
    resumed->load(path);
    EXPECT_EQ(modern_json(resumed->state())["materials"], mat);
}

TEST(Establishments, ViewerReadsBetweenStepsLeaveNoSpotCacheForTheStep) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    (void)sim->agent_detail(owner);
    ASSERT_TRUE(production_spot(s, BuildingKind::Sawmill, s.pop.pos[owner]).has_value());
    ASSERT_EQ(s.modern.spot_cache.tick, static_cast<std::int64_t>(s.now()));
    const Vec2i stale{-1, -1};
    s.modern.spot_cache.tiles[0].push_back(stale);
    sim->step();
    EXPECT_EQ(std::ranges::count(s.modern.spot_cache.tiles[0], stale), 0);
}

TEST(Establishments, ReadingAgentDetailsBetweenStepsKeepsTheRunIdentical) {
    auto build = [] {
        auto sim = make_sim(modern_config(3));
        auto& s = sim->state();
        ground_for_sawmill(s);
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) grant(s, a, 20000);
        return sim;
    };
    auto quiet = build();
    auto watched = build();
    ASSERT_EQ(state_hash(watched->state()), state_hash(quiet->state()));
    for (int t = 0; t < 2 * kTicksPerDay; ++t) {
        const auto& w = watched->state();
        for (AgentId a = 0; a < w.pop.size(); ++a)
            if (w.pop.alive[a]) (void)watched->agent_detail(a);
        watched->step();
        quiet->step();
    }
    EXPECT_EQ(state_hash(watched->state()), state_hash(quiet->state()));
}

TEST(Establishments, OpeningLeavesTheOwnerMoneyToLiveOn) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    const std::int64_t bill = opening_bill(s, BuildingKind::Sawmill);
    const std::int64_t living = living_reserve(s, owner);
    EXPECT_EQ(living, kLivingReserveMeals * std::int64_t{s.modern.districts[district_index(s, owner)].food_price});
    ASSERT_GT(living, 0);
    grant(s, owner, bill + living - 1);
    const auto refused = modern_open_check(s, owner, BuildingKind::Sawmill);
    EXPECT_FALSE(refused.ok);
    EXPECT_NE(refused.why.find("to live on"), std::string::npos) << refused.why;
    EXPECT_NE(refused.why.find(std::to_string(living)), std::string::npos) << refused.why;
    ModernView v;
    modern_observe(s, owner, v);
    EXPECT_FALSE(v.can_open[0]);
    grant(s, owner, bill + living);
    EXPECT_TRUE(modern_open_check(s, owner, BuildingKind::Sawmill).ok);
    ModernView after;
    modern_observe(s, owner, after);
    EXPECT_TRUE(after.can_open[0]);
}

TEST(Establishments, BrickworksNoLongerWaitsForABuildingThatUsesBrick) {
    ASSERT_TRUE(brick_has_a_use());
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    grant(s, owner, 1'000'000);
    const auto v = modern_open_check(s, owner, BuildingKind::Brickworks);
    EXPECT_FALSE(v.ok);
    EXPECT_EQ(v.why, "no clay ground near a street");
    ModernView view;
    modern_observe(s, owner, view);
    EXPECT_FALSE(view.can_open[2]);
}

TEST(Establishments, ASiteThatNeverOpenedClosesWithoutAClosedEvent) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    int closed = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        closed += e.kind == EventKind::EstablishmentClosed;
    };
    const AgentId stalled = free_adult(s);
    grant(s, stalled, 20000);
    Building* site = start_site(s, stalled, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    const BuildingId first = site->id;
    pass_days(s, kAbandonDays);
    ASSERT_FALSE(establishment_at(s, first)->live());
    EXPECT_EQ(closed, 0);
    EXPECT_TRUE(modern_money_ok(s));

    auto other = make_sim(modern_config());
    auto& o = other->state();
    ground_for_sawmill(o);
    o.on_event = [&](const SimEvent& e) { closed += e.kind == EventKind::EstablishmentClosed; };
    const AgentId dying = free_adult(o);
    grant(o, dying, 20000);
    site = start_site(o, dying, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    const BuildingId second = site->id;
    die(o, dying, Resource::Count, "test");
    ASSERT_FALSE(establishment_at(o, second)->live());
    EXPECT_EQ(closed, 0);
    EXPECT_TRUE(modern_money_ok(o));
}

namespace {

// A starter standing well away from every spot the sawmill could take, with an open tile two steps from them.
struct FarStart {
    AgentId owner = kNoAgent;
    Vec2i stand{}, near{};
};

FarStart far_start(WorldState& s) {
    FarStart f;
    std::optional<Vec2i> forest;
    for (int y = 0; y < s.world.height() && !forest; ++y)
        for (int x = 0; x < s.world.width() && !forest; ++x)
            if (s.world.at({static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)}).terrain == Terrain::Forest)
                forest = Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
    if (!forest) return f;
    auto open_ground = [&](Vec2i p) {
        return s.world.in_bounds(p) && s.world.at(p).terrain == Terrain::Grass && s.world.at(p).building == kNoBuilding && s.world.at(p).road == kNoRoad;
    };
    for (int dy = -24; dy <= 24 && f.owner == kNoAgent; ++dy)
        for (int dx = -24; dx <= 24 && f.owner == kNoAgent; ++dx) {
            const Vec2i p = offset(*forest, dx, dy);
            if (chebyshev(p, *forest) < 18 || !open_ground(p)) continue;
            for (Vec2i q : {offset(p, 2, 0), offset(p, -2, 0), offset(p, 0, 2), offset(p, 0, -2)})
                if (f.owner == kNoAgent && open_ground(q) && chebyshev(q, *forest) >= 16) {
                    f.stand = p;
                    f.near = q;
                    f.owner = free_adult(s);
                }
        }
    if (f.owner == kNoAgent) return f;
    grant(s, f.owner, 20000);
    s.pop.pos[f.owner] = f.stand;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    for (Resource r : {Resource::Wood, Resource::Stone}) {
        s.pop.inventory[f.owner][idx(r)] = 5;
        s.ledger.imported[idx(r)] += 5;
    }
    return f;
}

void run_build(WorldState& s, AgentId a, BuildingKind kind) {
    begin_action(s, a, build_of(kind));
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 200 && s.pop.action[a].type == ActionType::Build; ++i) tick_actions(s, ready);
}

}  // namespace

TEST(Establishments, AFarSiteGetsNoneOfTheStartersLoadOrWork) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const FarStart f = far_start(s);
    ASSERT_NE(f.owner, kNoAgent);
    const auto spot = production_spot(s, BuildingKind::Sawmill, f.stand);
    ASSERT_TRUE(spot.has_value());
    ASSERT_GT(chebyshev(*spot, f.stand), 1);
    ASSERT_TRUE(validate(s, f.owner, build_of(BuildingKind::Sawmill)).ok);
    run_build(s, f.owner, BuildingKind::Sawmill);
    const Building* own = nullptr;
    for (const auto& b : s.world.buildings())
        if (b.kind == BuildingKind::Sawmill && !b.complete && b.owner == f.owner) own = &b;
    ASSERT_NE(own, nullptr);
    EXPECT_EQ(own->pos, *spot);
    EXPECT_EQ(own->delivered[idx(Resource::Wood)], 0);
    EXPECT_EQ(own->delivered[idx(Resource::Stone)], 0);
    EXPECT_EQ(own->labour, 0);
    EXPECT_EQ(s.pop.inventory[f.owner][idx(Resource::Wood)], 5);
    EXPECT_EQ(s.pop.inventory[f.owner][idx(Resource::Stone)], 5);
    EXPECT_EQ(s.modern.people[f.owner].money, 20000 - kStartCash);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, AnOwnerlessSiteBesideTheStarterIsNeverFed) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const FarStart f = far_start(s);
    ASSERT_NE(f.owner, kNoAgent);
    const BuildingId orphan = s.world.add_building(BuildingKind::Sawmill, f.near, kNoAgent, 0);
    s.world.building(orphan)->complete = false;
    run_build(s, f.owner, BuildingKind::Sawmill);
    const Building* left = s.world.building(orphan);
    EXPECT_EQ(left->delivered[idx(Resource::Wood)], 0);
    EXPECT_EQ(left->delivered[idx(Resource::Stone)], 0);
    EXPECT_EQ(left->labour, 0);
    EXPECT_EQ(s.pop.inventory[f.owner][idx(Resource::Wood)], 5);
    EXPECT_EQ(s.pop.inventory[f.owner][idx(Resource::Stone)], 5);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, AStarterBesideTheSpotBuildsInWhatTheyCarry) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ground_for_sawmill(s);
    const AgentId owner = free_adult(s);
    grant(s, owner, 20000);
    const auto spot = production_spot(s, BuildingKind::Sawmill, s.pop.pos[owner]);
    ASSERT_TRUE(spot.has_value());
    std::optional<Vec2i> beside;
    for (Vec2i n : {offset(*spot, 1, 0), offset(*spot, -1, 0), offset(*spot, 0, 1), offset(*spot, 0, -1)})
        if (!beside && s.world.in_bounds(n) && s.world.at(n).road != kNoRoad) beside = n;
    ASSERT_TRUE(beside.has_value());
    s.pop.pos[owner] = *beside;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    const auto here = production_spot(s, BuildingKind::Sawmill, *beside);
    ASSERT_TRUE(here.has_value());
    ASSERT_LE(chebyshev(*here, *beside), 1);
    s.pop.inventory[owner][idx(Resource::Wood)] = 5;
    s.ledger.imported[idx(Resource::Wood)] += 5;
    const Building* site = start_site(s, owner, BuildingKind::Sawmill);
    ASSERT_NE(site, nullptr);
    EXPECT_EQ(site->pos, *here);
    EXPECT_EQ(site->delivered[idx(Resource::Wood)], 5);
    EXPECT_EQ(s.pop.inventory[owner][idx(Resource::Wood)], 0);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Establishments, BrickworksWithoutClayBuysNoWood) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    grant(s, shopkeeper(s), 20000);
    const AgentId owner = free_adult(s);
    grant(s, owner, 5000);
    const Place p = open(s, BuildingKind::Brickworks, owner);
    clear_around(s, p.pos, kClayReach + 2);
    const AgentId worker = hire(s, free_adult(s, owner), Occupation::Brickmaker, p.id);
    const int market_wood = market_stock(s, Material::Wood);
    const std::string outcome = production_shift(s, worker);
    EXPECT_NE(outcome.find("no clay within reach"), std::string::npos) << outcome;
    EXPECT_EQ(market_stock(s, Material::Wood), market_wood);
    EXPECT_EQ(s.world.building(p.id)->storage[idx(Resource::Wood)], 0);
    EXPECT_EQ(establishment_at(s, p.id)->day_costs, wage_for(s, worker, Occupation::Brickmaker));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Establishments, AnOwnerWhoMovesAwayClosesEverythingAndLeavesTheSiteUnfunded) {
    auto cfg = modern_config(42);
    cfg.modern.disease = false;
    cfg.life.days_per_year = 1.0f;
    cfg.modern.departure = 1.0f;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    stock_market(s);
    AgentId runner = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && runner == kNoAgent; ++a) {
        const AgentId p = s.pop.partner[a];
        if (s.pop.alive[a] && p != kNoAgent && s.pop.alive[p] && s.pop.age_years[a] >= 18.0f && s.pop.age_years[p] >= 18.0f &&
            s.modern.people[a].job != Occupation::Shopkeeper && s.modern.people[p].job != Occupation::Shopkeeper)
            runner = a;
    }
    ASSERT_NE(runner, kNoAgent);
    const AgentId starter = s.pop.partner[runner];
    grant(s, runner, 5000);
    const Place p = open(s, BuildingKind::Sawmill, runner);
    AgentId worker = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && worker == kNoAgent; ++a)
        if (a != runner && a != starter && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.pop.home[a] != s.pop.home[runner] &&
            s.modern.people[a].job != Occupation::Shopkeeper)
            worker = a;
    ASSERT_NE(worker, kNoAgent);
    hire(s, worker, Occupation::Sawyer, p.id);
    grant(s, starter, kStartCash);
    const auto spot = free_spot_near(s, s.world.plaza(), 10);
    const BuildingId site_id = s.world.add_building(BuildingKind::Quarry, *spot, starter, 0);
    s.world.building(site_id)->complete = false;
    begin_production_site(s, starter, site_id);
    for (AgentId x : {runner, starter}) {
        grant(s, x, 0);
        s.pop.needs[x].hunger = 90.0f;
    }
    std::vector<std::int64_t> money;
    for (const auto& c : s.modern.people) money.push_back(c.money);
    std::vector<std::string> notes;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        if (e.kind == EventKind::JobChanged && e.a == worker) notes.push_back(e.note);
    };
    const auto outflow = s.modern.ledger.outflow;
    modern_departures(s);
    ASSERT_NE(s.pop.left_at[runner], kNever);
    ASSERT_NE(s.pop.left_at[starter], kNever);
    std::int64_t carried = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.left_at[a] != kNever) carried += money[a];
    EXPECT_EQ(s.modern.ledger.outflow, outflow + carried + 2 * kStartCash);
    EXPECT_EQ(notes, std::vector<std::string>{"left: owner moved away"});
    EXPECT_FALSE(establishment_at(s, p.id)->live());
    EXPECT_FALSE(establishment_at(s, site_id)->live());
    EXPECT_TRUE(s.pop.alive[worker]);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::None);
    EXPECT_EQ(s.modern.people[worker].workplace, kNoBuilding);
    Building* site = s.world.building(site_id);
    EXPECT_EQ(site->owner, kNoAgent);
    const auto treasury = s.modern.town.treasury;
    EXPECT_EQ(supply_site(s, *site), 0);
    EXPECT_EQ(s.modern.town.treasury, treasury);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}
