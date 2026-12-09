#include <gtest/gtest.h>

#include <fstream>
#include <string>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "modern/economy.hpp"
#include "modern/establishments.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

EngineConfig modern_config(int population = 10, std::uint64_t seed = 42) {
    auto cfg = test::small_config(population, seed);
    cfg.world.scenario = "modern_village";
    return cfg;
}

std::unique_ptr<Simulation> make_sim(EngineConfig cfg) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

AgentId first_with(const WorldState& s, Occupation job) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.modern.people[a].job == job) return a;
    return kNoAgent;
}

Building& district_market(WorldState& s, std::size_t d) { return *s.world.building(s.modern.districts[d].market); }

void run_until_done(WorldState& s, AgentId a, ActionType t) {
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 120 && s.pop.action[a].type == t; ++i) tick_actions(s, ready);
}

// Two grown-ups who do not run a market, standing side by side and awake.
std::pair<AgentId, AgentId> two_neighbours(WorldState& s) {
    AgentId first = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult || s.modern.people[a].job == Occupation::Shopkeeper) continue;
        if (first == kNoAgent) { first = a; continue; }
        s.pop.pos[a] = s.pop.pos[first];
        s.pop.action[a] = ActionState{};
        s.pop.action[first] = ActionState{};
        return {first, a};
    }
    return {kNoAgent, kNoAgent};
}

Decision street(ActionType t, AgentId target, Resource r, int amount, int price) {
    Decision d;
    d.action = t;
    d.target = target;
    d.resource = r;
    d.amount = static_cast<std::uint16_t>(amount);
    d.offer_amount = static_cast<std::uint16_t>(price);
    return d;
}

std::string run_and_note(WorldState& s, AgentId a, const Decision& d) {
    std::string note;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == a && (e.kind == EventKind::ActionCompleted || e.kind == EventKind::ActionFailed)) note = e.note;
    };
    begin_action(s, a, d);
    run_until_done(s, a, d.action);
    s.on_event = nullptr;
    return note;
}

}  // namespace

TEST(Informal, AHungryNeighbourBuysFoodForMoneyAndNoTaxIsPaid) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const auto [seller, buyer] = two_neighbours(s);
    ASSERT_NE(buyer, kNoAgent);
    s.pop.inventory[seller] = Inventory{};
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    s.pop.inventory[buyer] = Inventory{};
    s.pop.needs[buyer].hunger = 90.0f;
    s.modern.people[buyer].money = 100;
    s.modern.people[seller].money = 0;
    market_of(s, buyer)->storage[idx(Resource::Food)] = 0;
    const std::int64_t treasury = s.modern.town.treasury, total = modern_money_total(s);
    const Decision d = street(ActionType::Sell, buyer, Resource::Food, 2, 20);
    ASSERT_TRUE(validate(s, seller, d).ok) << validate(s, seller, d).why;
    const std::string note = run_and_note(s, seller, d);
    EXPECT_EQ(s.pop.inventory[buyer][idx(Resource::Food)], 2) << note;
    EXPECT_EQ(s.pop.inventory[seller][idx(Resource::Food)], 4);
    EXPECT_EQ(s.modern.people[seller].money, 40);
    EXPECT_EQ(s.modern.people[buyer].money, 60);
    EXPECT_EQ(s.modern.town.treasury, treasury);
    EXPECT_EQ(s.modern.economy.informal.sales, 1u);
    EXPECT_EQ(s.modern.economy.informal.units[0], 2);
    EXPECT_EQ(s.modern.economy.informal.value[0], 40);
    EXPECT_EQ(modern_money_total(s), total);
    EXPECT_NE(note.find("on the street"), std::string::npos) << note;
}

