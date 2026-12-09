#include <gtest/gtest.h>

#include <algorithm>

#include "actions/actions.hpp"
#include "brain/mind.hpp"
#include "brain/policy.hpp"
#include "cognition/utility_policy.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/demography.hpp"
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

EngineConfig brain_config(int population = 10, std::uint64_t seed = 7, bool learning = true) {
    auto cfg = test::small_config(population, seed);
    cfg.brain.enabled = true;
    cfg.brain.learning = learning;
    return cfg;
}

void run_action(WorldState& s, AgentId a, const Decision& d) {
    auto v = validate(s, a, d);
    ASSERT_TRUE(v.ok) << v.why;
    begin_action(s, a, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 300; ++i) {
        s.grid.rebuild(s.pop.pos, s.pop.alive);
        tick_actions(s, ready);
        ready.clear();
        if (s.pop.action[a].type == ActionType::Idle && s.pop.action[a].phase == ActionPhase::None) return;
        ++s.world.clock.tick;
    }
    FAIL() << "action did not finish";
}

void park(WorldState& s, AgentId a, Vec2i at) {
    s.pop.pos[a] = at;
    s.pop.action[a] = ActionState{};
    s.pop.action[a].type = ActionType::Rest;
    s.pop.action[a].phase = ActionPhase::Perform;
    s.pop.action[a].ticks_left = 500;
}

}  // namespace

TEST(Mind, EveryNetworkLearnsFromItsOwnLifeInsideTheTick) {
    auto sim = make_sim(brain_config());
    sim->run_ticks(2 * kTicksPerDay);
    const auto& s = sim->state();
    ASSERT_EQ(s.brain.size(), s.pop.size());
    EXPECT_GT(sim->stats().neural_decisions, 0u);
    int learned = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.brain.stats(a).updates > 0 && s.brain.drift(a, brain_seed(s.cfg.simulation.seed, a), s.cfg.brain.init_scale) > 0.0f) ++learned;
    EXPECT_GE(learned, static_cast<int>(s.pop.size()) / 2);
    EXPECT_FALSE(std::equal(s.brain.params(0).begin(), s.brain.params(0).end(), s.brain.params(1).begin()));
    EXPECT_TRUE(sim->conservation_ok());
}

TEST(Mind, FrozenNetworksStillChooseButNeverChange) {
    auto sim = make_sim(brain_config(10, 7, false));
    sim->run_ticks(kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_GT(sim->stats().neural_decisions, 0u);
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        EXPECT_EQ(s.brain.stats(a).updates, 0u);
        EXPECT_FLOAT_EQ(s.brain.drift(a, brain_seed(s.cfg.simulation.seed, a), s.cfg.brain.init_scale), 0.0f);
    }
}

TEST(Mind, WithoutTheBrainNothingIsAllocatedButMotivesStillWork) {
    auto sim = make_sim(test::small_config(10));
    sim->run_ticks(3 * kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_EQ(s.brain.size(), 0u);
    EXPECT_EQ(sim->stats().neural_decisions, 0u);
    bool moved = false;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto& m = s.pop.motives[a];
        EXPECT_EQ(s.pop.motive_history[a].size(), 2u) << "midnight of day 1 and day 2; the third runs when day 4 starts";
        for (std::size_t d = 0; d < kDriveCount; ++d) moved |= std::abs(m.weight[d] - m.set_point[d]) > 1e-3f;
    }
    EXPECT_TRUE(moved) << "three days of outcomes should move someone's weights off their set point";
}

TEST(Mind, SnapshotKeepsEveryBrainAndResumesIdentically) {
    auto cfg = brain_config(8, 11);
    auto straight = make_sim(cfg);
    straight->run_ticks(2 * kTicksPerDay);

    auto first = make_sim(cfg);
    first->run_ticks(kTicksPerDay);
    auto path = test::temp_dir("mind") / "s.snap";
    const auto before = state_hash(first->state());
    first->save(path);
    first.reset();

    auto resumed = make_sim(test::small_config(2, 1));
    resumed->load(path);
    EXPECT_EQ(state_hash(resumed->state()), before);
    EXPECT_EQ(resumed->state().brain.size(), 8u);
    resumed->run_ticks(kTicksPerDay);
    EXPECT_EQ(state_hash(resumed->state()), state_hash(straight->state()));
}

