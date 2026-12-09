#include <gtest/gtest.h>

#include <algorithm>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/demography.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

std::unique_ptr<Simulation> make_village(float partner_arrival = 0.0f) {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    cfg.life.days_per_year = 1.0f;
    cfg.modern.partner_arrival = partner_arrival;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

AgentId first_adult(const WorldState& s) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult) return a;
    return kNoAgent;
}

void own_every_device(WorldState& s, AgentId a) {
    for (std::size_t i = 0; i < kItemCount; ++i) s.modern.people[a].devices |= device_bit(static_cast<Item>(i));
}

bool offers(const AgentObservation& o, ActionType t) {
    const auto allowed = affordances(o);
    return std::ranges::find(allowed, t) != allowed.end();
}

}  // namespace

TEST(VillageReality, FullPocketsDoNotOfferBuyingFoodOrWater) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId a = first_adult(s);
    ASSERT_NE(a, kNoAgent);
    own_every_device(s, a);
    s.modern.people[a].money = 10'000;
    auto& inv = s.pop.inventory[a];
    inv.fill(0);
    ASSERT_TRUE(offers(observe(s, a, Trigger::Idle, ObservationLimits{}), ActionType::Buy));

    inv[idx(Resource::Stone)] = kCarryCap;
    EXPECT_FALSE(offers(observe(s, a, Trigger::Idle, ObservationLimits{}), ActionType::Buy));
}

TEST(VillageReality, FoodBoughtFitsInWhatIsLeftOfThePockets) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId a = first_adult(s);
    own_every_device(s, a);
    s.modern.people[a].money = 10'000;
    s.pop.needs[a].hunger = 90.0f;
    auto& inv = s.pop.inventory[a];
    inv.fill(0);
    inv[idx(Resource::Stone)] = kCarryCap - 2;
    const auto o = observe(s, a, Trigger::Idle, ObservationLimits{});
    std::vector<Option> opts;
    modern_options(o, ActionType::Buy, opts);
    bool food = false;
    for (const auto& op : opts)
        if (op.decision.resource == Resource::Food) {
            food = true;
            EXPECT_LE(op.decision.amount, 2);
        }
    EXPECT_TRUE(food);
}

TEST(VillageReality, ABabyAtHomeDrinksFromTheTapWhenNobodyCarriesWater) {
    auto sim = make_village();
    auto& s = sim->state();
    AgentId mother = kNoAgent, father = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult) {
            if (mother == kNoAgent) mother = a;
            else if (father == kNoAgent) father = a;
        }
    ASSERT_NE(father, kNoAgent);
    const AgentId baby = give_birth(s, mother, father);
    const BuildingId home = s.pop.home[baby];
    ASSERT_NE(home, kNoBuilding);
    Building* h = s.world.building(home);
    h->storage[idx(Resource::Water)] = 0;
    for (AgentId p : {mother, father}) {
        s.pop.inventory[p][idx(Resource::Water)] = 0;
        s.pop.pos[p] = h->pos;
    }
    s.pop.needs[baby].thirst = 90.0f;
    tick_births_and_care(s);
    EXPECT_LT(s.pop.needs[baby].thirst, 90.0f);
}

namespace {

AgentId make_single(WorldState& s) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult && s.pop.home[a] != kNoBuilding) {
            if (AgentId p = s.pop.partner[a]; p != kNoAgent) s.pop.partner[p] = kNoAgent;
            s.pop.partner[a] = kNoAgent;
            s.pop.age_years[a] = 27.0f;
            return a;
        }
    return kNoAgent;
}

}  // namespace

TEST(VillageReality, ASingleAdultBringsAPartnerFromOutsideToTheirHome) {
    auto sim = make_village(1.0f);
    auto& s = sim->state();
    const AgentId local = make_single(s);
    ASSERT_NE(local, kNoAgent);
    const auto before = static_cast<AgentId>(s.pop.size());
    modern_arrivals(s);
    ASSERT_GT(s.pop.size(), before);
    const AgentId partner = s.pop.partner[local];
    ASSERT_GE(partner, before);
    EXPECT_EQ(s.pop.partner[partner], local);
    EXPECT_TRUE(s.pop.alive[partner]);
    EXPECT_NE(s.pop.sex[partner], s.pop.sex[local]);
    EXPECT_EQ(s.pop.home[partner], s.pop.home[local]);
    EXPECT_GE(s.pop.age_years[partner], 18.0f);
    EXPECT_EQ(s.modern.people.size(), s.pop.size());
    EXPECT_GT(s.modern.people[partner].money, 0);
}