TEST(Informal, NobodyBuysAboveWhatTheyAreWillingToPay) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const auto [seller, buyer] = two_neighbours(s);
    ASSERT_NE(buyer, kNoAgent);
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    s.pop.inventory[buyer] = Inventory{};
    s.pop.needs[buyer].hunger = 0.0f;
    s.modern.people[buyer].money = 1000;
    const std::int64_t seller_money = s.modern.people[seller].money;
    const std::string note = run_and_note(s, seller, street(ActionType::Sell, buyer, Resource::Food, 1, 100));
    EXPECT_NE(note.find("would not pay"), std::string::npos) << note;
    EXPECT_EQ(s.pop.inventory[buyer][idx(Resource::Food)], 0);
    EXPECT_EQ(s.modern.people[buyer].money, 1000);
    EXPECT_EQ(s.modern.people[seller].money, seller_money);
    EXPECT_EQ(s.modern.economy.informal.sales, 0u);
}

TEST(Informal, ASellerWontSellBelowTheirReservation) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const auto [buyer, seller] = two_neighbours(s);
    ASSERT_NE(seller, kNoAgent);
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    s.pop.needs[seller].hunger = 90.0f;
    s.pop.inventory[buyer] = Inventory{};
    s.modern.people[buyer].money = 1000;
    const std::string note = run_and_note(s, buyer, street(ActionType::Buy, seller, Resource::Food, 1, 1));
    EXPECT_NE(note.find("would not sell"), std::string::npos) << note;
    EXPECT_EQ(s.pop.inventory[seller][idx(Resource::Food)], 6);
    EXPECT_EQ(s.modern.people[buyer].money, 1000);
}

TEST(Informal, CannotSellToYourselfOrToSomeoneGone) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const auto [seller, buyer] = two_neighbours(s);
    ASSERT_NE(buyer, kNoAgent);
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    EXPECT_FALSE(validate(s, seller, street(ActionType::Sell, seller, Resource::Food, 1, 10)).ok);
    EXPECT_TRUE(validate(s, seller, street(ActionType::Sell, buyer, Resource::Food, 1, 10)).ok);
    s.pop.alive[buyer] = 0;
    EXPECT_FALSE(validate(s, seller, street(ActionType::Sell, buyer, Resource::Food, 1, 10)).ok);
}

TEST(Informal, AChildBuysWithTheFamilyMoneyNeverBelowZero) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    AgentId child = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.stage(a) == LifeStage::Child && s.pop.mother[a] != kNoAgent && s.pop.alive[s.pop.mother[a]]) child = a;
    ASSERT_NE(child, kNoAgent);
    const AgentId mother = s.pop.mother[child];
    AgentId seller = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && seller == kNoAgent; ++a)
        if (s.pop.alive[a] && a != child && a != mother && a != s.pop.father[child] && s.pop.stage(a) >= LifeStage::Adult) seller = a;
    ASSERT_NE(seller, kNoAgent);
    if (s.pop.father[child] != kNoAgent) s.modern.people[s.pop.father[child]].money = 0;
    s.pop.pos[seller] = s.pop.pos[child];
    s.pop.action[seller] = ActionState{};
    s.pop.action[child] = ActionState{};
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    s.pop.needs[seller].hunger = 0.0f;
    s.pop.inventory[child] = Inventory{};
    s.modern.people[child].money = 0;
    s.modern.people[mother].money = 30;
    EXPECT_FALSE(validate(s, child, street(ActionType::Buy, seller, Resource::Food, 2, 20)).ok);
    const Decision one = street(ActionType::Buy, seller, Resource::Food, 1, 20);
    ASSERT_TRUE(validate(s, child, one).ok) << validate(s, child, one).why;
    const std::string note = run_and_note(s, child, one);
    EXPECT_EQ(s.modern.people[mother].money, 10) << note;
    EXPECT_EQ(s.modern.people[child].money, 0);
    EXPECT_EQ(s.pop.inventory[child][idx(Resource::Food)], 1);
}

