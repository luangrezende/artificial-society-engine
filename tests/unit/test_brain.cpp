#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "brain/policy.hpp"

using namespace ase;

namespace {

BrainSystem make_brains(std::size_t n, int hidden = 16, int replay = 4) {
    BrainSystem b;
    b.configure(hidden, replay);
    b.resize(n);
    for (AgentId a = 0; a < n; ++a) b.init_agent(a, brain_seed(42, a), 1.0f);
    return b;
}

BrainInput sample_input(float v) {
    BrainInput x{};
    x[0] = v;
    x[3] = 1.0f - v;
    x[kStateFeatures + 2] = 1.0f;
    return x;
}

Option option(ActionType t, float instinct) {
    Option o;
    o.instinct = instinct;
    o.decision.action = t;
    return o;
}

}  // namespace

TEST(Brain, ParameterCountScalesWithHiddenUnits) {
    for (const double target : {1e3, 1e4, 1e5}) {
        const auto hidden = static_cast<int>(std::lround((target - 1.0) / static_cast<double>(kBrainInputs + 2)));
        BrainSystem b;
        b.configure(hidden, 0);
        EXPECT_EQ(b.params_per_agent(), static_cast<std::size_t>(hidden) * (kBrainInputs + 2) + 1);
        EXPECT_NEAR(static_cast<double>(b.params_per_agent()), target, (kBrainInputs + 2) / 2.0 + 1.0) << hidden;
    }
}

TEST(Brain, InitialisationIsReproducibleAndIndividual) {
    auto a = make_brains(3), b = make_brains(3);
    EXPECT_TRUE(std::equal(a.arena().begin(), a.arena().end(), b.arena().begin()));
    EXPECT_FALSE(std::equal(a.params(0).begin(), a.params(0).end(), a.params(1).begin()));
    EXPECT_FLOAT_EQ(a.drift(1, brain_seed(42, 1), 1.0f), 0.0f);
}

TEST(Brain, BatchedEvaluationMatchesSingleEvaluation) {
    auto b = make_brains(2);
    std::vector<BrainInput> xs;
    for (int c = 0; c < 4; ++c) {
        BrainInput x = sample_input(0.3f);
        x[kStateFeatures + static_cast<std::size_t>(c)] = 1.0f;
        x[kBrainInputs - 1] = 0.25f * static_cast<float>(c);
        xs.push_back(x);
    }
    std::vector<float> q;
    b.forward_many(1, xs, q);
    for (std::size_t c = 0; c < xs.size(); ++c) EXPECT_NEAR(q[c], b.forward(1, xs[c]), 1e-5f);
}

TEST(Brain, TrainingMovesOnlyThatAgentsWeightsTowardTheTarget) {
    auto b = make_brains(2);
    const auto other_before = std::vector<float>(b.params(1).begin(), b.params(1).end());
    const BrainInput x = sample_input(0.7f);
    const float start_error = std::abs(1.0f - b.forward(0, x));
    for (int i = 0; i < 200; ++i) b.train(0, x, 1.0f, 0.05f, 2.0f, 8.0f);
    EXPECT_LT(std::abs(1.0f - b.forward(0, x)), 0.05f * start_error + 0.01f);
    EXPECT_GT(b.stats(0).total_abs_delta, 0.0);
    EXPECT_GT(b.drift(0, brain_seed(42, 0), 1.0f), 0.0f);
    EXPECT_TRUE(std::equal(other_before.begin(), other_before.end(), b.params(1).begin()));
}

TEST(Brain, NonFiniteTargetsAndHugeErrorsDoNotBreakTheWeights) {
    auto b = make_brains(1);
    const BrainInput x = sample_input(0.5f);
    b.train(0, x, std::nanf(""), 0.1f, 2.0f, 8.0f);
    for (int i = 0; i < 100; ++i) b.train(0, x, 1e9f, 0.5f, 2.0f, 8.0f);
    for (float w : b.params(0)) {
        EXPECT_TRUE(std::isfinite(w));
        EXPECT_LE(std::abs(w), 8.0f);
    }
}

TEST(Brain, ReplayBufferIsBounded) {
    auto b = make_brains(1, 8, 3);
    for (int i = 0; i < 10; ++i) b.remember(0, sample_input(0.1f * static_cast<float>(i)), 1.0f);
    EXPECT_EQ(b.replay_count()[0], 3);
    b.replay_one(0, 0.01f, 2.0f, 8.0f);
    EXPECT_EQ(b.stats(0).updates, 1u);
}

