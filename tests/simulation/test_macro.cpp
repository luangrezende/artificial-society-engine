#include <gtest/gtest.h>

#include <algorithm>

#include "core/config.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "population/population.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

EngineConfig modern_config(int population, std::uint64_t seed = 42) {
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

}  // namespace

TEST(Macro, EveryoneStartsWithTheConfiguredMoneyAndTheRichAdultsWithTheirs) {
    auto cfg = modern_config(40);
    cfg.modern.start_money = 10'000;
    cfg.modern.rich_count = 3;
    cfg.modern.rich_money = 1'000'000;
    auto sim = make_sim(cfg);
    const auto& s = sim->state();
    int rich = 0, plain = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto money = s.modern.people[a].money;
        if (money == 1'000'000) {
            ++rich;
            EXPECT_GE(s.pop.age_years[a], kAdultAge) << "a child was made rich";
        } else {
            EXPECT_EQ(money, 10'000);
            ++plain;
        }
    }
    EXPECT_EQ(rich, 3);
    EXPECT_EQ(plain, 37);
    EXPECT_EQ(s.modern.ledger.initial, modern_money_total(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Macro, TheRichAreASeededChoice) {
    auto pick = [](std::uint64_t seed) {
        auto cfg = modern_config(40, seed);
        cfg.modern.start_money = 10'000;
        cfg.modern.rich_count = 3;
        cfg.modern.rich_money = 1'000'000;
        auto sim = make_sim(cfg);
        std::vector<AgentId> rich;
        for (AgentId a = 0; a < sim->state().pop.size(); ++a)
            if (sim->state().modern.people[a].money == 1'000'000) rich.push_back(a);
        return rich;
    };
    EXPECT_EQ(pick(7), pick(7));
}

TEST(Macro, WithoutStartMoneyTheVillageDrawsMoneyByAge) {
    auto sim = make_sim(modern_config(10));
    const auto& s = sim->state();
    bool varied = false;
    for (AgentId a = 1; a < s.pop.size(); ++a) varied |= s.modern.people[a].money != s.modern.people[0].money;
    EXPECT_TRUE(varied);
}

TEST(Macro, StartMoneyRejectsNegativeAmountsAndMoreRichThanPeople) {
    auto j = config_to_json(modern_config(10));
    j["modern"]["rich_count"] = 11;
    j["modern"]["rich_money"] = 1'000'000;
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
    j["modern"]["rich_count"] = 1;
    j["modern"]["rich_money"] = -5;
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
}

TEST(Macro, TheDailySeriesFollowsMoneyAndTheRichFromDayZero) {
    auto cfg = modern_config(40);
    cfg.modern.start_money = 10'000;
    cfg.modern.rich_count = 3;
    cfg.modern.rich_money = 1'000'000;
    auto sim = make_sim(cfg);
    const auto& day0 = sim->state().modern.macro.front();
    EXPECT_EQ(day0.day, 0);
    EXPECT_EQ(day0.rich_alive, 3);
    EXPECT_EQ(day0.rich_money, 3'000'000);
    EXPECT_EQ(day0.median_money, 10'000);
    const double adults_money = 3'000'000.0 + 10'000.0 * (day0.adults - 3);
    EXPECT_NEAR(day0.top1_share, 1'000'000.0 / adults_money, 1e-4);
    EXPECT_NEAR(day0.top01_share, 1'000'000.0 / adults_money, 1e-4);
    EXPECT_GT(day0.gini, 0.5f);

    sim->run_ticks(3 * kTicksPerDay);
    const auto& macro = sim->state().modern.macro;
    ASSERT_GE(macro.size(), 3u);
    EXPECT_EQ(macro.back().day, sim->state().world.clock.day() - 1);
    for (std::size_t i = 1; i < macro.size(); ++i) {
        EXPECT_EQ(macro[i].day, macro[i - 1].day + 1);
        EXPECT_GE(macro[i].births, macro[i - 1].births);
        EXPECT_GE(macro[i].deaths, macro[i - 1].deaths);
    }
}

TEST(Macro, TheSeriesAndTheRichSurviveASnapshot) {
    auto cfg = modern_config(40);
    cfg.modern.rich_count = 2;
    cfg.modern.rich_money = 500'000;
    auto sim = make_sim(cfg);
    sim->run_ticks(2 * kTicksPerDay);
    const auto path = test::temp_dir("macro") / "m.snap";
    sim->save(path);
    auto other = make_sim(modern_config(10, 9));
    other->load(path);
    EXPECT_EQ(other->state().modern.rich, sim->state().modern.rich);
    ASSERT_EQ(other->state().modern.macro.size(), sim->state().modern.macro.size());
    EXPECT_EQ(other->state().modern.macro.back().rich_money, sim->state().modern.macro.back().rich_money);
    EXPECT_EQ(state_hash(other->state()), state_hash(sim->state()));
}

TEST(Macro, ARichPersonWhoMovesAwayCountsAsLeftNotDead) {
    auto cfg = modern_config(40);
    cfg.modern.disease = false;
    cfg.life.days_per_year = 1.0f;
    cfg.modern.departure = 1.0f;
    cfg.modern.rich_count = 1;
    cfg.modern.rich_money = 1'000'000;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId rich = s.modern.rich.front();
    s.pop.age_years[rich] = 30.0f;
    s.modern.people[rich].money = 0;
    if (AgentId p = s.pop.partner[rich]; p != kNoAgent) s.modern.people[p].money = 0;
    s.pop.needs[rich].hunger = 95.0f;
    const auto deaths = s.counters.deaths;
    modern_departures(s);
    ASSERT_NE(s.pop.left_at[rich], kNever);
    EXPECT_EQ(s.counters.deaths, deaths);

    const auto samples = s.modern.macro.size();
    sim->run_ticks(2 * kTicksPerDay);
    ASSERT_GT(s.modern.macro.size(), samples);
    const auto& last = s.modern.macro.back();
    EXPECT_EQ(last.rich_left, 1);
    EXPECT_EQ(last.rich_alive, 0);
    std::uint64_t left = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) left += s.pop.left_at[a] != kNever;
    EXPECT_EQ(last.departures, left);
}

TEST(Macro, AVillageOfTenIsOneNeighbourhoodWithTheVillageServices) {
    auto sim = make_sim(modern_config(10));
    const auto& m = sim->state().modern;
    ASSERT_EQ(m.districts.size(), 1u);
    EXPECT_EQ(m.districts[0].market, m.market_id);
    EXPECT_EQ(m.districts[0].clinic, m.clinic);
    EXPECT_EQ(m.districts[0].school, m.school);
    EXPECT_EQ(m.districts[0].church, m.church);
    EXPECT_EQ(m.districts[0].food_target, 80);
    EXPECT_EQ(m.districts[0].water_target, 30);
}

TEST(Macro, AThousandPeopleLiveInFourNeighbourhoodsEachWithItsServicesAndStaff) {
    auto cfg = modern_config(1000);
    cfg.world.width = cfg.world.height = 256;
    auto sim = make_sim(cfg);
    const auto& s = sim->state();
    const auto& m = s.modern;
    ASSERT_EQ(m.districts.size(), 4u);
    int halls = 0;
    for (const auto& b : s.world.buildings()) halls += b.kind == BuildingKind::TownHall;
    EXPECT_EQ(halls, 1);
    std::vector<int> residents(m.districts.size(), 0);
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        ASSERT_NE(s.pop.home[a], kNoBuilding);
        EXPECT_EQ(s.pop.pos[a], s.world.building(s.pop.home[a])->pos) << "founders start at home";
        ++residents[district_index(s, a)];
    }
    for (std::size_t d = 0; d < m.districts.size(); ++d) {
        const auto& here = m.districts[d];
        for (BuildingId b : {here.market, here.clinic, here.school, here.church}) EXPECT_NE(b, kNoBuilding) << "district " << d;
        EXPECT_GT(residents[d], 200);
        EXPECT_EQ(here.food_target, 80 * ((residents[d] + 9) / 10));
        EXPECT_NE(holder_at(s, Occupation::Shopkeeper, d), kNoAgent) << "district " << d;
        EXPECT_NE(holder_at(s, Occupation::Doctor, d), kNoAgent) << "district " << d;
    }
    std::vector<Vec2i> homes;
    for (const auto& b : s.world.buildings())
        if (b.kind == BuildingKind::House) homes.push_back(b.pos);
    std::ranges::sort(homes, {}, [](Vec2i p) { return std::pair{p.x, p.y}; });
    EXPECT_EQ(std::ranges::adjacent_find(homes), homes.end()) << "two houses on one tile";
}

TEST(Macro, ATownTooBigForTheMapSaysHowLargeTheMapMustBe) {
    auto cfg = modern_config(1000);
    cfg.world.width = cfg.world.height = 128;
    try {
        make_sim(cfg);
        FAIL() << "expected the map to be refused";
    } catch (const std::invalid_argument& e) {
        EXPECT_NE(std::string(e.what()).find("needs a world of at least"), std::string::npos);
    }
}

TEST(Macro, NeighbourhoodsSurviveASnapshot) {
    auto cfg = modern_config(1000);
    cfg.world.width = cfg.world.height = 256;
    auto sim = make_sim(cfg);
    sim->run_ticks(kTicksPerDay / 2);
    const auto path = test::temp_dir("districts") / "d.snap";
    sim->save(path);
    auto other = make_sim(modern_config(10, 9));
    other->load(path);
    ASSERT_EQ(other->state().modern.districts.size(), 4u);
    EXPECT_EQ(state_hash(other->state()), state_hash(sim->state()));
    sim->run_ticks(kTicksPerDay / 2);
    other->run_ticks(kTicksPerDay / 2);
    EXPECT_EQ(state_hash(other->state()), state_hash(sim->state()));
}