TEST(VillageReality, MoneyANewcomerBringsCountsAsInflow) {
    auto sim = make_village(1.0f);
    auto& s = sim->state();
    ASSERT_NE(make_single(s), kNoAgent);
    ASSERT_TRUE(modern_money_ok(s));
    const auto inflow = s.modern.ledger.inflow;
    modern_arrivals(s);
    EXPECT_GT(s.modern.ledger.inflow, inflow);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(VillageReality, NobodyComesFromOutsideWhenArrivalsAreOff) {
    auto sim = make_village(0.0f);
    auto& s = sim->state();
    ASSERT_NE(make_single(s), kNoAgent);
    const auto before = static_cast<AgentId>(s.pop.size());
    modern_arrivals(s);
    EXPECT_EQ(s.pop.size(), before);
}

TEST(VillageReality, NobodyComesToAHouseWithNoRoomLeft) {
    auto sim = make_village(1.0f);
    auto& s = sim->state();
    const AgentId local = make_single(s);
    ASSERT_NE(local, kNoAgent);
    const BuildingId home = s.pop.home[local];
    for (AgentId a = 0; a < s.pop.size() && residents(s, home) < home_capacity(s, home); ++a)
        if (s.pop.alive[a] && s.pop.home[a] != home) s.pop.home[a] = home;
    ASSERT_EQ(residents(s, home), home_capacity(s, home));
    const auto before = static_cast<AgentId>(s.pop.size());
    modern_arrivals(s);
    EXPECT_EQ(s.pop.partner[local], kNoAgent);
    for (AgentId a = before; a < s.pop.size(); ++a) EXPECT_NE(s.pop.home[a], s.pop.home[local]);
}

TEST(VillageReality, ChildrenAndCouplesDoNotBringAnyone) {
    auto sim = make_village(1.0f);
    auto& s = sim->state();
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.stage(a) == LifeStage::Adult && s.pop.partner[a] == kNoAgent) s.pop.age_years[a] = 60.0f;
    const auto before = static_cast<AgentId>(s.pop.size());
    modern_arrivals(s);
    EXPECT_EQ(s.pop.size(), before);
}

TEST(VillageReality, AVillageWithArrivalsRunsAndKeepsItsBooks) {
    auto sim = make_village(0.5f);
    sim->run_ticks(15ull * kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_EQ(s.modern.people.size(), s.pop.size());
}

namespace {

std::pair<AgentId, AgentId> two_single_adults_of_one_sex(WorldState& s) {
    AgentId first = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) != LifeStage::Adult) continue;
        if (first == kNoAgent) { first = a; continue; }
        if (close_family(s.pop, first, a)) continue;
        for (AgentId x : {first, a}) {
            if (AgentId p = s.pop.partner[x]; p != kNoAgent) s.pop.partner[p] = kNoAgent;
            s.pop.partner[x] = kNoAgent;
        }
        s.pop.sex[a] = s.pop.sex[first];
        return {first, a};
    }
    return {kNoAgent, kNoAgent};
}

void fall_for_each_other(WorldState& s, AgentId a, AgentId b) {
    for (int i = 0; i < 10; ++i) {
        s.social.interact(a, b, Interaction{1.0f, 1.0f, 1.0f, true, false}, 0);
        s.social.interact(b, a, Interaction{1.0f, 1.0f, 1.0f, true, false}, 0);
    }
}

}  // namespace