TEST(Informal, IllegalSaleCanBeFinedAndTheGoodsGoToTheMarket) {
    auto cfg = modern_config();
    cfg.modern.informal_legal = false;
    cfg.modern.informal_detection = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [seller, buyer] = two_neighbours(s);
    ASSERT_NE(buyer, kNoAgent);
    s.pop.inventory[seller] = Inventory{};
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    s.pop.inventory[buyer] = Inventory{};
    s.pop.needs[buyer].hunger = 90.0f;
    s.modern.people[buyer].money = 100;
    s.modern.people[seller].money = 1000;
    const int stock = market_of(s, buyer)->storage[idx(Resource::Food)];
    const int retail = district_of(s, buyer).food_price;
    const std::int64_t treasury = s.modern.town.treasury;
    const std::string note = run_and_note(s, seller, street(ActionType::Sell, buyer, Resource::Food, 2, 20));
    EXPECT_NE(note.find("fined for selling on the street"), std::string::npos) << note;
    EXPECT_EQ(market_of(s, buyer)->storage[idx(Resource::Food)], stock + 2);
    EXPECT_EQ(s.pop.inventory[seller][idx(Resource::Food)], 4);
    EXPECT_EQ(s.pop.inventory[buyer][idx(Resource::Food)], 0);
    const std::int64_t fine = 5LL * retail * 2;
    EXPECT_EQ(s.modern.people[seller].money, 1000 - fine);
    EXPECT_EQ(s.modern.people[buyer].money, 100);
    EXPECT_EQ(s.modern.town.treasury, treasury + fine);
    EXPECT_EQ(s.modern.economy.informal.fines, 1u);
}

TEST(Informal, TheUtilityPolicyOffersABuyFromANeighbourWhenTheShelfIsEmpty) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const auto [seller, buyer] = two_neighbours(s);
    ASSERT_NE(buyer, kNoAgent);
    s.pop.inventory[seller][idx(Resource::Food)] = 6;
    s.pop.inventory[buyer] = Inventory{};
    s.pop.needs[buyer].hunger = 85.0f;
    s.modern.people[buyer].money = 500;
    market_of(s, buyer)->storage[idx(Resource::Food)] = 0;
    const auto o = observe(s, buyer, Trigger::Idle, ObservationLimits{});
    bool offered = false;
    for (const Option& opt : instinct_options(o))
        offered |= opt.decision.action == ActionType::Buy && opt.decision.target == seller && opt.decision.resource == Resource::Food;
    EXPECT_TRUE(offered);
}

TEST(Prices, MarketRuleKeepsTodaysPriceAtTheUsualStock) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    prices_daily(s);
    EXPECT_EQ(s.modern.districts[0].food_price, 12);
    EXPECT_EQ(s.modern.districts[0].water_price, 3);
}

TEST(Prices, RestockPaysTheOutsideCostWhateverTheShelfPrice) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(shop, kNoAgent);
    district_market(s, 0).storage[idx(Resource::Food)] = 0;
    district_market(s, 0).storage[idx(Resource::Water)] = static_cast<std::uint16_t>(s.modern.districts[0].water_target);
    prices_daily(s);
    ASSERT_GE(s.modern.districts[0].food_price, 18);
    s.modern.people[shop].money = 100000;
    const std::int64_t imported_before = s.ledger.imported[idx(Resource::Food)];
    s.world.clock.tick = 9 * kTicksPerHour;
    s.pop.pos[shop] = s.world.building(s.modern.districts[0].market)->pos;
    Decision work;
    work.action = ActionType::Work;
    ASSERT_TRUE(validate(s, shop, work).ok) << validate(s, shop, work).why;
    std::string outcome;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == shop && e.kind == EventKind::ActionCompleted) outcome = e.note;
    };
    begin_action(s, shop, work);
    run_until_done(s, shop, ActionType::Work);
    const std::int64_t units = s.ledger.imported[idx(Resource::Food)] - imported_before;
    ASSERT_GT(units, 0);
    const std::string expected = std::format("for R${}", std::llround(static_cast<double>(units) * outside_cost(s, Resource::Food)));
    EXPECT_NE(outcome.find(expected), std::string::npos) << outcome;
}

