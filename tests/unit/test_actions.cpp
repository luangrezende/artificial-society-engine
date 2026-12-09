#include <algorithm>

#include <gtest/gtest.h>

#include "actions/actions.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

class ActionsTest : public ::testing::Test {
protected:
    void SetUp() override {
        SimulationOptions o;
        o.write_log = false;
        o.autosave = false;
        sim = std::make_unique<Simulation>(test::small_config(4), std::move(o));
        sim->initialize();
        s = &sim->state();
        for (AgentId a = 0; a < 4; ++a) {
            s->pop.pos[a] = s->world.plaza();
            s->pop.inventory[a] = {};
            s->pop.action[a] = ActionState{};
            s->pop.action[a].type = ActionType::Rest;
            s->pop.action[a].phase = ActionPhase::Perform;
            s->pop.action[a].ticks_left = 500;
        }
        s->grid.rebuild(s->pop.pos, s->pop.alive);
        sync_ledger();
    }

    // Tests edit inventories directly; re-baseline so conservation checks cover only the action under test.
    void sync_ledger() {
        s->ledger = ResourceLedger{};
        auto land = s->world.tile_stock(), stored = s->world.storage_stock();
        for (std::size_t r = 0; r < kResourceCount; ++r) {
            std::int64_t carried = 0;
            for (const auto& inv : s->pop.inventory) carried += inv[r];
            s->ledger.initial[r] = land[r] + stored[r] + carried;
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

    void start(AgentId a, const Decision& d) {
        auto v = validate(*s, a, d);
        ASSERT_TRUE(v.ok) << v.why;
        begin_action(*s, a, d);
    }

    std::unique_ptr<Simulation> sim;
    WorldState* s = nullptr;
};

Decision make(ActionType t) {
    Decision d;
    d.action = t;
    return d;
}

}  // namespace

TEST_F(ActionsTest, CannotTargetSelf) {
    Decision d = make(ActionType::Talk);
    d.target = 0;
    EXPECT_FALSE(validate(*s, 0, d).ok);
}

TEST_F(ActionsTest, CannotTargetAgentOutOfSight) {
    s->pop.pos[1] = Vec2i{static_cast<std::int16_t>(s->world.plaza().x + kPerceptionRadius + 5), s->world.plaza().y};
    Decision d = make(ActionType::Talk);
    d.target = 1;
    auto v = validate(*s, 0, d);
    EXPECT_FALSE(v.ok);
    EXPECT_EQ(v.why, "target not in sight");
}

TEST_F(ActionsTest, CannotOfferGoodsNotOwned) {
    Decision d = make(ActionType::ProposeTrade);
    d.target = 1;
    d.offer_resource = Resource::Wood;
    d.offer_amount = 3;
    d.request_resource = Resource::Food;
    d.request_amount = 1;
    EXPECT_FALSE(validate(*s, 0, d).ok);
    s->pop.inventory[0][idx(Resource::Wood)] = 3;
    EXPECT_TRUE(validate(*s, 0, d).ok);
}

TEST_F(ActionsTest, CannotEatWithoutFood) {
    EXPECT_FALSE(validate(*s, 0, make(ActionType::Eat)).ok);
}

TEST_F(ActionsTest, EatingConsumesOneFoodAndKeepsLedgerExact) {
    s->pop.inventory[0][idx(Resource::Food)] = 2;
    sync_ledger();
    s->pop.needs[0].hunger = 80;
    start(0, make(ActionType::Eat));
    run_until_done(0);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Food)], 1);
    EXPECT_LT(s->pop.needs[0].hunger, 80.0f);
    EXPECT_EQ(s->ledger.consumed[idx(Resource::Food)], 1);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, GatheringTransfersFromLandWithoutCreatingResources) {
    Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), static_cast<std::int16_t>(s->world.plaza().y + 3)};
    auto& t = s->world.at(spot);
    t.terrain = Terrain::Forest;
    t.capacity = 5;
    t.amount = 5;
    s->world.at(s->world.plaza()).amount = 0;
    sync_ledger();
    Decision d = make(ActionType::Gather);
    d.resource = Resource::Wood;
    start(0, d);
    run_until_done(0);
    int got = s->pop.inventory[0][idx(Resource::Wood)];
    EXPECT_GT(got, 0);
    EXPECT_EQ(t.amount, 5 - got);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, ChangedLawMakesGatheringTheResourceFailFromThatDayOn) {
    s->cfg.world.law_change_day = 2;
    s->cfg.world.law_change_resource = "wood";
    Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), static_cast<std::int16_t>(s->world.plaza().y + 3)};
    auto& t = s->world.at(spot);
    t.terrain = Terrain::Forest;
    t.capacity = 20;
    t.amount = 20;
    sync_ledger();
    Decision d = make(ActionType::Gather);
    d.resource = Resource::Wood;
    start(0, d);
    run_until_done(0);
    const int before_law = s->pop.inventory[0][idx(Resource::Wood)];
    EXPECT_GT(before_law, 0);

    s->world.clock.tick = 2 * kTicksPerDay;
    const auto stock = t.amount;
    start(1, d);
    run_until_done(1);
    EXPECT_EQ(s->pop.inventory[1][idx(Resource::Wood)], 0);
    EXPECT_EQ(s->pop.pending_trigger[1], Trigger::Failure);
    EXPECT_EQ(t.amount, stock);

    s->world.at(s->world.plaza()).terrain = Terrain::Bush;
    s->world.at(s->world.plaza()).amount = 5;
    sync_ledger();
    Decision food = make(ActionType::Gather);
    food.resource = Resource::Food;
    start(2, food);
    run_until_done(2);
    EXPECT_GT(s->pop.inventory[2][idx(Resource::Food)], 0);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Founders, TwinPairsShareSexAgeTraitsGenomeAndMotives) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto cfg = test::small_config(8);
    cfg.population.twins = true;
    Simulation sim(cfg, std::move(o));
    sim.initialize();
    const auto& pop = sim.state().pop;
    for (AgentId a = 1; a < pop.size(); a += 2) {
        EXPECT_EQ(pop.sex[a], pop.sex[a - 1]);
        EXPECT_EQ(pop.age_years[a], pop.age_years[a - 1]);
        EXPECT_EQ(pop.personality[a].v, pop.personality[a - 1].v);
        EXPECT_EQ(pop.genome[a].learning_rate, pop.genome[a - 1].learning_rate);
        EXPECT_EQ(pop.genome[a].temperament.v, pop.genome[a - 1].temperament.v);
        EXPECT_EQ(pop.motives[a].weight, pop.motives[a - 1].weight);
        EXPECT_NE(pop.names[a], pop.names[a - 1]);
    }
    EXPECT_NE(pop.personality[0].v, pop.personality[2].v);
    EXPECT_NE(pop.sex[0], pop.sex[2]);
}