TEST(VillageReality, TwoPeopleOfOneSexPairOnlyIfBothAreAttractedToTheirOwnSex) {
    auto sim = make_village();
    auto& s = sim->state();
    const auto [a, b] = two_single_adults_of_one_sex(s);
    ASSERT_NE(b, kNoAgent);
    fall_for_each_other(s, a, b);
    s.pop.attraction[a] = s.pop.attraction[b] = Attraction::Opposite;
    EXPECT_FALSE(pair_allowed(s, a, b));
    s.pop.attraction[a] = Attraction::Same;
    EXPECT_FALSE(pair_allowed(s, a, b));
    s.pop.attraction[b] = Attraction::Both;
    EXPECT_TRUE(pair_allowed(s, a, b));
}

TEST(VillageReality, AttractionIsDrawnNearTheSharesBraziliansReport) {
    int same = 0, both = 0;
    constexpr int n = 100'000;
    for (AgentId a = 0; a < n; ++a) {
        const Attraction x = drawn_attraction(7, a);
        same += x == Attraction::Same;
        both += x == Attraction::Both;
    }
    EXPECT_NEAR(same / static_cast<double>(n), 0.0124, 0.002);
    EXPECT_NEAR(both / static_cast<double>(n), 0.0072, 0.002);
}

TEST(VillageReality, SomeoneAttractedToTheirOwnSexBringsAPartnerOfTheirOwnSex) {
    auto sim = make_village(1.0f);
    auto& s = sim->state();
    const AgentId local = make_single(s);
    ASSERT_NE(local, kNoAgent);
    s.pop.attraction[local] = Attraction::Same;
    modern_arrivals(s);
    const AgentId partner = s.pop.partner[local];
    ASSERT_NE(partner, kNoAgent);
    EXPECT_EQ(s.pop.sex[partner], s.pop.sex[local]);
    EXPECT_TRUE(attracted(s.pop, partner, local));
}

TEST(VillageReality, SnapshotKeepsWhomEachPersonIsAttractedTo) {
    auto sim = make_village();
    auto& s = sim->state();
    s.pop.attraction[1] = Attraction::Same;
    const auto before = state_hash(s);
    const auto path = test::temp_dir("attraction") / "s.snap";
    sim->save(path);
    auto other = make_village();
    other->load(path);
    EXPECT_EQ(other->state().pop.attraction[1], Attraction::Same);
    EXPECT_EQ(state_hash(other->state()), before);
    s.pop.attraction[1] = Attraction::Both;
    EXPECT_NE(state_hash(s), before);
}

TEST(VillageReality, TheShopStocksForThePeopleLivingThereToday) {
    auto sim = make_village(1.0f);
    auto& s = sim->state();
    const int before = s.modern.districts[0].food_target;
    ASSERT_NE(make_single(s), kNoAgent);
    while (s.pop.size() <= 10) modern_arrivals(s);
    s.world.clock.tick += kTicksPerDay;
    modern_daily(s);
    EXPECT_GT(s.modern.districts[0].food_target, before);
    EXPECT_GT(s.modern.districts[0].water_target, 0);
}

namespace {

std::unique_ptr<Simulation> make_village_with_infant_deaths(float rate) {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.life.days_per_year = 1.0f;
    cfg.modern.disease_arrival = 0.0f;
    cfg.modern.disease_household = 0.0f;
    cfg.modern.infant_death = rate;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

AgentId newborn(WorldState& s) {
    AgentId mother = kNoAgent, father = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult) {
            if (mother == kNoAgent) mother = a;
            else if (father == kNoAgent) father = a;
        }
    return give_birth(s, mother, father);
}

}  // namespace

TEST(VillageReality, ABabyCanDieOfIllnessInItsFirstYearButNobodyOlder) {
    auto sim = make_village_with_infant_deaths(1.0f);
    auto& s = sim->state();
    const AgentId baby = newborn(s);
    const auto alive_before = std::count(s.pop.alive.begin(), s.pop.alive.end(), 1);
    s.world.clock.tick += kTicksPerDay;
    modern_daily(s);
    EXPECT_FALSE(s.pop.alive[baby]);
    EXPECT_EQ(std::count(s.pop.alive.begin(), s.pop.alive.end(), 1), alive_before - 1);
    EXPECT_EQ(s.modern.counters.illness_deaths, 1u);
}

