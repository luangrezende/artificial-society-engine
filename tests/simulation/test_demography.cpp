#include <algorithm>
#include <iostream>

#include <gtest/gtest.h>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/demography.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

constexpr AgentId kWoman = 0;  // the founding population alternates female, male
constexpr AgentId kMan = 1;

class DemographyTest : public ::testing::Test {
protected:
    void SetUp() override { make(test::small_config(4)); }

    void make(EngineConfig cfg) {
        SimulationOptions o;
        o.write_log = false;
        o.autosave = false;
        sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
        sim->initialize();
        s = &sim->state();
        for (AgentId a = 0; a < s->pop.size(); ++a) {
            s->pop.pos[a] = s->world.plaza();
            s->pop.age_years[a] = 30.0f;
            s->pop.action[a] = ActionState{};
        }
        s->grid.rebuild(s->pop.pos, s->pop.alive);
    }

    void befriend(AgentId a, AgentId b) {
        for (int i = 0; i < 3; ++i) {
            s->social.interact(a, b, Interaction{0.3f, 0.2f, 0.2f, true, false}, s->now());
            s->social.interact(b, a, Interaction{0.3f, 0.2f, 0.2f, true, false}, s->now());
        }
    }

    void run_until_done(AgentId a, int max_ticks = 200) {
        std::vector<std::pair<AgentId, Trigger>> ready;
        for (int i = 0; i < max_ticks; ++i) {
            s->grid.rebuild(s->pop.pos, s->pop.alive);
            tick_actions(*s, ready);
            ready.clear();
            if (s->pop.action[a].type == ActionType::Idle && s->pop.action[a].phase == ActionPhase::None) return;
            ++s->world.clock.tick;
        }
        FAIL() << "action did not finish";
    }

    void settle_couple() {
        BuildingId home = s->world.add_building(BuildingKind::House, Vec2i{static_cast<std::int16_t>(s->world.plaza().x + 1), s->world.plaza().y}, kWoman, 0);
        s->pop.home[kWoman] = s->pop.home[kMan] = home;
        s->pop.partner[kWoman] = kMan;
        s->pop.partner[kMan] = kWoman;
        s->world.building(home)->storage[idx(Resource::Food)] = 10;
        s->ledger.initial[idx(Resource::Food)] += 10;
        for (AgentId a : {kWoman, kMan}) s->pop.needs[a] = Needs{};
    }

    Decision pair_with(AgentId b) {
        Decision d;
        d.action = ActionType::PairUp;
        d.target = b;
        return d;
    }

    std::unique_ptr<Simulation> sim;
    WorldState* s = nullptr;
};

}  // namespace

TEST(Demography, DailyChanceFollowsTheCalendar) {
    EXPECT_FLOAT_EQ(daily_chance(0.35f, 1.0f), 0.35f);
    EXPECT_NEAR(daily_chance(0.35f, 365.0f), 0.00118f, 0.00002f);
    EXPECT_EQ(daily_chance(0.0f, 10.0f), 0.0f);
    EXPECT_EQ(daily_chance(1.0f, 10.0f), 1.0f);
}

TEST_F(DemographyTest, PairingNeedsMutualAffinityAndAdults) {
    EXPECT_FALSE(validate(*s, kWoman, pair_with(kMan)).ok);
    befriend(kWoman, kMan);
    s->pop.age_years[kMan] = 12.0f;
    EXPECT_EQ(validate(*s, kWoman, pair_with(kMan)).why, "they are too young");
    s->pop.age_years[kMan] = 30.0f;
    auto v = validate(*s, kWoman, pair_with(kMan));
    ASSERT_TRUE(v.ok) << v.why;

    begin_action(*s, kWoman, pair_with(kMan));
    run_until_done(kWoman);
    EXPECT_EQ(s->pop.partner[kWoman], kMan);
    EXPECT_EQ(s->pop.partner[kMan], kWoman);
    EXPECT_EQ(s->counters.pair_bonds, 1u);
    EXPECT_FALSE(validate(*s, 2, pair_with(kWoman)).ok);
}