// Two options the instincts rate equally; only one pays. A learning brain comes to prefer it, a frozen one
// keeps choosing at chance. The preference must come from weight changes, not from any stored memory.
TEST(Brain, LearningBrainFindsTheOptionThatPaysAndFrozenBrainDoesNot) {
    auto run = [](bool learning) {
        BrainConfig cfg;
        cfg.learning = learning;
        cfg.half_life_hours = 0.0f;
        auto b = make_brains(1);
        Genome g;
        g.exploration = 0.05f;
        AgentObservation o;
        DriveArray motives{};
        motives.fill(kMeanWeight);
        const std::array<Option, 2> options{option(ActionType::Explore, 0.5f), option(ActionType::Rest, 0.5f)};
        Rng rng(5);
        int late_good = 0;
        for (int episode = 0; episode < 400; ++episode) {
            auto c = choose(b, 0, o, motives, g, options, cfg, rng);
            close_transition(b, 0, c.best_q, false, 0.05f, cfg, Tick(episode));
            open_transition(b, 0, c.x, Tick(episode));
            const bool good = options[c.index].decision.action == ActionType::Explore;
            add_reward(b, 0, good ? 1.0f : 0.0f);
            if (episode >= 300) late_good += good;
        }
        return std::pair{late_good, b.drift(0, brain_seed(42, 0), 1.0f)};
    };
    auto [learned, moved] = run(true);
    auto [frozen, still] = run(false);
    EXPECT_GT(learned, 85) << "learning brain should pick the paying option most of the time";
    EXPECT_GT(moved, 0.0f);
    EXPECT_LT(frozen, 70);
    EXPECT_GT(frozen, 30);
    EXPECT_FLOAT_EQ(still, 0.0f);
}

TEST(Brain, MotivesTiltChoicesBeforeAnyLearning) {
    DriveArray curious{}, homely{};
    curious.fill(kMeanWeight);
    homely.fill(kMeanWeight);
    curious[idx(Drive::Knowledge)] = 1.0f;
    homely[idx(Drive::Comfort)] = 1.0f;
    EXPECT_GT(motive_bias(curious, ActionType::Explore), motive_bias(homely, ActionType::Explore));
    EXPECT_GT(motive_bias(homely, ActionType::Rest), motive_bias(curious, ActionType::Rest));
}

TEST(Brain, HistoryRecordsDriftAndIsBounded) {
    BrainConfig cfg;
    cfg.history_days = 3;
    auto b = make_brains(1);
    for (int i = 0; i < 50; ++i) b.train(0, sample_input(0.4f), 2.0f, 0.05f, 2.0f, 8.0f);
    for (std::uint32_t day = 0; day < 6; ++day) sample_history(b, 0, day, brain_seed(42, 0), cfg);
    ASSERT_EQ(b.history()[0].size(), 3u);
    EXPECT_GT(b.history()[0].back().drift, 0.0f);
    EXPECT_EQ(b.history()[0].back().updates, 50u);
}

TEST(Brain, FutureValueIsDiscountedBySimulatedTimeNotByDecisionCount) {
    BrainConfig cfg;
    cfg.half_life_hours = 24.0f;
    EXPECT_FLOAT_EQ(time_discount(cfg, 0), 1.0f);
    EXPECT_NEAR(time_discount(cfg, kTicksPerDay), 0.5f, 1e-6f);
    EXPECT_NEAR(time_discount(cfg, 2 * kTicksPerDay), 0.25f, 1e-6f);
    EXPECT_GT(time_discount(cfg, kTicksPerHour), 0.97f) << "a short action barely discounts what comes next";
    cfg.half_life_hours = 0.0f;
    EXPECT_FLOAT_EQ(time_discount(cfg, kTicksPerHour), 0.0f);
}

// Every reward is positive here, yet an option that pays less per hour than the agent usually gets must end up
// valued below zero; without centering it would look good just for paying something.
TEST(Brain, BelowAverageOptionLosesValueEvenWhenItsRewardIsPositive) {
    auto run = [](bool centered) {
        BrainConfig cfg;
        cfg.half_life_hours = 0.0f;
        cfg.average_reward = centered;
        auto b = make_brains(1);
        AgentObservation o;
        DriveArray motives{};
        motives.fill(kMeanWeight);
        std::array<float, kStateFeatures> state{};
        encode_state(o, motives, state);
        Decision rich, poor;
        rich.action = ActionType::Gather;
        poor.action = ActionType::Rest;
        const auto xr = encode(state, rich, o), xp = encode(state, poor, o);
        Tick now = 0;
        auto step = [&](const BrainInput& x, float reward) {
            open_transition(b, 0, x, now);
            add_reward(b, 0, reward);
            now += kTicksPerHour;
            close_transition(b, 0, 0.0f, false, 0.05f, cfg, now);
        };
        for (int i = 0; i < 300; ++i) step(i % 4 == 0 ? xp : xr, i % 4 == 0 ? 0.2f : 1.0f);
        return b.forward(0, xp);
    };
    EXPECT_LT(run(true), 0.0f);
    EXPECT_GT(run(false), 0.0f);
}