TEST(Mind, ChildrenInheritPredispositionsNotWhatTheirParentsBecame) {
    auto sim = make_sim(brain_config(4));
    auto& s = sim->state();
    for (AgentId p : {AgentId{0}, AgentId{1}}) {
        s.pop.genome[p].temperament.v.fill(50);
        s.pop.personality[p].v.fill(100);
    }
    const AgentId child = give_birth(s, 0, 1);
    for (auto v : s.pop.personality[child].v) {
        EXPECT_GE(v, 35);
        EXPECT_LE(v, 65);
    }
    EXPECT_EQ(s.pop.personality[child].v, s.pop.genome[child].temperament.v);
    ASSERT_EQ(s.brain.size(), s.pop.size());
    EXPECT_EQ(s.brain.stats(child).updates, 0u);
    EXPECT_FLOAT_EQ(s.brain.drift(child, brain_seed(s.cfg.simulation.seed, child), s.cfg.brain.init_scale), 0.0f);
    EXPECT_TRUE(s.memory.of(child).episodic.empty()) << "no memory is inherited";
}

// Brief §47, ethics: two agents with different values face the same request for help.
TEST(Mind, SameDilemmaDifferentValuesDifferentChoices) {
    AgentObservation o;
    o.self = 0;
    o.personality.v.fill(50);
    o.needs.hunger = 30;
    o.inventory[idx(Resource::Food)] = 5;
    SeenAgent neighbour;
    neighbour.id = 1;
    neighbour.known = true;
    neighbour.trust = 0.3f;
    neighbour.affinity = 0.3f;
    neighbour.looks_hungry = true;
    o.agents.push_back(neighbour);
    Proposal help;
    help.kind = ProposalKind::HelpRequest;
    help.from = 1;
    help.to = 0;
    help.request_resource = Resource::Food;
    help.request_amount = 2;
    o.pending = help;

    auto with_values = [&](float altruism, float wealth) {
        AgentObservation v = o;
        v.motives.fill(kMeanWeight);
        v.motives[idx(Drive::Altruism)] = altruism;
        v.motives[idx(Drive::Wealth)] = wealth;
        int accepted = 0;
        for (std::uint64_t seed = 0; seed < 50; ++seed) {
            Rng rng(seed);
            accepted += utility_decide(v, rng).action == ActionType::AcceptTrade;
        }
        return accepted;
    };
    EXPECT_GE(with_values(0.9f, 0.1f), 45);
    EXPECT_LE(with_values(0.1f, 0.9f), 5);

    auto give_score = [&](float altruism, float wealth) {
        AgentObservation v = o;
        v.pending.reset();
        v.motives.fill(kMeanWeight);
        v.motives[idx(Drive::Altruism)] = altruism;
        v.motives[idx(Drive::Wealth)] = wealth;
        for (const auto& op : instinct_options(v))
            if (op.decision.action == ActionType::Give && op.decision.target == 1) return op.instinct;
        return -1e9f;
    };
    EXPECT_GT(give_score(0.9f, 0.1f), give_score(0.1f, 0.9f) + 0.4f);
}

// Brief §47, beliefs: wrong information arrives through a real channel, then direct evidence corrects it, and the
// objective world never changes because of what anyone believes.
TEST(Mind, HearsayIsCorrectedBySightWithoutTouchingTheWorld) {
    auto sim = make_sim(test::small_config(4));
    auto& s = sim->state();
    Vec2i empty{-1, -1};
    for (int y = 4; y < s.world.height() - 4 && empty.x < 0; ++y)
        for (int x = 4; x < s.world.width() - 4 && empty.x < 0; ++x) {
            bool any_wood = false;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                    const auto& t = s.world.at(Vec2i{static_cast<std::int16_t>(x + dx), static_cast<std::int16_t>(y + dy)});
                    any_wood |= terrain_resource(t.terrain) == Resource::Wood && t.amount >= 2;
                }
            if (!any_wood) empty = Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
        }
    ASSERT_GE(empty.x, 0);
    const auto tile_before = s.world.at(empty).amount;

    const Vec2i plaza = s.world.plaza();
    for (AgentId a = 0; a < 4; ++a) park(s, a, plaza);
    s.memory.all()[1].places.clear();
    s.memory.observe_place(0, KnownPlace{empty, PlaceKind::Resource, Resource::Wood, 10, s.now(), kNoAgent, 1.0f});
    Decision share;
    share.action = ActionType::ShareInfo;
    share.target = 1;
    share.resource = Resource::Wood;
    run_action(s, 0, share);

    auto belief = [&](AgentId a) -> const KnownPlace* {
        for (const auto& p : s.memory.of(a).places)
            if (p.kind == PlaceKind::Resource && p.resource == Resource::Wood && p.pos == empty) return &p;
        return nullptr;
    };
    ASSERT_NE(belief(1), nullptr);
    EXPECT_EQ(belief(1)->source, 0u);
    EXPECT_EQ(belief(1)->last_amount, 10);
    EXPECT_LT(belief(1)->confidence, 1.0f);
    EXPECT_EQ(s.world.at(empty).amount, tile_before) << "a belief never changes the world";

    park(s, 1, empty);
    perceive(s, 1);
    EXPECT_EQ(belief(1), nullptr) << "seeing the place empty must override hearsay";
    EXPECT_NE(belief(0), nullptr) << "the teller, who has not looked again, keeps the wrong belief";
    EXPECT_EQ(s.world.at(empty).amount, tile_before);
}