TEST_F(ActionsTest, EmptySourceFailsAndIsForgotten) {
    Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 20), static_cast<std::int16_t>(s->world.plaza().y)};
    s->world.at(spot).terrain = Terrain::Bush;
    s->world.at(spot).amount = 0;
    std::erase_if(s->memory.of(0).places, [](const KnownPlace& p) { return p.resource == Resource::Food; });
    s->memory.observe_place(0, KnownPlace{spot, PlaceKind::Resource, Resource::Food, 5, 0, kNoAgent, 1.0f});
    for (int y = -6; y <= 6; ++y)
        for (int x = -6; x <= 6; ++x) {
            Vec2i p{static_cast<std::int16_t>(s->world.plaza().x + x), static_cast<std::int16_t>(s->world.plaza().y + y)};
            if (terrain_resource(s->world.at(p).terrain) == Resource::Food) s->world.at(p).amount = 0;
        }
    Decision d = make(ActionType::Gather);
    d.resource = Resource::Food;
    start(0, d);
    run_until_done(0);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Food)], 0);
    EXPECT_EQ(s->pop.pending_trigger[0], Trigger::Failure);
    for (const auto& p : s->memory.of(0).places)
        EXPECT_FALSE(p.kind == PlaceKind::Resource && p.resource == Resource::Food && chebyshev(p.pos, spot) <= 1);
}