TEST_F(DemographyTest, ObservationOffersPairingOnlyWhenItWouldBeAccepted) {
    ObservationLimits lim;
    auto has_pair = [](const AgentObservation& o) {
        auto acts = affordances(o);
        return std::find(acts.begin(), acts.end(), ActionType::PairUp) != acts.end();
    };
    EXPECT_FALSE(has_pair(observe(*s, kWoman, Trigger::Idle, lim)));
    befriend(kWoman, kMan);
    auto o = observe(*s, kWoman, Trigger::Idle, lim);
    EXPECT_TRUE(has_pair(o));
    auto schema = decision_schema(o).dump();
    EXPECT_NE(schema.find("pair_up"), std::string::npos);
    auto d = parse_decision(R"({"action":"pair_up","target":1,"reason":"love"})", o);
    ASSERT_TRUE(d.has_value()) << d.error();
    EXPECT_EQ(d->target, kMan);

    s->pop.age_years[kWoman] = 10.0f;
    o = observe(*s, kWoman, Trigger::Idle, lim);
    EXPECT_FALSE(has_pair(o));
    s->pop.age_years[kWoman] = 1.0f;
    EXPECT_TRUE(affordances(observe(*s, kWoman, Trigger::Idle, lim)).empty());
}

TEST_F(DemographyTest, ConceptionThenBirthGrowsEveryPerAgentSystem) {
    s->cfg.life.fertility = 1.0f;
    settle_couple();
    tick_demography_daily(*s);
    ASSERT_NE(s->pop.pregnant_since[kWoman], kNever);
    EXPECT_EQ(s->pop.pregnant_since[kMan], kNever);

    const std::size_t before = s->pop.size();
    const Tick term = static_cast<Tick>(kPregnancyYears * s->cfg.life.days_per_year * kTicksPerDay);
    s->world.clock.tick += term - 1;
    tick_births_and_care(*s);
    ASSERT_EQ(s->pop.size(), before) << "born before term";
    ++s->world.clock.tick;
    tick_births_and_care(*s);
    ASSERT_EQ(s->pop.size(), before + 1);

    const AgentId child = static_cast<AgentId>(before);
    EXPECT_EQ(s->pop.mother[child], kWoman);
    EXPECT_EQ(s->pop.father[child], kMan);
    EXPECT_EQ(s->pop.home[child], s->pop.home[kWoman]);
    EXPECT_EQ(s->pop.stage(child), LifeStage::Infant);
    EXPECT_FALSE(s->pop.can_decide(child));
    EXPECT_EQ(s->pop.pregnant_since[kWoman], kNever);
    EXPECT_EQ(s->counters.births, 1u);
    EXPECT_EQ(s->memory.of(child).episodic.size(), 0u);
    EXPECT_EQ(s->social.all().size(), s->pop.size());
    EXPECT_EQ(s->commons_balance.size(), s->pop.size());
    EXPECT_TRUE(s->groups.groups_of(child).empty());
    ASSERT_NE(s->social.find(kWoman, child), nullptr);
    EXPECT_GE(s->social.find(child, kMan)->trust, 0.5f);
    EXPECT_TRUE(close_family(s->pop, kWoman, child));

    sim->run_ticks(kTicksPerDay);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(DemographyTest, NoConceptionWithoutFoodOrRoom) {
    s->cfg.life.fertility = 1.0f;
    settle_couple();
    s->world.building(s->pop.home[kWoman])->storage[idx(Resource::Food)] = 0;
    for (AgentId a : {kWoman, kMan}) s->pop.inventory[a][idx(Resource::Food)] = 0;
    tick_demography_daily(*s);
    EXPECT_EQ(s->pop.pregnant_since[kWoman], kNever);

    s->world.building(s->pop.home[kWoman])->storage[idx(Resource::Food)] = 10;
    s->cfg.life.household_cap = 2;
    tick_demography_daily(*s);
    EXPECT_EQ(s->pop.pregnant_since[kWoman], kNever);
}

TEST_F(DemographyTest, ConceptionGateNamesTheConditionThatBlocksAndCountsFertileDays) {
    EXPECT_EQ(conception_gate(*s, kMan), ConceptionGate::NotFertile);
    EXPECT_EQ(conception_gate(*s, kWoman), ConceptionGate::NoPartner);
    settle_couple();
    EXPECT_EQ(conception_gate(*s, kWoman), ConceptionGate::Ok);
    s->pop.needs[kMan].hunger = 80.0f;
    EXPECT_EQ(conception_gate(*s, kWoman), ConceptionGate::Hungry);
    s->pop.needs[kMan] = Needs{};
    s->world.building(s->pop.home[kWoman])->storage[idx(Resource::Food)] = 0;
    for (AgentId a : {kWoman, kMan}) s->pop.inventory[a][idx(Resource::Food)] = 0;
    EXPECT_EQ(conception_gate(*s, kWoman), ConceptionGate::NoFoodAtHome);

    s->cfg.life.fertility = 0.0f;
    ConceptionGateDays days{};
    tick_demography_daily(*s, &days);
    EXPECT_EQ(days[static_cast<std::size_t>(ConceptionGate::NoFoodAtHome)], 1u);
    EXPECT_EQ(days[static_cast<std::size_t>(ConceptionGate::NotFertile)], 0u) << "men and other ages are not counted";
}

TEST_F(DemographyTest, InfantIsCarriedAndFedByAParent) {
    settle_couple();
    const AgentId child = give_birth(*s, kWoman, kMan);
    s->pop.pos[kWoman] = Vec2i{static_cast<std::int16_t>(s->world.plaza().x + 5), s->world.plaza().y};
    s->pop.inventory[kWoman][idx(Resource::Food)] = 2;
    s->pop.needs[child].hunger = 80.0f;
    const auto consumed = s->ledger.consumed[idx(Resource::Food)];
    tick_births_and_care(*s);
    EXPECT_EQ(s->pop.pos[child], s->pop.pos[kWoman]);
    EXPECT_LT(s->pop.needs[child].hunger, 50.0f);
    EXPECT_EQ(s->pop.inventory[kWoman][idx(Resource::Food)], 1);
    EXPECT_EQ(s->ledger.consumed[idx(Resource::Food)], consumed + 1);
}

TEST_F(DemographyTest, OldAgeEndsALifeAndCountsIt) {
    s->pop.age_years[2] = 115.0f;
    tick_demography_daily(*s);
    EXPECT_FALSE(s->pop.alive[2]);
    EXPECT_EQ(s->counters.old_age_deaths, 1u);
    EXPECT_TRUE(s->pop.alive[3]);
}

TEST_F(DemographyTest, AgeingFollowsTheCalendar) {
    s->cfg.life.days_per_year = 4.0f;
    const float before = s->pop.age_years[3];
    tick_demography_daily(*s);
    EXPECT_FLOAT_EQ(s->pop.age_years[3], before + 0.25f);
}

TEST_F(DemographyTest, SnapshotKeepsFamiliesAndPregnancies) {
    settle_couple();
    const AgentId child = give_birth(*s, kWoman, kMan);
    s->pop.pregnant_since[kWoman] = s->now();
    const auto hash = state_hash(*s);
    auto path = test::temp_dir("demography") / "s.snap";
    sim->save(path);

    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    Simulation other(test::small_config(2, 99), std::move(o));
    other.initialize();
    other.load(path);
    const auto& p = other.state().pop;
    EXPECT_EQ(state_hash(other.state()), hash);
    EXPECT_EQ(p.size(), s->pop.size());
    EXPECT_EQ(p.mother[child], kWoman);
    EXPECT_EQ(p.partner[kMan], kWoman);
    EXPECT_EQ(p.pregnant_since[kWoman], s->now());
    EXPECT_EQ(other.state().commons_balance.size(), p.size());
}

TEST_F(DemographyTest, HomelessAdultMovesIntoAnEmptyHouseWithPartner) {
    for (AgentId a = 0; a < s->pop.size(); ++a) s->pop.home[a] = kNoBuilding;
    for (auto& b : s->world.buildings())
        if (b.kind == BuildingKind::House) b.kind = BuildingKind::Plaza;  // only the house under test is free
    s->pop.partner[kWoman] = kMan;
    s->pop.partner[kMan] = kWoman;
    const Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), s->world.plaza().y};
    const BuildingId empty = s->world.add_building(BuildingKind::House, spot, kNoAgent, 0);
    tick_demography_daily(*s);
    EXPECT_EQ(s->pop.home[kWoman], empty);
    EXPECT_EQ(s->pop.home[kMan], empty);
    EXPECT_EQ(s->world.building(empty)->owner, kWoman);
    EXPECT_EQ(s->pop.home[2], kNoBuilding) << "one empty house, one household";
}