TEST(Prices, AdministeredPriceHoldsBetweenReviewsAndFollowsLastPeriodCost) {
    auto cfg = modern_config();
    cfg.modern.price_rule = "administered";
    cfg.modern.plan_margin_pct = 10;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    auto& d = s.modern.economy.districts[0];
    d.period_cost_food = 700;
    d.period_units_food = 100;
    d.next_review_day = s.world.clock.day();
    prices_daily(s);
    EXPECT_EQ(s.modern.districts[0].food_price, 8);
    district_market(s, 0).storage[idx(Resource::Food)] = 0;
    prices_daily(s);
    EXPECT_EQ(s.modern.districts[0].food_price, 8);
}

TEST(Prices, AReviewWithNothingRestockedKeepsThePrice) {
    auto cfg = modern_config();
    cfg.modern.price_rule = "administered";
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    auto& d = s.modern.economy.districts[0];
    d.plan_food = 9;
    d.period_units_food = 0;
    d.next_review_day = s.world.clock.day();
    prices_daily(s);
    EXPECT_EQ(s.modern.districts[0].food_price, 9);
}

TEST(Prices, ADayEndingWithAnEmptyShelfIsAStockoutDay) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    district_market(s, 0).storage[idx(Resource::Food)] = 0;
    prices_daily(s);
    EXPECT_EQ(s.modern.economy.districts[0].stockout_days, 1u);
}

TEST(Prices, ARestockAfterAnEmptyShelfCountsTheShortfall) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(shop, kNoAgent);
    district_market(s, 0).storage[idx(Resource::Food)] = 0;
    district_market(s, 0).storage[idx(Resource::Water)] = static_cast<std::uint16_t>(s.modern.districts[0].water_target);
    s.modern.people[shop].money = 100000;
    s.world.clock.tick = 9 * kTicksPerHour;
    s.pop.pos[shop] = s.world.building(s.modern.districts[0].market)->pos;
    Decision work;
    work.action = ActionType::Work;
    begin_action(s, shop, work);
    run_until_done(s, shop, ActionType::Work);
    EXPECT_EQ(s.modern.economy.districts[0].short_units, static_cast<std::uint64_t>(s.modern.districts[0].food_target));
}

TEST(Economy, SnapshotRoundTripKeepsTheEconomy) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    auto& d = s.modern.economy.districts[0];
    d.plan_food = 17;
    d.period_cost_food = 1234;
    d.stockout_days = 5;
    const std::uint64_t h = modern_hash(s.modern);
    ModernSystem copy;
    modern_from_blob(modern_to_blob(s.modern), copy);
    ASSERT_EQ(copy.economy.districts.size(), s.modern.economy.districts.size());
    EXPECT_EQ(copy.economy.districts[0].plan_food, 17);
    EXPECT_EQ(copy.economy.districts[0].period_cost_food, 1234);
    EXPECT_EQ(copy.economy.districts[0].stockout_days, 5u);
    EXPECT_EQ(modern_hash(copy), h);
    d.plan_food = 18;
    EXPECT_NE(modern_hash(s.modern), h);
}

TEST(Productivity, MoreCumulativeOutputMeansMoreOutputPerShift) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    Productivity p;
    int last = 0;
    for (int i = 0; i < 1000; ++i) last = productive_output(s, p, 5);
    EXPECT_GE(last, 6);
    EXPECT_GT(p.level, 1.2f);
}

TEST(Productivity, FractionalGainsAccumulateInsteadOfRounding) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.modern.economy.frontier = 1.01f;
    Productivity p;
    p.level = 1.01f;
    int sum = 0;
    for (int i = 0; i < 100; ++i) sum += productive_output(s, p, 5);
    EXPECT_EQ(sum, 505);
}

TEST(Productivity, TheLevelNeverPassesTheFrontier) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    Productivity p;
    p.cumulative = 1e9;
    productive_output(s, p, 5);
    EXPECT_FLOAT_EQ(p.level, 1.5f);
}

namespace {

Establishment& open_quarry(WorldState& s, AgentId owner, Vec2i near) {
    const auto spot = free_spot_near(s, near, 12);
    const BuildingId id = s.world.add_building(BuildingKind::Quarry, *spot, owner, 0);
    Building* site = s.world.building(id);
    site->complete = false;
    finish_site(s, owner, *site, 0);
    return *establishment_at(s, id);
}

std::size_t index_of(const WorldState& s, const Establishment& e) { return static_cast<std::size_t>(&e - s.modern.establishments.data()); }

}  // namespace