TEST_F(ActionsTest, AcceptedTradeSwapsGoodsAndBuildsTrust) {
    s->pop.inventory[0][idx(Resource::Wood)] = 4;
    s->pop.inventory[1][idx(Resource::Food)] = 3;
    sync_ledger();
    Decision p = make(ActionType::ProposeTrade);
    p.target = 1;
    p.offer_resource = Resource::Wood;
    p.offer_amount = 4;
    p.request_resource = Resource::Food;
    p.request_amount = 2;
    start(0, p);
    run_until_done(0);
    ASSERT_NE(s->proposals.first_open_for(1), nullptr);
    EXPECT_EQ(s->pop.pending_trigger[1], Trigger::Proposal);

    start(1, make(ActionType::AcceptTrade));
    run_until_done(1);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Wood)], 0);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Food)], 2);
    EXPECT_EQ(s->pop.inventory[1][idx(Resource::Wood)], 4);
    EXPECT_EQ(s->pop.inventory[1][idx(Resource::Food)], 1);
    EXPECT_GT(s->social.find(0, 1)->trust, 0.0f);
    EXPECT_EQ(s->counters.trades_accepted, 1u);
    EXPECT_TRUE(sim->conservation_ok());
}

TEST_F(ActionsTest, TradeFailsIfOffererSpentTheGoods) {
    s->pop.inventory[0][idx(Resource::Wood)] = 4;
    s->pop.inventory[1][idx(Resource::Food)] = 3;
    Decision p = make(ActionType::ProposeTrade);
    p.target = 1;
    p.offer_resource = Resource::Wood;
    p.offer_amount = 4;
    p.request_resource = Resource::Food;
    p.request_amount = 2;
    start(0, p);
    run_until_done(0);
    s->pop.inventory[0][idx(Resource::Wood)] = 1;
    start(1, make(ActionType::AcceptTrade));
    run_until_done(1);
    EXPECT_EQ(s->pop.inventory[1][idx(Resource::Food)], 3) << "nothing may change hands";
    EXPECT_EQ(s->counters.trades_accepted, 0u);
}

TEST_F(ActionsTest, GiveNeverTransfersMoreThanOwned) {
    s->pop.inventory[0][idx(Resource::Food)] = 2;
    Decision d = make(ActionType::Give);
    d.target = 1;
    d.resource = Resource::Food;
    d.amount = 9;
    start(0, d);
    run_until_done(0);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Food)], 0);
    EXPECT_EQ(s->pop.inventory[1][idx(Resource::Food)], 2);
}