TEST(Mind, OnlyDeathsFromNeedsTeachTheNetwork) {
    auto sim = make_sim(brain_config(4));
    sim->run_ticks(kTicksPerHour * 6);
    auto& s = sim->state();
    std::vector<AgentId> open;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.brain.pending(a).active) open.push_back(a);
    ASSERT_GE(open.size(), 2u);

    const AgentId old = open[0];
    const auto old_updates = s.brain.stats(old).updates;
    mind_death(s, old, false);
    EXPECT_EQ(s.brain.stats(old).updates, old_updates) << "old age is not a consequence of the last choice";
    EXPECT_FALSE(s.brain.pending(old).active);

    const AgentId starved = open[1];
    const auto starved_updates = s.brain.stats(starved).updates;
    mind_death(s, starved, true);
    EXPECT_GT(s.brain.stats(starved).updates, starved_updates);
    EXPECT_FALSE(s.brain.pending(starved).active);
}

TEST(Mind, PeopleWhoKnewTheDeadLearnTheLessonTheDeadCannotUse) {
    auto run = [](float vicarious) {
        auto cfg = brain_config(4);
        cfg.brain.vicarious = vicarious;
        auto sim = make_sim(cfg);
        auto& s = sim->state();
        BrainInput situation{};
        situation[0] = 0.9f;
        situation[kStateFeatures + static_cast<std::size_t>(ActionType::Sleep)] = 1.0f;
        open_transition(s.brain, 0, situation, s.now());
        s.social.interact(1, 0, Interaction{0.5f, 0.3f, 0.3f}, s.now());
        const AgentId stranger = give_birth(s, 2, 3);
        EXPECT_EQ(s.social.find(stranger, 0), nullptr) << "a newborn of another couple never met the dead";
        const std::vector<float> friend_before(s.brain.params(1).begin(), s.brain.params(1).end());
        const std::vector<float> stranger_before(s.brain.params(stranger).begin(), s.brain.params(stranger).end());
        mind_death(s, 0, true);
        const bool friend_learned = !std::equal(friend_before.begin(), friend_before.end(), s.brain.params(1).begin());
        const bool stranger_learned = !std::equal(stranger_before.begin(), stranger_before.end(), s.brain.params(stranger).begin());
        return std::tuple{friend_learned, stranger_learned, s.brain.stats(1).vicarious_updates};
    };
    const auto [learned, stranger_learned, count] = run(1.0f);
    EXPECT_TRUE(learned);
    EXPECT_FALSE(stranger_learned) << "only someone who knew the person learns from the death";
    EXPECT_EQ(count, 1u);
    const auto [off, off_stranger, off_count] = run(0.0f);
    EXPECT_FALSE(off);
    EXPECT_EQ(off_count, 0u);
}

TEST(Mind, ChildrenMoveTowardTheirParentsValuationButFrozenOnesDoNot) {
    auto run = [](bool learning) {
        auto sim = make_sim(brain_config(4, 7, learning));
        auto& s = sim->state();
        const AgentId child = give_birth(s, 0, 1);
        AgentObservation o;
        o.self = child;
        o.personality.v.fill(50);
        o.stage = LifeStage::Child;
        std::vector<Option> options(2);
        options[0].instinct = 0.5f;
        options[0].decision.action = ActionType::Rest;
        options[1].instinct = 0.5f;
        options[1].decision.action = ActionType::Explore;
        for (int i = 0; i < 5; ++i) mind_decide(s, child, o, options);
        return s.brain.stats(child).taught_updates;
    };
    EXPECT_EQ(run(true), 10u) << "five choices, two living parents";
    EXPECT_EQ(run(false), 0u);
}
