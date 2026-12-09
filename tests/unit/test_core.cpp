#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "core/config.hpp"
#include "core/rng.hpp"
#include "world/settlements.hpp"
#include "world/spatial.hpp"
#include "world/world.hpp"
#include "test_support.hpp"

using namespace ase;

TEST(Rng, SameSeedGivesSameSequence) {
    Rng a(42, 7), b(42, 7);
    for (int i = 0; i < 1000; ++i) ASSERT_EQ(a.next_u32(), b.next_u32());
}

TEST(Rng, RestoredStateContinuesSequence) {
    Rng a(9);
    for (int i = 0; i < 10; ++i) a.next_u32();
    Rng b;
    b.restore(a.state(), a.inc());
    EXPECT_EQ(a.next_u32(), b.next_u32());
}

TEST(Rng, BelowStaysInRange) {
    Rng r(1);
    for (int i = 0; i < 10000; ++i) ASSERT_LT(r.below(7), 7u);
}

TEST(Config, RejectsUnknownCognitionMode) {
    EXPECT_THROW(config_from_json(nlohmann::json{{"cognition", {{"mode", "telepathy"}}}}), std::invalid_argument);
}

TEST(Config, RoundTripsThroughJson) {
    auto c = test::small_config(33, 99);
    c.cognition.mode = CognitionMode::Hybrid;
    auto back = config_from_json(config_to_json(c));
    EXPECT_EQ(back.population.size, 33);
    EXPECT_EQ(back.simulation.seed, 99u);
    EXPECT_EQ(back.cognition.mode, CognitionMode::Hybrid);
    EXPECT_EQ(back.world.width, c.world.width);
}

TEST(Config, LawChangeAndTwinsRoundTripAndAreValidated) {
    auto c = test::small_config(10);
    c.world.law_change_day = 7;
    c.world.law_change_resource = "wood";
    c.population.twins = true;
    auto back = config_from_json(config_to_json(c));
    EXPECT_EQ(back.world.law_change_day, 7);
    EXPECT_EQ(back.world.law_change_resource, "wood");
    EXPECT_TRUE(back.population.twins);
    EXPECT_THROW(config_from_json(nlohmann::json{{"world", {{"law_change_day", 3}, {"law_change_resource", "gold"}}}}), std::invalid_argument);
    EXPECT_THROW(config_from_json(nlohmann::json{{"world", {{"law_change_day", -1}}}}), std::invalid_argument);
}

TEST(Config, StreetPlotsIsOffByDefaultAndRoundTrips) {
    auto c = test::small_config(10);
    EXPECT_FALSE(c.world.street_plots);
    c.world.street_plots = true;
    EXPECT_TRUE(config_from_json(config_to_json(c)).world.street_plots);
}

TEST(World, GenerationIsDeterministicPerSeed) {
    auto cfg = test::small_config(20, 5);
    World w1, w2;
    Rng r1(5), r2(5);
    generate_world(w1, cfg, r1);
    generate_world(w2, cfg, r2);
    ASSERT_EQ(w1.tiles().size(), w2.tiles().size());
    for (std::size_t i = 0; i < w1.tiles().size(); ++i) {
        ASSERT_EQ(w1.tiles()[i].terrain, w2.tiles()[i].terrain);
        ASSERT_EQ(w1.tiles()[i].amount, w2.tiles()[i].amount);
    }
}

TEST(World, EstablishedVillageHasStorehouseWellAndHomes) {
    auto cfg = test::small_config(12);
    World w;
    Rng r(1);
    auto homes = generate_world(w, cfg, r);
    int stores = 0, wells = 0;
    for (const auto& b : w.buildings()) {
        stores += b.kind == BuildingKind::Storehouse;
        wells += b.kind == BuildingKind::Well;
    }
    EXPECT_EQ(stores, 1);
    EXPECT_EQ(wells, 1);
    for (auto h : homes.homes) EXPECT_NE(h, kNoBuilding);
}

TEST(World, WaterSupplyGrowsWithTheVillage) {
    for (auto [pop, expected] : {std::pair{100, 1}, std::pair{101, 2}, std::pair{1000, 10}}) {
        auto cfg = test::small_config(pop);
        cfg.world.width = cfg.world.height = 224;
        World w;
        Rng r(5);
        auto homes = generate_world(w, cfg, r);
        int wells = 0;
        for (const auto& b : w.buildings())
            if (b.kind == BuildingKind::Well) {
                ++wells;
                EXPECT_EQ(w.at(b.pos).terrain, Terrain::Water);
                EXPECT_GT(w.at(b.pos).amount, 0);
            }
        EXPECT_EQ(wells, expected) << "population " << pop;
        for (auto h : homes.homes) EXPECT_NE(h, kNoBuilding);
    }
}