TEST(Brain, BootstrapValueFollowsTheAgentsOwnPolicyNotTheBestOption) {
    auto b = make_brains(1);
    BrainConfig cfg;
    Genome g;
    g.exploration = 0.3f;
    AgentObservation o;
    DriveArray motives{};
    motives.fill(kMeanWeight);
    const std::array<Option, 3> options{option(ActionType::Explore, 0.5f), option(ActionType::Rest, 0.5f), option(ActionType::Sleep, 0.5f)};
    Rng rng(3);
    const auto c = choose(b, 0, o, motives, g, options, cfg, rng);
    ASSERT_EQ(c.q.size(), 3u);
    EXPECT_LE(c.expected_q, c.best_q);
    EXPECT_GE(c.expected_q, *std::min_element(c.q.begin(), c.q.end()));
    EXPECT_LT(c.expected_q, c.best_q) << "with distinct values and some exploration, the max overstates what follows";
}


TEST(Brain, StateShowsWhatExploringFound) {
    AgentObservation o;
    DriveArray motives{};
    motives.fill(kMeanWeight);
    std::array<float, kStateFeatures> before{}, after{};
    encode_state(o, motives, before);
    SeenPlace food;
    food.kind = PlaceKind::Resource;
    food.resource = Resource::Food;
    food.amount = 6;
    food.distance = 10;
    o.places.push_back(food);
    encode_state(o, motives, after);
    EXPECT_NE(before, after) << "knowing a food place must change what the network sees";
}

TEST(Brain, InheritedTrustDecidesHowMuchTheLearnedValueCounts) {
    auto b = make_brains(1);
    BrainConfig cfg;
    AgentObservation o;
    DriveArray motives{};
    motives.fill(kMeanWeight);
    const std::array<Option, 2> options{option(ActionType::Explore, 0.5f), option(ActionType::Rest, 0.2f)};
    auto scores = [&](float trust) {
        Genome g;
        g.learning_trust = trust;
        Rng rng(1);
        return choose(b, 0, o, motives, g, options, cfg, rng);
    };
    const auto none = scores(0.0f), full = scores(1.0f);
    for (std::size_t i = 0; i < options.size(); ++i) {
        const float base = options[i].instinct + motive_bias(motives, options[i].decision.action);
        EXPECT_FLOAT_EQ(none.score[i], base);
        EXPECT_NEAR(full.score[i], base + 2.0f * cfg.influence * full.q[i], 1e-6f);
    }
}

// Thirst on, drinking pays; thirst off, it does not. With one output per action the network can tell the two apart
// through the hidden features instead of keeping a single bonus for drinking.
TEST(Brain, ActionHeadsLearnWhenAnActionPaysNotJustThatItPays) {
    auto run = [](bool heads) {
        BrainSystem b;
        b.configure(16, 0, heads);
        b.resize(1);
        b.init_agent(0, 9, 1.0f);
        EXPECT_EQ(b.params_per_agent(), kBrainInputs * 16 + 16 + (heads ? kActionCount : 1) * 17);
        auto input = [](float thirst, ActionType a) {
            BrainInput x{};
            x[1] = thirst;
            x[kStateFeatures + static_cast<std::size_t>(a)] = 1.0f;
            return x;
        };
        for (int i = 0; i < 3000; ++i) {
            const bool thirsty = i % 2 == 0;
            b.train(0, input(thirsty ? 1.0f : 0.0f, ActionType::Drink), thirsty ? 1.0f : 0.0f, 0.05f, 2.0f, 8.0f);
            b.train(0, input(thirsty ? 1.0f : 0.0f, ActionType::Explore), 0.3f, 0.05f, 2.0f, 8.0f);
        }
        return b.forward(0, input(0.0f, ActionType::Drink)) - b.forward(0, input(0.0f, ActionType::Explore));
    };
    EXPECT_LT(run(true), -0.15f) << "not thirsty: exploring should be worth more than drinking";
}