TEST(Productivity, ASuccessfulInvestmentRaisesItSpendsCashAndLeavesTheTown) {
    auto cfg = modern_config();
    cfg.modern.invest_rate = 1.0f;
    cfg.modern.invest_success_max = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId owner = two_neighbours(s).first;
    ASSERT_NE(owner, kNoAgent);
    s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Openness)] = 100;
    s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Curiosity)] = 100;
    s.modern.people[owner].money = 100000;
    Establishment& e = open_quarry(s, owner, s.world.plaza());
    ASSERT_TRUE(e.open());
    s.modern.people[owner].money += e.cash - 30000;
    e.cash = 30000;
    const std::size_t i = index_of(s, e);
    const std::int64_t outflow = s.modern.ledger.outflow, total = modern_money_total(s);
    productivity_daily(s);
    ASSERT_GT(s.modern.economy.establishments.size(), i);
    EXPECT_NEAR(s.modern.economy.establishments[i].level, 1.05f, 1e-5f);
    const std::int64_t spent = 30000 - s.modern.establishments[i].cash;
    EXPECT_GT(spent, 0);
    EXPECT_EQ(s.modern.ledger.outflow - outflow, spent);
    EXPECT_EQ(s.modern.economy.invested, spent);
    EXPECT_EQ(s.modern.economy.investments_won, 1u);
    EXPECT_EQ(total - modern_money_total(s), spent);
}

TEST(Productivity, BestPracticeSpreadsToTheSameKind) {
    auto cfg = modern_config();
    cfg.modern.invest_rate = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [a, b] = two_neighbours(s);
    ASSERT_NE(b, kNoAgent);
    s.modern.people[a].money = s.modern.people[b].money = 100000;
    const std::size_t first = index_of(s, open_quarry(s, a, s.world.plaza()));
    const std::size_t second = index_of(s, open_quarry(s, b, s.world.plaza()));
    ASSERT_NE(first, second);
    s.modern.economy.establishments.resize(s.modern.establishments.size());
    s.modern.economy.establishments[first].level = 1.0f;
    s.modern.economy.establishments[second].level = 2.0f;
    productivity_daily(s);
    EXPECT_NEAR(s.modern.economy.establishments[first].level, 1.02f, 1e-5f);
    EXPECT_NEAR(s.modern.economy.establishments[second].level, 2.0f, 1e-5f);
}

TEST(Productivity, FarmHarvestGrowsWithTheDistrictsExperience) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId farmer = two_neighbours(s).first;
    ASSERT_NE(farmer, kNoAgent);
    auto& c = s.modern.people[farmer];
    c.job = Occupation::Farmer;
    s.pop.skills[farmer].gather[idx(Resource::Food)] = 0.2f;
    s.pop.inventory[farmer] = Inventory{};
    const Vec2i home = s.pop.home[farmer] != kNoBuilding ? s.world.building(s.pop.home[farmer])->pos : s.pop.pos[farmer];
    s.pop.pos[farmer] = home;
    for (int dy = -8; dy <= 8; ++dy)
        for (int dx = -8; dx <= 8; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(home.x + dx), static_cast<std::int16_t>(home.y + dy)};
            if (!s.world.in_bounds(p) || (dx == 0 && dy == 0)) continue;
            Tile& t = s.world.at(p);
            if (t.terrain == Terrain::Field || t.terrain == Terrain::Grass) {
                t.terrain = Terrain::Field;
                t.amount = 50;
            }
        }
    s.modern.economy.farms.resize(s.modern.districts.size());
    s.modern.economy.farms[district_index(s, farmer)].level = 1.5f;
    s.world.clock.tick = 9 * kTicksPerHour;
    Decision work;
    work.action = ActionType::Work;
    ASSERT_TRUE(validate(s, farmer, work).ok) << validate(s, farmer, work).why;
    begin_action(s, farmer, work);
    run_until_done(s, farmer, ActionType::Work);
    EXPECT_EQ(s.pop.inventory[farmer][idx(Resource::Food)], 9);
}

