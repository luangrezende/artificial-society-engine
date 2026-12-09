#include <gtest/gtest.h>

#include <cmath>
#include <numeric>

#include "brain/genome.hpp"
#include "core/rng.hpp"
#include "motivation/motivation.hpp"
#include "population/population.hpp"

using namespace ase;

namespace {

Personality flat(std::uint8_t v = 50) {
    Personality p;
    p.v.fill(v);
    return p;
}

float mean_of(const DriveArray& w) { return std::accumulate(w.begin(), w.end(), 0.0f) / static_cast<float>(kDriveCount); }

}  // namespace

TEST(Motivation, SetPointFollowsTemperamentButIsNotTheTrait) {
    MotiveConfig cfg;
    Personality kind = flat(), cold = flat();
    kind.v[static_cast<std::size_t>(Trait::Empathy)] = 95;
    cold.v[static_cast<std::size_t>(Trait::Empathy)] = 5;
    auto a = motives_from_set_point(set_point_from_personality(kind), cfg);
    auto b = motives_from_set_point(set_point_from_personality(cold), cfg);
    EXPECT_GT(a.weight[idx(Drive::Altruism)], b.weight[idx(Drive::Altruism)] + 0.2f);
    EXPECT_NEAR(mean_of(a.weight), kMeanWeight, 1e-4f);
    EXPECT_NEAR(mean_of(b.weight), kMeanWeight, 1e-4f);
}

TEST(Motivation, SameOutcomeIsWorthDifferentAmountsToDifferentPeople) {
    MotiveConfig cfg;
    DriveArray giver{}, keeper{};
    giver.fill(0.5f);
    keeper.fill(0.5f);
    giver[idx(Drive::Altruism)] = 0.9f;
    giver[idx(Drive::Wealth)] = 0.1f;
    keeper[idx(Drive::Altruism)] = 0.1f;
    keeper[idx(Drive::Wealth)] = 0.9f;
    auto g = motives_from_set_point(giver, cfg), k = motives_from_set_point(keeper, cfg);
    const auto gift = RewardVector{}.with(Drive::Altruism, 0.5f).with(Drive::Wealth, -0.3f);
    EXPECT_GT(personal_utility(g, gift), 0.5f);
    EXPECT_LT(personal_utility(k, gift), -0.2f);
}

TEST(Motivation, DailyChangeIsCappedAndMeanIsKept) {
    MotiveConfig cfg;
    auto m = motives_from_set_point(set_point_from_personality(flat()), cfg);
    for (int i = 0; i < 50; ++i) experience(m, RewardVector{}.with(Drive::Knowledge, 1.0f));
    const auto before = m.weight;
    daily_update(m, cfg);
    for (std::size_t d = 0; d < kDriveCount; ++d) EXPECT_LE(std::abs(m.weight[d] - before[d]), cfg.max_daily_change + 1e-6f);
    EXPECT_GT(m.weight[idx(Drive::Knowledge)], before[idx(Drive::Knowledge)]);
    EXPECT_NEAR(mean_of(m.weight), kMeanWeight, 0.03f);
}

TEST(Motivation, ExperienceShiftsWeightsAndAbsenceRelaxesThemBack) {
    MotiveConfig cfg;
    auto m = motives_from_set_point(set_point_from_personality(flat()), cfg);
    const float start = m.weight[idx(Drive::Family)];
    for (int day = 0; day < 40; ++day) {
        experience(m, RewardVector{}.with(Drive::Family, 1.0f));
        daily_update(m, cfg);
    }
    const float raised = m.weight[idx(Drive::Family)];
    EXPECT_GT(raised, start + 0.15f);
    for (int day = 0; day < 200; ++day) daily_update(m, cfg);
    EXPECT_NEAR(m.weight[idx(Drive::Family)], m.set_point[idx(Drive::Family)], 0.02f);
    for (float w : m.weight) {
        EXPECT_TRUE(std::isfinite(w));
        EXPECT_GE(w, cfg.min_weight);
        EXPECT_LE(w, cfg.max_weight);
    }
}