TEST(VillageReality, AChildPastItsFirstYearIsOutOfThatRisk) {
    auto sim = make_village_with_infant_deaths(1.0f);
    auto& s = sim->state();
    const AgentId baby = newborn(s);
    s.world.clock.tick += 2 * kTicksPerDay;
    modern_daily(s);
    EXPECT_TRUE(s.pop.alive[baby]);
}

TEST(VillageReality, NoBabyDiesInItsFirstYearWhenTheRateIsZero) {
    auto sim = make_village_with_infant_deaths(0.0f);
    auto& s = sim->state();
    const AgentId baby = newborn(s);
    modern_daily(s);
    EXPECT_TRUE(s.pop.alive[baby]);
}

namespace {

std::unique_ptr<Simulation> make_village_with_departures(float rate) {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    cfg.life.days_per_year = 1.0f;
    cfg.modern.departure = rate;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

// Hands the money to the town, so the village's books still balance.
void set_money(WorldState& s, AgentId a, std::int64_t to) {
    s.modern.town.treasury += s.modern.people[a].money - to;
    s.modern.people[a].money = to;
}

struct BrokeFamily {
    AgentId mother = kNoAgent, father = kNoAgent, baby = kNoAgent;
};

BrokeFamily a_broke_hungry_family(WorldState& s) {
    BrokeFamily f;
    for (AgentId a = 0; a < s.pop.size() && f.mother == kNoAgent; ++a) {
        const AgentId p = s.pop.partner[a];
        if (s.pop.alive[a] && s.pop.sex[a] == Sex::Female && p != kNoAgent && s.pop.age_years[a] >= 18.0f && s.pop.age_years[p] >= 18.0f) {
            f.mother = a;
            f.father = p;
        }
    }
    if (f.mother == kNoAgent) return f;
    f.baby = give_birth(s, f.mother, f.father);
    for (AgentId x : {f.mother, f.father}) {
        set_money(s, x, 0);
        s.pop.needs[x].hunger = 90.0f;
    }
    return f;
}

}  // namespace

TEST(VillageReality, AHungryCoupleWithNoMoneyForFoodMovesAwayWithTheirChild) {
    auto sim = make_village_with_departures(1.0f);
    auto& s = sim->state();
    const BrokeFamily f = a_broke_hungry_family(s);
    ASSERT_NE(f.baby, kNoAgent);
    const auto deaths = s.counters.deaths;
    modern_departures(s);
    for (AgentId x : {f.mother, f.father, f.baby}) {
        EXPECT_FALSE(s.pop.alive[x]);
        EXPECT_EQ(s.pop.left_at[x], s.now());
    }
    EXPECT_EQ(s.pop.partner[f.mother], f.father);
    EXPECT_EQ(s.counters.deaths, deaths);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(VillageReality, MoneyThatMovesAwayCountsAsOutflow) {
    auto sim = make_village_with_departures(1.0f);
    auto& s = sim->state();
    const BrokeFamily f = a_broke_hungry_family(s);
    ASSERT_NE(f.mother, kNoAgent);
    set_money(s, f.mother, 1);
    ASSERT_GT(s.modern.districts[district_index(s, f.mother)].food_price, 1);
    std::vector<std::int64_t> money;
    for (const auto& c : s.modern.people) money.push_back(c.money);
    const auto outflow = s.modern.ledger.outflow;
    modern_departures(s);
    std::int64_t carried = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.left_at[a] != kNever) {
            carried += money[a];
            EXPECT_EQ(s.modern.people[a].money, 0);
        }
    EXPECT_GE(carried, 1);
    EXPECT_EQ(s.modern.ledger.outflow, outflow + carried);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(VillageReality, AHouseholdThatCanStillBuyFoodStays) {
    auto sim = make_village_with_departures(1.0f);
    auto& s = sim->state();
    const BrokeFamily f = a_broke_hungry_family(s);
    ASSERT_NE(f.mother, kNoAgent);
    set_money(s, f.father, s.modern.districts[district_index(s, f.father)].food_price);
    modern_departures(s);
    EXPECT_TRUE(s.pop.alive[f.mother]);
    EXPECT_EQ(s.pop.left_at[f.mother], kNever);
}

TEST(VillageReality, NobodyMovesAwayWhenDeparturesAreOff) {
    auto sim = make_village_with_departures(0.0f);
    auto& s = sim->state();
    const BrokeFamily f = a_broke_hungry_family(s);
    ASSERT_NE(f.mother, kNoAgent);
    modern_departures(s);
    EXPECT_TRUE(s.pop.alive[f.mother]);
}

TEST(VillageReality, AVillageWithDeparturesRunsAndKeepsItsBooks) {
    auto sim = make_village_with_departures(1.0f);
    sim->run_ticks(15ull * kTicksPerDay);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(VillageReality, SomeoneWhoMovedAwayShowsAsLeftNotDead) {
    auto sim = make_village_with_departures(1.0f);
    auto& s = sim->state();
    const BrokeFamily f = a_broke_hungry_family(s);
    ASSERT_NE(f.mother, kNoAgent);
    modern_departures(s);
    const auto d = sim->agent_detail(f.mother);
    EXPECT_FALSE(d.alive);
    EXPECT_TRUE(d.left);
    const auto path = test::temp_dir("departure") / "s.snap";
    sim->save(path);
    auto other = make_village_with_departures(1.0f);
    other->load(path);
    EXPECT_EQ(other->state().pop.left_at[f.mother], s.pop.left_at[f.mother]);
    EXPECT_EQ(state_hash(other->state()), state_hash(s));
}

namespace {

std::pair<AgentId, AgentId> a_couple_at_home(WorldState& s) {
    AgentId w = kNoAgent, m = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) != LifeStage::Adult || s.pop.home[a] == kNoBuilding) continue;
        if (s.pop.sex[a] == Sex::Female && w == kNoAgent) w = a;
        else if (s.pop.sex[a] == Sex::Male && m == kNoAgent) m = a;
    }
    if (w == kNoAgent || m == kNoAgent) return {kNoAgent, kNoAgent};
    for (AgentId x : {w, m})
        if (AgentId old = s.pop.partner[x]; old != kNoAgent) s.pop.partner[old] = kNoAgent;
    s.pop.partner[w] = m;
    s.pop.partner[m] = w;
    s.pop.age_years[w] = 25.0f;
    s.pop.pregnant_since[w] = kNever;
    s.pop.home[m] = s.pop.home[w];
    return {w, m};
}

}  // namespace

