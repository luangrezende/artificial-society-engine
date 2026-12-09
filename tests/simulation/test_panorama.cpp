#include <gtest/gtest.h>

#include <numeric>

#include "modern/modern.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"
#include "world/buildings.hpp"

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

EngineConfig modern_config() {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    return cfg;
}

}  // namespace

TEST(Panorama, ModernVillageReadsWealthFaithAndPower) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    auto& t = s.modern.town;
    t.candidates = {2, 4};
    t.tally = {1, 3};
    s.world.clock.tick = static_cast<Tick>(t.election_day + 1) * kTicksPerDay;
    modern_daily(s);

    std::vector<AgentId> adults;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a]) continue;
        s.modern.people[a].culture[static_cast<std::size_t>(CultureDim::Religiosity)] = 0.8f;
        if (s.pop.stage(a) >= LifeStage::Adult) adults.push_back(a);
        s.modern.people[a].money = 0;
    }
    ASSERT_GE(adults.size(), 3u);
    s.modern.people[adults[0]].money = 900;
    s.modern.people[adults[1]].money = 100;
    s.modern.people[adults[0]].culture[static_cast<std::size_t>(CultureDim::Religiosity)] = 0.1f;
    s.modern.people[adults[1]].culture[static_cast<std::size_t>(CultureDim::Religiosity)] = 0.1f;
    t.tax_pct = 15;
    t.benefit = 20;

    const auto o = sim->society();
    const auto& p = o.panorama;
    EXPECT_EQ(p.alive, o.alive);
    EXPECT_EQ(p.children + p.adults + p.elders, p.alive);
    EXPECT_EQ(p.regime, view::Regime::MarketWelfare);
    EXPECT_EQ(p.tax_pct, 15);
    EXPECT_EQ(p.mayor, 4);
    EXPECT_EQ(p.mayor_terms, 1);
    ASSERT_EQ(t.elections.size(), 1u);
    EXPECT_EQ(p.mayor_since_year, t.elections[0].day);

    ASSERT_TRUE(p.money);
    EXPECT_EQ(p.holders, adults.size());
    EXPECT_EQ(p.top_count, 1u);
    EXPECT_FLOAT_EQ(p.top_share, 0.9f);
    EXPECT_EQ(p.half_count, 1u);
    EXPECT_EQ(p.without, adults.size() - 2);
    EXPECT_EQ(p.richest, static_cast<std::int32_t>(adults[0]));
    EXPECT_EQ(p.spread, view::Spread::Extreme);

    ASSERT_TRUE(p.faith);
    EXPECT_EQ(p.religious, p.alive - 2);
    EXPECT_EQ(p.religious_share, view::Share::Majority);
    EXPECT_TRUE(p.work);
    EXPECT_EQ(p.culture.size(), kCultureDims - 1);
    EXPECT_EQ(p.culture.size(), p.culture_lean.size());

    t.benefit = 0;
    EXPECT_EQ(sim->society().panorama.regime, view::Regime::MarketTaxed);
    t.tax_pct = 0;
    EXPECT_EQ(sim->society().panorama.regime, view::Regime::FreeMarket);
}

TEST(Panorama, YearsAddUpTheDailyHistory) {
    auto sim = make_sim(modern_config());
    sim->run_ticks(4 * kTicksPerDay + 5);
    const auto o = sim->society();
    const auto& years = o.panorama.years;
    ASSERT_FALSE(years.empty());
    std::uint32_t births = 0, deaths = 0;
    for (const auto& d : o.history) {
        births += d.births;
        deaths += d.deaths;
    }
    std::uint32_t year_births = 0, year_deaths = 0;
    for (std::size_t i = 0; i < years.size(); ++i) {
        year_births += years[i].births;
        year_deaths += years[i].deaths;
        if (i) EXPECT_GT(years[i].year, years[i - 1].year);
        if (i) EXPECT_EQ(years[i].alive_change, static_cast<int>(years[i].alive) - static_cast<int>(years[i - 1].alive));
    }
    EXPECT_EQ(year_births, births);
    EXPECT_EQ(year_deaths, deaths);
    EXPECT_EQ(years.back().alive, o.history.back().alive);
    std::size_t elections = 0;
    for (const auto& y : years) elections += y.elections.size();
    EXPECT_EQ(elections, o.town.elections.size());
}

TEST(Panorama, OldVillageHasNoMoneyFaithOrTown) {
    auto sim = make_sim(test::small_config(10));
    sim->run_ticks(kTicksPerDay + 3);
    const auto p = sim->society().panorama;
    EXPECT_EQ(p.regime, view::Regime::Gathering);
    EXPECT_FALSE(p.money);
    EXPECT_FALSE(p.faith);
    EXPECT_FALSE(p.work);
    EXPECT_EQ(p.mayor, -1);
    EXPECT_EQ(p.holders, p.alive);
}

TEST(Panorama, YearsListNewBlocksOfFlatsAndEvictions) {
    auto sim = make_sim(modern_config());
    sim->run_ticks(3 * kTicksPerDay + 5);
    auto& s = sim->state();
    const Tick day1 = kTicksPerDay + 3;
    s.emit(SimEvent{day1, EventKind::BuildingBuilt, 1, 2, Resource::Count, static_cast<std::int32_t>(BuildingKind::Apartment), {}, 40, "apartment"});
    s.emit(SimEvent{day1, EventKind::BuildingBuilt, 1, 1, Resource::Count, static_cast<std::int32_t>(BuildingKind::House), {}, 41, "house"});
    s.emit(SimEvent{2 * kTicksPerDay + 1, EventKind::Evicted, 3, 2, Resource::Count, 5, {}, 40, "flat 0"});
    const auto o = sim->society();
    std::vector<view::HousingEvent> blocks, evictions;
    for (const auto& y : o.panorama.years) {
        for (const auto* list : {&y.blocks_built, &y.evictions})
            for (const auto& e : *list) EXPECT_TRUE(e.day >= y.first_day && e.day <= y.last_day) << "listed in the year it happened";
        blocks.insert(blocks.end(), y.blocks_built.begin(), y.blocks_built.end());
        evictions.insert(evictions.end(), y.evictions.begin(), y.evictions.end());
    }
    ASSERT_EQ(blocks.size(), 1u) << "a finished house is not a block of flats";
    EXPECT_EQ(blocks[0].building, 40);
    EXPECT_EQ(blocks[0].owner, 2);
    EXPECT_EQ(blocks[0].day, 1);
    ASSERT_EQ(evictions.size(), 1u);
    EXPECT_EQ(evictions[0].person, 3);
    EXPECT_EQ(evictions[0].owner, 2);
    EXPECT_EQ(evictions[0].day, 2);
}