TEST(World, GenesisHasNoBuildings) {
    auto cfg = test::small_config(12);
    cfg.world.scenario = "genesis";
    World w;
    Rng r(1);
    auto homes = generate_world(w, cfg, r);
    EXPECT_TRUE(w.buildings().empty());
    for (auto h : homes.homes) EXPECT_EQ(h, kNoBuilding);
}

TEST(Settlements, FinishedHousesWithinTheGapFormOnePlaceAndRoadsBesideThemAreCounted) {
    auto cfg = test::small_config(12);
    cfg.world.scenario = "genesis";
    World w;
    Rng r(1);
    generate_world(w, cfg, r);
    auto add = [&](BuildingKind k, int x, int y, bool complete) {
        Building b;
        b.id = static_cast<BuildingId>(w.buildings().size());
        b.kind = k;
        b.pos = Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
        b.complete = complete;
        w.buildings().push_back(b);
    };
    add(BuildingKind::House, 10, 10, true);
    add(BuildingKind::House, 13, 10, true);
    add(BuildingKind::House, 16, 12, true);
    add(BuildingKind::House, 23, 12, true);  // 7 tiles from the nearest house: a place of its own
    add(BuildingKind::House, 40, 40, true);
    add(BuildingKind::House, 42, 41, true);
    add(BuildingKind::House, 44, 40, true);
    add(BuildingKind::House, 11, 11, false);
    add(BuildingKind::Storehouse, 12, 12, true);
    w.at(Vec2i{41, 40}).road = kTrack;

    const auto rep = find_settlements(w);
    EXPECT_EQ(rep.houses, 7);
    EXPECT_EQ(rep.houses_by_road, 2);
    ASSERT_EQ(rep.settlements.size(), 3u);
    EXPECT_EQ(rep.settlements[0].houses, 3);
    EXPECT_EQ(rep.settlements[0].centre, (Vec2i{13, 10}));
    EXPECT_EQ(rep.settlements[1].houses, 3);
    EXPECT_EQ(rep.settlements[1].centre, (Vec2i{42, 40}));
    EXPECT_EQ(rep.settlements[2].houses, 1);
    const Vec2i plaza = w.plaza();
    EXPECT_EQ(rep.settlements[2].distance_from_plaza, std::max(std::abs(23 - plaza.x), std::abs(12 - plaza.y)));
    EXPECT_EQ(settlements_json(rep)["count"], 3);
}

TEST(World, RegenerationIsRecordedInLedger) {
    auto cfg = test::small_config(10);
    World w;
    Rng r(3);
    generate_world(w, cfg, r);
    for (auto& t : w.tiles()) t.amount = 0;
    ResourceLedger ledger;
    auto before = w.tile_stock();
    for (int i = 0; i < 20; ++i) w.regenerate(r, ledger, ResourceLevel::Normal);
    auto after = w.tile_stock();
    for (std::size_t i = 0; i < kResourceCount; ++i) EXPECT_EQ(after[i] - before[i], ledger.regenerated[i]);
}

TEST(SpatialGrid, RadiusQueryMatchesBruteForce) {
    Rng r(11);
    std::vector<Vec2i> pos;
    std::vector<std::uint8_t> alive;
    for (int i = 0; i < 500; ++i) {
        pos.push_back({static_cast<std::int16_t>(r.below(100)), static_cast<std::int16_t>(r.below(100))});
        alive.push_back(i % 9 != 0);
    }
    SpatialGrid g;
    g.reset(100, 100, 8);
    g.rebuild(pos, alive);
    Vec2i c{50, 50};
    std::vector<AgentId> got;
    g.for_each_in_radius(c, 10, [&](AgentId a) { got.push_back(a); });
    std::vector<AgentId> want;
    for (AgentId a = 0; a < pos.size(); ++a)
        if (alive[a] && chebyshev(pos[a], c) <= 10) want.push_back(a);
    std::sort(got.begin(), got.end());
    EXPECT_EQ(got, want);
}