TEST(VillageReality, ACoupleStopsHavingChildrenOnceTheyHaveTheChildrenTheyWanted) {
    auto sim = make_village();
    auto& s = sim->state();
    const auto [w, m] = a_couple_at_home(s);
    ASSERT_NE(w, kNoAgent);
    s.cfg.life.household_cap = 50;
    const int want = wanted_children(s.cfg.simulation.seed, w);
    int born = 0;
    for (AgentId k = 0; k < s.pop.size(); ++k) born += s.pop.mother[k] == w;
    while (born < want) {
        EXPECT_NE(conception_gate(s, w), ConceptionGate::EnoughChildren);
        give_birth(s, w, m);
        ++born;
    }
    EXPECT_EQ(conception_gate(s, w), ConceptionGate::EnoughChildren);
}

TEST(VillageReality, WantedChildrenAverageWhatBrazilianWomenNameAsIdeal) {
    int sum = 0, two = 0;
    constexpr int n = 20000;
    for (AgentId a = 0; a < n; ++a) {
        const int k = wanted_children(42, a);
        ASSERT_GE(k, 0);
        ASSERT_LE(k, 4);
        sum += k;
        two += k == 2;
    }
    EXPECT_NEAR(static_cast<double>(sum) / n, 2.1, 0.05);
    EXPECT_GT(two, n / 2);
}

TEST(VillageReality, TheEstablishedVillageHasNoLimitOnWantedChildren) {
    auto cfg = test::small_config(10, 42);
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    Simulation sim(std::move(cfg), std::move(o));
    sim.initialize();
    auto& s = sim.state();
    ASSERT_FALSE(s.modern.active());
    const auto [w, m] = a_couple_at_home(s);
    ASSERT_NE(w, kNoAgent);
    for (int i = 0; i < 5; ++i) give_birth(s, w, m);
    EXPECT_NE(conception_gate(s, w), ConceptionGate::EnoughChildren);
}