TEST_F(DemographyTest, UnfinishedHouseDoesNotHouseAnyone) {
    for (AgentId a = 0; a < s->pop.size(); ++a) s->pop.home[a] = kNoBuilding;
    for (auto& b : s->world.buildings())
        if (b.kind == BuildingKind::House) b.kind = BuildingKind::Plaza;  // only the house under test is free
    const Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), s->world.plaza().y};
    const BuildingId site = s->world.add_building(BuildingKind::House, spot, kNoAgent, 0);
    s->world.building(site)->complete = false;
    tick_demography_daily(*s);
    EXPECT_EQ(s->pop.home[kWoman], kNoBuilding);
}

TEST_F(DemographyTest, WorkOnAFinishedSiteDoesNotStartANewOne) {
    s->pop.inventory[kWoman][idx(Resource::Wood)] = 3;
    Decision d;
    d.action = ActionType::Build;
    d.has_place = true;
    d.place = Vec2i{static_cast<std::int16_t>(s->world.plaza().x + 3), s->world.plaza().y};
    auto v = validate(*s, kWoman, d);
    EXPECT_FALSE(v.ok);
    EXPECT_EQ(v.why, "no unfinished house there");
}

TEST(DemographyLongRun, CouplesFormAndChildrenAreBornWithoutBreakingConservation) {
    auto cfg = test::small_config(16, 5);
    cfg.life.fertility = 0.9f;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    Simulation sim(std::move(cfg), std::move(o));
    sim.initialize();
    for (int d = 0; d < 6; ++d) {
        sim.run_ticks(kTicksPerDay);
        ASSERT_TRUE(sim.conservation_ok()) << "day " << d << "\n" << sim.conservation_report();
    }
    const auto& st = sim.state();
    EXPECT_EQ(st.social.all().size(), st.pop.size());
    EXPECT_EQ(st.commons_balance.size(), st.pop.size());
    std::cout << "pair_bonds=" << st.counters.pair_bonds << " births=" << st.counters.births << " alive=" << st.pop.alive_count()
              << " total=" << st.pop.size() << "\n";
}