namespace {

AgentId make_mayor(WorldState& s, int agreeable, int conscientious, int empathy) {
    const AgentId mayor = two_neighbours(s).first;
    auto& p = s.pop.personality[mayor].v;
    p[static_cast<std::size_t>(Trait::Agreeableness)] = static_cast<std::uint8_t>(agreeable);
    p[static_cast<std::size_t>(Trait::Conscientiousness)] = static_cast<std::uint8_t>(conscientious);
    p[static_cast<std::size_t>(Trait::Empathy)] = static_cast<std::uint8_t>(empathy);
    s.modern.town.mayor = mayor;
    return mayor;
}

}  // namespace

TEST(Corruption, AnHonestMayorNeverDiverts) {
    auto cfg = modern_config();
    cfg.modern.graft_rate = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    make_mayor(s, 100, 100, 100);
    for (int d = 0; d < 200; ++d) {
        corruption_daily(s);
        s.world.clock.tick += kTicksPerDay;
    }
    EXPECT_EQ(s.modern.economy.graft_cases, 0u);
}

TEST(Corruption, DivertedMoneyLeavesTheTreasuryForTheMayorAndIsConserved) {
    auto cfg = modern_config();
    cfg.modern.graft_rate = 1.0f;
    cfg.modern.audit = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId mayor = make_mayor(s, 0, 0, 0);
    s.modern.people[mayor].money = 0;
    s.modern.town.treasury = 20000;
    const std::int64_t total = modern_money_total(s);
    corruption_daily(s);
    ASSERT_EQ(s.modern.economy.graft_cases, 1u);
    EXPECT_EQ(s.modern.town.treasury, 20000 - 200);
    EXPECT_EQ(s.modern.people[mayor].money, 200);
    EXPECT_EQ(s.modern.economy.diverted, 200);
    EXPECT_EQ(modern_money_total(s), total);
    ASSERT_EQ(s.modern.economy.grafts.size(), 1u);
    EXPECT_EQ(s.modern.economy.grafts[0].who, mayor);
}

TEST(Corruption, NeverTakesMoreThanThePoolHolds) {
    auto cfg = modern_config();
    cfg.modern.graft_rate = 1.0f;
    cfg.modern.audit = 0.0f;
    cfg.modern.graft_share = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId mayor = make_mayor(s, 0, 0, 0);
    s.modern.people[mayor].money = 0;
    s.modern.town.treasury = 5;
    corruption_daily(s);
    EXPECT_LE(s.modern.economy.diverted, 5);
    EXPECT_GE(s.modern.town.treasury, 0);
    EXPECT_EQ(s.modern.economy.diverted + s.modern.town.treasury, 5);
}

TEST(Corruption, AnAuditCatchesItReturnsTheMoneyAndRemovesTheMayor) {
    auto cfg = modern_config();
    cfg.modern.graft_rate = 1.0f;
    cfg.modern.audit = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId mayor = make_mayor(s, 0, 0, 0);
    s.modern.people[mayor].money = 0;
    s.modern.town.treasury = 20000;
    corruption_daily(s);
    ASSERT_EQ(s.modern.economy.grafts.size(), 1u);
    s.modern.people[mayor].money = 1000;
    s.modern.town.treasury -= 800;  // the mayor's 1000 = 200 diverted + 800 from the town, so money stays balanced
    const std::int64_t treasury = s.modern.town.treasury, total = modern_money_total(s);
    s.cfg.modern.audit = 1.0f;
    s.cfg.modern.graft_rate = 0.0f;
    std::string note;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == mayor && e.kind == EventKind::Election) note = e.note;
    };
    s.world.clock.tick += kTicksPerDay;
    corruption_daily(s);
    EXPECT_EQ(s.modern.town.mayor, kNoAgent);
    EXPECT_EQ(s.modern.town.treasury, treasury + 400);  // 200 recovered and a fine of 200
    EXPECT_EQ(s.modern.people[mayor].money, 600);
    EXPECT_EQ(s.modern.economy.recovered, 200);
    EXPECT_EQ(s.modern.economy.graft_detected, 1u);
    EXPECT_EQ(s.modern.economy.removals, 1u);
    EXPECT_TRUE(s.modern.economy.grafts.empty());
    EXPECT_EQ(modern_money_total(s), total);
    EXPECT_NE(note.find("removed from office for diverting R$200"), std::string::npos) << note;
    EXPECT_GE(s.modern.town.election_day, s.world.clock.day());
}