TEST_F(ActionsTest, HouseTakesSeveralWorkSessionsThenHousesItsHomelessBuilder) {
    const BuildingSpec spec = spec_of(BuildingKind::House);
    s->pop.home[0] = kNoBuilding;
    s->pop.inventory[0][idx(Resource::Wood)] = spec.wood;
    s->pop.inventory[0][idx(Resource::Stone)] = spec.stone;
    s->pop.pos[0] = Vec2i{static_cast<std::int16_t>(s->world.plaza().x + 6), static_cast<std::int16_t>(s->world.plaza().y + 6)};
    sync_ledger();
    auto before = s->world.buildings().size();
    start(0, make(ActionType::Build));
    run_until_done(0);
    ASSERT_EQ(s->world.buildings().size(), before + 1);
    const BuildingId id = static_cast<BuildingId>(before);
    EXPECT_FALSE(s->world.building(id)->complete);
    EXPECT_EQ(s->pop.home[0], kNoBuilding);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Wood)], 0);

    int sessions = 1;
    while (!s->world.building(id)->complete && sessions < 10) {
        start(0, make(ActionType::Build));
        run_until_done(0);
        ++sessions;
    }
    EXPECT_TRUE(s->world.building(id)->complete);
    EXPECT_GE(sessions, 3);
    EXPECT_EQ(s->pop.home[0], id);
    EXPECT_EQ(s->world.buildings().size(), before + 1);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, HelperDeliversMaterialsToAnotherBuildersSite) {
    s->pop.inventory[0][idx(Resource::Wood)] = 4;
    sync_ledger();
    start(0, make(ActionType::Build));
    run_until_done(0);
    const BuildingId id = static_cast<BuildingId>(s->world.buildings().size() - 1);
    const Building& site = *s->world.building(id);
    ASSERT_FALSE(site.complete);
    EXPECT_EQ(site.delivered[idx(Resource::Wood)], 4);

    Decision idle_site = make(ActionType::Build);
    idle_site.has_place = true;
    idle_site.place = site.pos;
    EXPECT_FALSE(validate(*s, 1, idle_site).ok) << "nothing to bring and no labour the materials allow";
    s->pop.inventory[1][idx(Resource::Stone)] = 3;
    sync_ledger();
    start(1, idle_site);
    run_until_done(1);
    EXPECT_EQ(s->world.building(id)->delivered[idx(Resource::Stone)], 3);
    EXPECT_EQ(s->pop.inventory[1][idx(Resource::Stone)], 0);
    EXPECT_LE(s->world.building(id)->labour, labour_allowed(*s->world.building(id)));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, StreetPlotsPutANewSiteBesideTheRoadInsteadOfUnderfoot) {
    const Vec2i plaza = s->world.plaza();
    auto site_from = [&](AgentId a, int dx, bool street) -> std::optional<Vec2i> {
        const Vec2i p{static_cast<std::int16_t>(plaza.x + dx), static_cast<std::int16_t>(plaza.y + 12)};
        for (int y = -3; y <= 3; ++y)
            for (int x = -3; x <= 3; ++x) {
                Tile& t = s->world.at(Vec2i{static_cast<std::int16_t>(p.x + x), static_cast<std::int16_t>(p.y + y)});
                if (t.building != kNoBuilding) return std::nullopt;
                t.terrain = Terrain::Grass;
                t.amount = 0;
                t.road = kNoRoad;
            }
        s->world.at(Vec2i{static_cast<std::int16_t>(p.x + 2), p.y}).road = kTrack;
        s->cfg.world.street_plots = street;
        s->pop.pos[a] = p;
        s->pop.inventory[a][idx(Resource::Wood)] = 2;
        sync_ledger();
        const auto before = s->world.buildings().size();
        start(a, make(ActionType::Build));
        run_until_done(a);
        if (s->world.buildings().size() != before + 1) return std::nullopt;
        return s->world.buildings().back().pos;
    };
    const auto near_road = [&](Vec2i q) {
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                if (s->world.at(Vec2i{static_cast<std::int16_t>(q.x + x), static_cast<std::int16_t>(q.y + y)}).road != kNoRoad) return true;
        return false;
    };

    const auto underfoot = site_from(0, -12, false);
    ASSERT_TRUE(underfoot);
    EXPECT_EQ(*underfoot, (Vec2i{static_cast<std::int16_t>(plaza.x - 12), static_cast<std::int16_t>(plaza.y + 12)}));
    EXPECT_FALSE(near_road(*underfoot)) << "without the switch the builder's own tile wins";

    const auto street = site_from(1, 12, true);
    ASSERT_TRUE(street);
    EXPECT_TRUE(near_road(*street));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, SecondSiteOfTheSameKindNearbyIsRejected) {
    s->pop.inventory[0][idx(Resource::Wood)] = 2;
    s->pop.inventory[1][idx(Resource::Wood)] = 2;
    start(0, make(ActionType::Build));
    run_until_done(0);
    s->pop.pos[1] = Vec2i{static_cast<std::int16_t>(s->world.plaza().x + 6), s->world.plaza().y};
    auto v = validate(*s, 1, make(ActionType::Build));
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("already being built"), std::string::npos) << v.why;
}

