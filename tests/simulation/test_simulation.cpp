#include <algorithm>

#include <gtest/gtest.h>

#include "actions/actions.hpp"
#include "inference/backend.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {
std::unique_ptr<Simulation> make_sim(EngineConfig cfg, bool log = false, std::shared_ptr<IInferenceBackend> backend = nullptr) {
    SimulationOptions o;
    o.write_log = log;
    o.autosave = false;
    o.backend = std::move(backend);
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}
}  // namespace

TEST(Simulation, BaselineTenAgentsKeepResourcesConservedForThreeDays) {
    auto sim = make_sim(test::small_config(10));
    for (int d = 0; d < 3; ++d) {
        sim->run_ticks(kTicksPerDay);
        ASSERT_TRUE(sim->conservation_ok()) << "day " << d << "\n" << sim->conservation_report();
    }
}

TEST(Simulation, BaselineAgentsSurviveWithNormalResources) {
    auto sim = make_sim(test::small_config(10));
    sim->run_ticks(3 * kTicksPerDay);
    EXPECT_GE(sim->state().pop.alive_count(), 9u);
    EXPECT_GT(sim->cognition_metrics().applied, 100u);
}

TEST(Simulation, AgentsInteractWithoutScriptedOutcomes) {
    auto sim = make_sim(test::small_config(20));
    sim->run_ticks(2 * kTicksPerDay);
    const auto& c = sim->state().counters;
    EXPECT_GT(c.talks, 0u);
    EXPECT_GT(sim->state().social.edge_count(), 0u);
}

TEST(Simulation, SameSeedSameBaselineHistory) {
    auto a = make_sim(test::small_config(15, 21));
    auto b = make_sim(test::small_config(15, 21));
    a->run_ticks(kTicksPerDay);
    b->run_ticks(kTicksPerDay);
    EXPECT_EQ(state_hash(a->state()), state_hash(b->state()));
}

TEST(Simulation, DifferentSeedsDiverge) {
    auto a = make_sim(test::small_config(15, 1));
    auto b = make_sim(test::small_config(15, 2));
    a->run_ticks(kTicksPerDay);
    b->run_ticks(kTicksPerDay);
    EXPECT_NE(state_hash(a->state()), state_hash(b->state()));
}

TEST(Simulation, HybridWithMockBackendRoutesSomeDecisionsToModel) {
    auto cfg = test::small_config(10);
    cfg.cognition.mode = CognitionMode::Hybrid;
    cfg.cognition.inference.slots = 4;
    auto sim = make_sim(cfg, false, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 1})));
    sim->run_ticks(kTicksPerDay);
    const auto& cm = sim->cognition_metrics();
    EXPECT_GT(cm.llm_decisions, 0u);
    EXPECT_GT(cm.utility_decisions, 0u);
    EXPECT_TRUE(sim->conservation_ok());
}

TEST(Simulation, BarrierModeAppliesDecisionsInTheTickTheyWereRequested) {
    auto cfg = test::small_config(8);
    cfg.cognition.mode = CognitionMode::PureLlm;
    cfg.cognition.saturation = SaturationPolicy::Barrier;
    cfg.cognition.inference.slots = 3;
    auto sim = make_sim(cfg, true, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 2})));
    sim->run_ticks(kTicksPerHour * 6);
    EXPECT_EQ(sim->stats().awaiting, 0u);
    sim->log().flush();
    auto records = EventLog::load_replay(sim->state().cfg.output_dir / "history.db");
    ASSERT_FALSE(records.empty());
    for (const auto& r : records) EXPECT_EQ(r.requested, r.applied);
}

TEST(Simulation, InvalidModelDecisionsAreRejectedByTheWorldNotApplied) {
    auto cfg = test::small_config(6);
    cfg.cognition.mode = CognitionMode::PureLlm;
    cfg.cognition.saturation = SaturationPolicy::Barrier;
    auto sim = make_sim(cfg, false, std::shared_ptr<IInferenceBackend>(make_mock_backend({})));
    sim->run_ticks(kTicksPerDay);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    for (std::size_t a = 0; a < sim->state().pop.size(); ++a)
        for (auto v : sim->state().pop.inventory[a]) EXPECT_LE(v, 1000);
}