TEST(Corruption, WitnessesWhoKnowTrustTheCorruptLess) {
    auto cfg = modern_config();
    cfg.modern.graft_rate = 1.0f;
    cfg.modern.audit = 0.0f;
    cfg.modern.whistle = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId mayor = make_mayor(s, 0, 0, 0);
    s.modern.people[mayor].money = 0;
    s.modern.town.treasury = 20000;
    corruption_daily(s);
    ASSERT_EQ(s.modern.economy.grafts.size(), 1u);
    AgentId listener = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && listener == kNoAgent; ++a)
        if (s.pop.alive[a] && a != mayor) listener = a;
    s.social.interact(listener, mayor, Interaction{0.0f, 0.5f, 0.0f, false, false}, s.now());
    const float before = s.social.find(listener, mayor)->trust;
    corruption_conversation(s, mayor, listener);
    EXPECT_NEAR(s.social.find(listener, mayor)->trust, before - 0.2f, 1e-5f);
    EXPECT_EQ(s.modern.economy.grafts[0].known_by, 1);
}

TEST(Corruption, NoCorruptionWhereNobodyHoldsPublicMoney) {
    auto cfg = modern_config();
    cfg.modern.graft_rate = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    s.modern.town.mayor = kNoAgent;
    corruption_daily(s);
    EXPECT_EQ(s.modern.economy.graft_cases, 0u);
    auto old = test::small_config(10, 42);
    auto village = make_sim(old);
    corruption_daily(village->state());
    EXPECT_TRUE(village->state().modern.economy.grafts.empty());
    EXPECT_EQ(village->state().modern.economy.graft_cases, 0u);
}

TEST(Economy, SnapshotKeepsStreetSalesProductivityAndOpenCases) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    auto& eco = s.modern.economy;
    eco.informal.sales = 3;
    eco.informal.value[1] = 77;
    eco.farms.resize(1);
    eco.farms[0].level = 1.25f;
    eco.farms[0].cumulative = 321.0;
    eco.frontier = 1.7f;
    eco.investments_won = 2;
    Graft g;
    g.amount = 150;
    g.day = 3;
    g.who = 1;
    g.known_by = 2;
    eco.grafts.push_back(g);
    eco.diverted = 150;
    eco.never_found = 4;
    const std::uint64_t h = modern_hash(s.modern);
    ModernSystem copy;
    modern_from_blob(modern_to_blob(s.modern), copy);
    EXPECT_EQ(copy.economy.informal.sales, 3u);
    EXPECT_EQ(copy.economy.informal.value[1], 77);
    ASSERT_EQ(copy.economy.farms.size(), 1u);
    EXPECT_FLOAT_EQ(copy.economy.farms[0].level, 1.25f);
    EXPECT_DOUBLE_EQ(copy.economy.farms[0].cumulative, 321.0);
    EXPECT_FLOAT_EQ(copy.economy.frontier, 1.7f);
    EXPECT_EQ(copy.economy.investments_won, 2u);
    ASSERT_EQ(copy.economy.grafts.size(), 1u);
    EXPECT_EQ(copy.economy.grafts[0].amount, 150);
    EXPECT_EQ(copy.economy.grafts[0].known_by, 2);
    EXPECT_EQ(copy.economy.never_found, 4u);
    EXPECT_EQ(modern_hash(copy), h);
    eco.grafts[0].known_by = 3;
    EXPECT_NE(modern_hash(s.modern), h);
}