TEST(DemographyLongRun, BatchedObservationEqualsTheFullScan) {
    auto cfg = test::small_config(16, 5);
    cfg.life.fertility = 0.9f;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    Simulation sim(std::move(cfg), std::move(o));
    sim.initialize();
    sim.run_ticks(6 * kTicksPerDay);
    const auto& st = sim.state();
    ASSERT_GT(st.counters.births, 0u);
    const auto batch = observation_batch(st);
    ObservationLimits lim;
    int housed = 0, parents = 0;
    for (AgentId a = 0; a < st.pop.size(); ++a) {
        if (!st.pop.alive[a]) continue;
        const auto scanned = observe(st, a, Trigger::Idle, lim);
        const auto batched = observe(st, a, Trigger::Idle, lim, &batch);
        EXPECT_EQ(batched.children, scanned.children) << a;
        EXPECT_EQ(batched.household, scanned.household) << a;
        EXPECT_EQ(batched.grown_at_home, scanned.grown_at_home) << a;
        EXPECT_EQ(render_prompt(batched), render_prompt(scanned)) << a;
        housed += scanned.household > 0;
        parents += scanned.children > 0;
    }
    EXPECT_GT(housed, 0);
    EXPECT_GT(parents, 0);
}

TEST_F(DemographyTest, NamesAreBrazilianAndChildrenCarryTheFamilySurname) {
    for (AgentId a = 0; a < s->pop.size(); ++a) {
        const std::string& name = s->pop.names[a];
        ASSERT_NE(name.find(' '), std::string::npos) << name;
        EXPECT_FALSE(surname_of(name).empty()) << name;
    }
    const AgentId child = give_birth(*s, kWoman, kMan);
    EXPECT_EQ(surname_of(s->pop.names[child]), surname_of(s->pop.names[kMan]));
    const AgentId fatherless = give_birth(*s, kWoman, kNoAgent);
    EXPECT_EQ(surname_of(s->pop.names[fatherless]), surname_of(s->pop.names[kWoman]));

    Rng a(7);
    Rng b(7);
    EXPECT_EQ(random_name(a, Sex::Male), random_name(b, Sex::Male));
    EXPECT_EQ(a.state(), b.state());
}