TEST(Simulation, FrameExposesCopyOfState) {
    auto sim = make_sim(test::small_config(5));
    sim->run_ticks(10);
    auto f = sim->frame();
    EXPECT_EQ(f.agents.size(), 5u);
    EXPECT_EQ(f.terrain.size(), static_cast<std::size_t>(f.width * f.height));
    EXPECT_EQ(f.tick, sim->state().now());
}

TEST(Simulation, FramesShareUnchangedNamesInsteadOfCopyingThem) {
    auto sim = make_sim(test::small_config(5));
    const auto first = sim->frame();
    sim->run_ticks(3);
    const auto second = sim->frame();
    ASSERT_EQ(second.names.size(), 1u);
    EXPECT_EQ(second.names[0].get(), first.names[0].get());
    for (AgentId a = 0; a < sim->state().pop.size(); ++a) EXPECT_EQ(second.name(a), sim->state().pop.names[a]);
}

TEST(Simulation, FramesShareTheMapUntilATileChanges) {
    auto sim = make_sim(test::small_config(5));
    const auto first = sim->frame();
    const auto second = sim->frame();
    EXPECT_TRUE(second.terrain.shares(first.terrain));
    EXPECT_TRUE(second.capacity.shares(first.capacity));
    EXPECT_TRUE(second.road.shares(first.road));

    auto& tile = sim->state().world.tiles()[0];
    tile.terrain = tile.terrain == Terrain::Rock ? Terrain::Grass : Terrain::Rock;
    tile.road = tile.road == kPaved ? kNoRoad : kPaved;
    const auto third = sim->frame();
    EXPECT_FALSE(third.terrain.shares(second.terrain));
    EXPECT_FALSE(third.road.shares(second.road));
    EXPECT_TRUE(third.capacity.shares(second.capacity));
    EXPECT_EQ(third.terrain[0], static_cast<std::uint8_t>(tile.terrain));
    EXPECT_EQ(third.road[0], tile.road);
    EXPECT_EQ(second.road[0], first.road[0]) << "an earlier frame keeps what it showed";
}

TEST(Simulation, FrameAfterLoadingShowsTheLoadedPeoplesNames) {
    auto other = make_sim(test::small_config(5, 99));
    const auto path = test::temp_dir("frame-names") / "s.snap";
    other->save(path);
    auto sim = make_sim(test::small_config(5));
    (void)sim->frame();
    sim->load(path);
    const auto f = sim->frame();
    for (AgentId a = 0; a < other->state().pop.size(); ++a) EXPECT_EQ(f.name(a), other->state().pop.names[a]);
}

TEST(Simulation, AsyncDecisionsAreAppliedWithinTheConfiguredLag) {
    auto cfg = test::small_config(10);
    cfg.cognition.mode = CognitionMode::PureLlm;
    cfg.cognition.saturation = SaturationPolicy::SlowTime;
    cfg.cognition.max_decision_lag_ticks = 2;
    cfg.cognition.inference.slots = 2;
    auto sim = make_sim(cfg, true, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 3})));
    sim->run_ticks(kTicksPerHour * 6);
    sim->log().flush();
    auto records = EventLog::load_replay(sim->state().cfg.output_dir / "history.db");
    ASSERT_GE(records.size(), 30u);
    for (const auto& r : records) EXPECT_LE(r.applied - r.requested, 2u) << "agent " << r.agent;
    EXPECT_GT(sim->stats().stalled_ticks, 0u);
}

TEST(Simulation, EstablishedVillagersKnowWhereFoodComesFrom) {
    auto sim = make_sim(test::small_config(6));
    for (AgentId a = 0; a < 6; ++a) {
        const auto& places = sim->state().memory.of(a).places;
        EXPECT_TRUE(std::any_of(places.begin(), places.end(), [](const KnownPlace& p) {
            return p.kind == PlaceKind::Resource && p.resource == Resource::Food;
        })) << "agent " << a;
    }
}

TEST(Simulation, InequalityMetricSpansEqualToConcentrated) {
    auto sim = make_sim(test::small_config(4));
    auto& pop = sim->state().pop;
    for (AgentId a = 0; a < 4; ++a) pop.inventory[a] = {2, 0, 0, 0, 0};
    EXPECT_NEAR(sim->metrics_json()["wellbeing"]["gini_carried"].get<double>(), 0.0, 1e-9);
    for (AgentId a = 0; a < 4; ++a) pop.inventory[a] = {};
    pop.inventory[0] = {8, 0, 0, 0, 0};
    EXPECT_NEAR(sim->metrics_json()["wellbeing"]["gini_carried"].get<double>(), 0.75, 1e-9);
}