TEST(Economy, AVersion19SnapshotStillLoadsButOlderOnesDoNot) {
    auto sim = make_sim(modern_config());
    const auto path = test::temp_dir("v19") / "society.snap";
    save_snapshot(sim->state(), path);
    auto stamp = [&](std::uint32_t version) {
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(8);
        f.write(reinterpret_cast<const char*>(&version), sizeof(version));
    };
    stamp(19);
    auto other = make_sim(modern_config());
    EXPECT_NO_THROW(load_snapshot(other->state(), path));
    EXPECT_EQ(state_hash(other->state()), state_hash(sim->state()));
    stamp(18);
    EXPECT_THROW(load_snapshot(other->state(), path), std::runtime_error);
    stamp(kSnapshotVersion + 1);
    EXPECT_THROW(load_snapshot(other->state(), path), std::runtime_error);
}

TEST(Economy, EachDayOfTheTownIsRecordedWithTheMacroSample) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    ASSERT_EQ(s.modern.economy.days.size(), s.modern.macro.size());
    s.modern.economy.informal.sales = 7;
    s.modern.economy.diverted = 33;
    sim->run_ticks(kTicksPerDay + 1);
    ASSERT_EQ(s.modern.economy.days.size(), 2u);
    ASSERT_EQ(s.modern.economy.days.size(), s.modern.macro.size());
    const EconomyDay& d = s.modern.economy.days.back();
    EXPECT_EQ(d.day, s.modern.macro.back().day);
    EXPECT_GE(d.informal_sales, 7u);
    EXPECT_EQ(d.diverted, s.modern.economy.diverted);
    EXPECT_GT(d.farm_mean, 0.0f);
}

TEST(Prices, AdministeredPriceAtZeroMarginNeverBelowUnitCost) {
    auto cfg = modern_config();
    cfg.modern.price_rule = "administered";
    cfg.modern.plan_margin_pct = 0;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    auto& d = s.modern.economy.districts[0];
    d.period_cost_food = 288;
    d.period_units_food = 40;
    d.next_review_day = s.world.clock.day();
    prices_daily(s);
    EXPECT_GE(static_cast<std::int64_t>(s.modern.districts[0].food_price) * 40, 288);
    EXPECT_EQ(s.modern.districts[0].food_price, 8);
}

TEST(Productivity, YearlyRatesFollowTheCalendar) {
    auto cfg = modern_config();
    cfg.modern.invest_rate = 0.0f;
    cfg.life.days_per_year = 365.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [a, b] = two_neighbours(s);
    ASSERT_NE(b, kNoAgent);
    s.modern.people[a].money = s.modern.people[b].money = 100000;
    const std::size_t first = index_of(s, open_quarry(s, a, s.world.plaza()));
    const std::size_t second = index_of(s, open_quarry(s, b, s.world.plaza()));
    s.modern.economy.establishments.resize(s.modern.establishments.size());
    s.modern.economy.establishments[first].level = 1.0f;
    s.modern.economy.establishments[second].level = 2.0f;
    productivity_daily(s);
    EXPECT_NEAR(s.modern.economy.establishments[first].level, 1.0f + 0.02f / 365.0f, 1e-5f);
}

TEST(Informal, AMarketThatClosesOrOpensIsSeenOnTheNextTick) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const auto [a, b] = two_neighbours(s);
    ASSERT_NE(b, kNoAgent);
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(keeper, kNoAgent);
    district_market(s, district_index(s, b)).storage[idx(Resource::Food)] = 50;
    s.pop.pos[b] = district_market(s, district_index(s, b)).pos;
    const int open_ask = informal_ask(s, a, b, Resource::Food);
    s.modern.people[keeper].job = Occupation::None;
    ++s.world.clock.tick;
    const int closed_ask = informal_ask(s, a, b, Resource::Food);
    EXPECT_GT(closed_ask, open_ask);
    s.modern.people[keeper].job = Occupation::Shopkeeper;
    ++s.world.clock.tick;
    EXPECT_EQ(informal_ask(s, a, b, Resource::Food), open_ask);
}