TEST_F(ActionsTest, PavingTurnsGroundIntoARoadForTwoStone) {
    Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), static_cast<std::int16_t>(s->world.plaza().y + 3)};
    s->world.at(spot).terrain = Terrain::Grass;
    s->pop.pos[0] = spot;
    EXPECT_FALSE(validate(*s, 0, make(ActionType::BuildRoad)).ok);
    s->pop.inventory[0][idx(Resource::Stone)] = kRoadStone;
    sync_ledger();
    start(0, make(ActionType::BuildRoad));
    run_until_done(0);
    EXPECT_EQ(s->world.at(spot).road, kPaved);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Stone)], 0);
    EXPECT_FALSE(validate(*s, 0, make(ActionType::BuildRoad)).ok) << "already paved";
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, SowingTurnsOpenGroundIntoAFieldThatRegrowsFood) {
    Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), static_cast<std::int16_t>(s->world.plaza().y + 3)};
    auto& tile = s->world.at(spot);
    tile.terrain = Terrain::Grass;
    tile.road = kNoRoad;
    tile.capacity = 1;
    tile.amount = 1;
    s->pop.pos[0] = spot;
    sync_ledger();
    EXPECT_FALSE(validate(*s, 0, make(ActionType::Plant)).ok) << "nothing to sow";
    s->pop.inventory[0][idx(Resource::Food)] = 2;
    sync_ledger();
    start(0, make(ActionType::Plant));
    run_until_done(0);
    EXPECT_EQ(s->world.at(spot).terrain, Terrain::Field);
    EXPECT_EQ(s->world.at(spot).amount, 0);
    EXPECT_GT(s->world.at(spot).capacity, 0);
    EXPECT_EQ(s->pop.inventory[0][idx(Resource::Food)], 1);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_FALSE(validate(*s, 0, make(ActionType::Plant)).ok) << "already a field";

    Rng rng(7);
    for (int i = 0; i < 200 && s->world.at(spot).amount == 0; ++i) s->world.regenerate(rng, s->ledger, s->cfg.world.resources);
    EXPECT_GT(s->world.at(spot).amount, 0);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, SowingIsOfferedOnlyOnOpenGroundWithFoodInHand) {
    Vec2i spot{static_cast<std::int16_t>(s->world.plaza().x + 3), static_cast<std::int16_t>(s->world.plaza().y + 3)};
    s->world.at(spot).terrain = Terrain::Grass;
    s->world.at(spot).road = kNoRoad;
    s->pop.pos[0] = spot;
    s->pop.inventory[0][idx(Resource::Food)] = 1;
    EXPECT_TRUE(plantable(*s, spot));
    EXPECT_TRUE(validate(*s, 0, make(ActionType::Plant)).ok);
    s->world.at(spot).road = kPaved;
    EXPECT_FALSE(plantable(*s, spot)) << "a road is not open ground";
    EXPECT_FALSE(plantable(*s, s->world.plaza())) << "the plaza building";
    s->world.at(spot).road = kNoRoad;
    s->world.at(spot).terrain = Terrain::Water;
    EXPECT_FALSE(validate(*s, 0, make(ActionType::Plant)).ok);
}

TEST_F(ActionsTest, PathCrossesTheRiverAtTheBridge) {
    for (int y = 0; y < s->world.height(); ++y)
        for (int x = 0; x < s->world.width(); ++x) {
            auto& tile = s->world.at(Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)});
            tile.terrain = x == 20 ? Terrain::Water : Terrain::Grass;
            tile.road = kNoRoad;
        }
    const Vec2i bridge{20, 4};
    s->world.at(bridge).road = kPaved;
    auto path = find_path(s->world, Vec2i{10, 10}, Vec2i{30, 10}, 0);
    ASSERT_FALSE(path.empty());
    EXPECT_EQ(path.front(), (Vec2i{30, 10}));
    EXPECT_NE(std::find(path.begin(), path.end(), bridge), path.end());

    s->world.at(bridge).road = kNoRoad;
    path = find_path(s->world, Vec2i{10, 10}, Vec2i{30, 10}, 0);
    EXPECT_EQ(path.size(), 20u) << "with no bridge the straight wade is cheapest";
}