TEST(Simulation, InABigVillagePeopleKnowTheWellsAndStorehousesNearestHomeAndStillLearnResources) {
    auto cfg = test::small_config(3000);
    cfg.world.width = cfg.world.height = 256;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    for (AgentId a : {AgentId{0}, AgentId{1499}, AgentId{2999}}) {
        ASSERT_NE(s.pop.home[a], kNoBuilding);
        const Vec2i home = s.world.building(s.pop.home[a])->pos;
        const auto& places = s.memory.of(a).places;
        auto count = [&](PlaceKind k) { return std::ranges::count_if(places, [k](const KnownPlace& p) { return p.kind == k; }); };
        EXPECT_EQ(count(PlaceKind::Plaza), 1);
        EXPECT_EQ(count(PlaceKind::Home), 1);
        EXPECT_EQ(count(PlaceKind::Storehouse), 2);
        for (auto [kind, place] : {std::pair{BuildingKind::Well, PlaceKind::Well}, std::pair{BuildingKind::Storehouse, PlaceKind::Storehouse}}) {
            int farthest_known = 0;
            for (const auto& p : places)
                if (p.kind == place) farthest_known = std::max(farthest_known, chebyshev(p.pos, home));
            int closer_unknown = 0;
            for (const auto& b : s.world.buildings()) {
                if (b.kind != kind) continue;
                const bool known = std::ranges::any_of(places, [&](const KnownPlace& p) { return p.kind == place && p.pos == b.pos; });
                closer_unknown += !known && chebyshev(b.pos, home) < farthest_known;
            }
            EXPECT_EQ(closer_unknown, 0) << "kind " << static_cast<int>(kind);
        }
        EXPECT_TRUE(s.memory.observe_place(a, KnownPlace{{5, 5}, PlaceKind::Resource, Resource::Wood, 9, 0, kNoAgent, 1.0f}));
    }
}

TEST(Simulation, BigVillageGetsAStockedStorehouseForEveryFiveHundredPeople) {
    auto cfg = test::small_config(3000);
    cfg.world.width = cfg.world.height = 256;
    auto sim = make_sim(std::move(cfg));
    const auto& s = sim->state();
    ASSERT_EQ(s.world.storehouses().size(), 6u);
    for (BuildingId id : s.world.storehouses()) EXPECT_GT(s.world.building(id)->storage[idx(Resource::Food)], 0);
    EXPECT_TRUE(sim->conservation_ok());
}

TEST(Simulation, DepositAndTakeUseTheNearestFinishedStorehouse) {
    auto cfg = test::small_config(3000);
    cfg.world.width = cfg.world.height = 256;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    const Vec2i central = s.world.building(s.world.storehouses().front())->pos;
    const Building& far = *s.world.building(s.world.storehouses().back());
    EXPECT_EQ(storehouse_pos(s, far.pos), far.pos);
    s.world.building(far.id)->complete = false;
    EXPECT_NE(storehouse_pos(s, far.pos), far.pos);
    s.world.building(far.id)->complete = true;
    EXPECT_EQ(storehouse_pos(s, central), central);
}

TEST(Simulation, TakeWalksOnToTheNearestStorehouseThatStillHasIt) {
    auto cfg = test::small_config(3000);
    cfg.world.width = cfg.world.height = 256;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    Building& far = *s.world.building(s.world.storehouses().back());
    far.storage[idx(Resource::Food)] = 0;
    const auto other = storehouse_pos(s, far.pos, Resource::Food);
    ASSERT_TRUE(other.has_value());
    EXPECT_NE(*other, far.pos);
    EXPECT_EQ(storehouse_pos(s, far.pos), far.pos);

    const AgentId a = 0;
    s.pop.pos[a] = far.pos;
    s.pop.inventory[a] = {};
    Decision d;
    d.action = ActionType::Take;
    d.resource = Resource::Food;
    d.amount = 2;
    EXPECT_TRUE(validate(s, a, d).ok);
}