TEST(Motivation, ValuesSpreadThroughTrustedConversationOnly) {
    MotiveConfig cfg;
    DriveArray a{}, b{};
    a.fill(0.5f);
    b.fill(0.5f);
    a[idx(Drive::Wealth)] = 0.9f;
    a[idx(Drive::Comfort)] = 0.1f;
    auto speaker = motives_from_set_point(a, cfg);
    auto listener = motives_from_set_point(b, cfg), stranger = listener;
    const float before = listener.weight[idx(Drive::Wealth)];
    for (int i = 0; i < 10; ++i) {
        socialize(listener, speaker, 0.8f, 0.9f, cfg);
        socialize(stranger, speaker, 0.8f, 0.0f, cfg);
    }
    daily_update(listener, cfg);
    daily_update(stranger, cfg);
    EXPECT_GT(listener.weight[idx(Drive::Wealth)], before);
    EXPECT_NEAR(stranger.weight[idx(Drive::Wealth)], before, 1e-5f);
}

TEST(Motivation, HistoryKeepsOnlyTheConfiguredDays) {
    MotiveConfig cfg;
    cfg.history_days = 5;
    auto m = motives_from_set_point(set_point_from_personality(flat()), cfg);
    std::deque<MotiveSample> h;
    for (std::uint32_t day = 0; day < 12; ++day) push_history(h, day, m, cfg);
    ASSERT_EQ(h.size(), 5u);
    EXPECT_EQ(h.front().day, 7u);
    EXPECT_EQ(h.back().weight[0], static_cast<std::uint8_t>(std::lround(m.weight[0] * 200.0f)));
}

TEST(Genome, InheritanceMixesParentsAndMutationAddsVariation) {
    Rng rng(1);
    Genome mother = founder_genome(flat(20), rng), father = founder_genome(flat(80), rng);
    GeneticsConfig none;
    none.mutation = 0.0f;
    Rng r1(9);
    Genome exact = inherit_genome(mother, &father, r1, none);
    EXPECT_EQ(exact.temperament.v[0], 50);
    EXPECT_FLOAT_EQ(exact.learning_rate, 0.5f * (mother.learning_rate + father.learning_rate));

    GeneticsConfig some;
    some.mutation = 0.2f;
    Rng r2(9), r3(9);
    Genome x = inherit_genome(mother, &father, r2, some), y = inherit_genome(mother, &father, r3, some);
    EXPECT_EQ(x.temperament.v, y.temperament.v) << "same seed, same child";
    int differs = 0;
    Rng r4(10);
    for (int i = 0; i < 20; ++i) differs += inherit_genome(mother, &father, r4, some).temperament.v[0] != 50;
    EXPECT_GT(differs, 10);
    EXPECT_GE(x.plasticity, 0.05f);
    EXPECT_LE(x.plasticity, 1.0f);
}

TEST(Genome, ChildrenLearnFasterThanAdultsAndAdultsThanElders) {
    Genome g;
    g.plasticity = 0.5f;
    EXPECT_GT(stage_plasticity(g, 8.0f), stage_plasticity(g, 30.0f));
    EXPECT_GT(stage_plasticity(g, 30.0f), stage_plasticity(g, 70.0f));
    Genome rigid = g, supple = g;
    rigid.plasticity = 0.1f;
    supple.plasticity = 0.9f;
    EXPECT_GT(stage_plasticity(supple, 70.0f), stage_plasticity(rigid, 70.0f));
}

TEST(Motivation, TheBodyCountsTheSameForEveryoneOnTopOfPersonalValues) {
    MotiveConfig cfg;
    Motives careless, careful;
    careless.weight.fill(kMeanWeight);
    careful.weight.fill(kMeanWeight);
    careless.weight[idx(Drive::Survival)] = 0.1f;
    careful.weight[idx(Drive::Survival)] = 0.9f;
    const auto meal = RewardVector{}.with(Drive::Survival, 0.5f);
    const auto chat = RewardVector{}.with(Drive::Belonging, 0.5f);

    EXPECT_FLOAT_EQ(lived_utility(careless, meal, cfg), personal_utility(careless, meal)) << "weight 0 changes nothing";
    cfg.body_weight = 3.0f;
    EXPECT_FLOAT_EQ(lived_utility(careless, meal, cfg) - personal_utility(careless, meal), 1.5f);
    EXPECT_FLOAT_EQ(lived_utility(careful, meal, cfg) - personal_utility(careful, meal), 1.5f);
    EXPECT_FLOAT_EQ(lived_utility(careless, chat, cfg), personal_utility(careless, chat)) << "other drives stay personal";
}