TEST_F(ActionsTest, PavedRoadDoublesWalkingSpeedAndFeetWearTheGround) {
    const std::int16_t row = 20;
    for (int x = 0; x < s->world.width(); ++x) {
        auto& tile = s->world.at(Vec2i{static_cast<std::int16_t>(x), row});
        tile.terrain = Terrain::Grass;
        tile.road = kPaved;
    }
    s->pop.pos[0] = Vec2i{5, row};
    Decision d = make(ActionType::MoveTo);
    d.has_place = true;
    d.place = Vec2i{40, row};
    start(0, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    s->grid.rebuild(s->pop.pos, s->pop.alive);
    tick_actions(*s, ready);
    EXPECT_EQ(s->pop.pos[0], (Vec2i{static_cast<std::int16_t>(5 + 2 * kMoveSpeed), row}));
    EXPECT_GT(s->world.at(Vec2i{6, row}).wear, 0);
}

TEST_F(ActionsTest, HeavyTrafficMakesATrackThatFadesWhenUnused) {
    const Vec2i p{static_cast<std::int16_t>(s->world.plaza().x + 5), static_cast<std::int16_t>(s->world.plaza().y + 5)};
    s->world.at(p).terrain = Terrain::Grass;
    s->world.at(p).wear = kTrackWear;
    s->world.settle_wear();
    EXPECT_EQ(s->world.at(p).road, kTrack);
    for (int day = 0; day < 8; ++day) s->world.settle_wear();
    EXPECT_EQ(s->world.at(p).road, kNoRoad);
}

TEST_F(ActionsTest, SharingInfoSpreadsKnowledgeWithProvenance) {
    Vec2i far{5, 5};
    s->memory.observe_place(0, KnownPlace{far, PlaceKind::Resource, Resource::Stone, 9, 0, kNoAgent, 1.0f});
    Decision d = make(ActionType::ShareInfo);
    d.target = 1;
    start(0, d);
    run_until_done(0);
    bool learned = false;
    for (const auto& p : s->memory.of(1).places)
        if (p.resource == Resource::Stone && p.pos == far) {
            learned = true;
            EXPECT_EQ(p.source, 0u);
            EXPECT_LT(p.confidence, 1.0f);
        }
    EXPECT_TRUE(learned);
}

TEST_F(ActionsTest, LimitedCommunicationCapsMessagesPerDay) {
    s->cfg.communication.limited = true;
    s->cfg.communication.max_messages_per_day = 1;
    Decision d = make(ActionType::Talk);
    d.target = 1;
    start(0, d);
    run_until_done(0);
    EXPECT_FALSE(validate(*s, 0, d).ok);
}

TEST_F(ActionsTest, StarvationKillsAndLeavesGoodsInTheWorld) {
    s->pop.inventory[2][idx(Resource::Wood)] = 3;
    sync_ledger();
    s->pop.needs[2].hunger = 100;
    s->pop.needs[2].thirst = 100;
    s->pop.health[2] = 1.0f;
    tick_needs(*s);
    EXPECT_EQ(s->pop.alive[2], 0);
    EXPECT_EQ(s->counters.deaths, 1u);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST_F(ActionsTest, EmotionsFollowNeedsAndNeuroticismAmplifiesStress) {
    auto set_needs = [&](AgentId a, float v) { s->pop.needs[a] = Needs{v, v, v, v, v}; };
    const std::size_t neuro = static_cast<std::size_t>(Trait::Neuroticism);
    s->pop.personality[0].v[neuro] = 100;
    s->pop.personality[1].v[neuro] = 0;
    s->pop.personality[2].v[neuro] = 0;
    for (AgentId a = 0; a < 3; ++a) {
        s->pop.emotions[a] = Emotions{};
        s->pop.health[a] = 100.0f;
    }
    for (int i = 0; i < 60; ++i) {
        set_needs(0, 90.0f);
        set_needs(1, 90.0f);
        set_needs(2, 5.0f);
        tick_needs(*s);
    }
    const auto& e = s->pop.emotions;
    EXPECT_GT(e[0].stress, e[1].stress) << "same distress, more neuroticism";
    EXPECT_GT(e[1].stress, e[2].stress) << "same temperament, worse needs";
    EXPECT_GT(e[2].happiness, e[1].happiness);
    EXPECT_GT(e[1].fear, e[2].fear);
    EXPECT_EQ(s->pop.alive[0] + s->pop.alive[1] + s->pop.alive[2], 3);
}

TEST_F(ActionsTest, StrangersInViewPromptAtMostOneDecisionPerCooldown) {
    for (auto& edges : s->social.all()) edges.clear();
    s->pop.pending_trigger[0] = Trigger::None;
    perceive(*s, 0);
    EXPECT_EQ(s->pop.pending_trigger[0], Trigger::Stranger);
    s->pop.pending_trigger[0] = Trigger::None;
    perceive(*s, 0);
    EXPECT_EQ(s->pop.pending_trigger[0], Trigger::None) << "a second stranger inside the cooldown";
    s->world.clock.tick += kStrangerNoticeCooldownTicks;
    perceive(*s, 0);
    EXPECT_EQ(s->pop.pending_trigger[0], Trigger::Stranger) << "next stranger after the cooldown";
    const auto& ep = s->memory.of(0).episodic;
    EXPECT_EQ(std::count_if(ep.begin(), ep.end(), [](const MemoryItem& m) { return m.kind == MemoryKind::NoticedStranger; }), 2);
}

TEST_F(ActionsTest, MovingToWhereYouAlreadyAreIsRejected) {
    Decision d;
    d.action = ActionType::MoveTo;
    d.has_place = true;
    d.place = s->pop.pos[0];
    auto v = validate(*s, 0, d);
    EXPECT_FALSE(v.ok);
    EXPECT_EQ(v.why, "already there");
}
