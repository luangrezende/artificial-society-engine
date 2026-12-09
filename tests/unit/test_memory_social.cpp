#include <algorithm>

#include <gtest/gtest.h>

#include "memory/memory.hpp"
#include "social/social.hpp"

using namespace ase;

namespace {
MemoryItem item(Tick t, MemoryKind k, AgentId other = kNoAgent, float importance = 0.3f) {
    MemoryItem m;
    m.tick = t;
    m.kind = k;
    m.other = other;
    m.importance = importance;
    return m;
}
}  // namespace

TEST(Memory, RepeatedEventWithinADayIsMergedNotDuplicated) {
    MemorySystem ms;
    ms.resize(1);
    ms.record(0, item(10, MemoryKind::Talked, 3));
    ms.record(0, item(20, MemoryKind::Talked, 3));
    ASSERT_EQ(ms.of(0).episodic.size(), 1u);
    EXPECT_EQ(ms.of(0).episodic[0].count, 2);
    EXPECT_EQ(ms.of(0).episodic[0].tick, 20u);
}

TEST(Memory, CapacityEvictsWeakestItem) {
    MemorySystem ms;
    ms.resize(1);
    ms.record(0, item(0, MemoryKind::SawDeath, 1, 1.0f));
    for (AgentId i = 0; i < MemorySystem::kEpisodicCap + 10; ++i)
        ms.record(0, item(static_cast<Tick>(kTicksPerDay * 2 + i), MemoryKind::Talked, 100 + i, 0.05f));
    const auto& ep = ms.of(0).episodic;
    EXPECT_EQ(ep.size(), MemorySystem::kEpisodicCap);
    bool kept = std::any_of(ep.begin(), ep.end(), [](const MemoryItem& m) { return m.kind == MemoryKind::SawDeath; });
    EXPECT_TRUE(kept) << "an important memory should outlive trivial recent ones";
}

TEST(Memory, RetrievalFavorsPeoplePresentNow) {
    MemorySystem ms;
    ms.resize(1);
    ms.record(0, item(100, MemoryKind::Talked, 5));
    ms.record(0, item(100, MemoryKind::Talked, 6));
    std::vector<AgentId> present{6};
    auto got = ms.retrieve(0, 110, MemoryQuery{present, {}, 1});
    ASSERT_EQ(got.size(), 1u);
    EXPECT_EQ(got[0]->other, 6u);
}

TEST(Memory, WithoutPersistenceDailyConsolidationWipesExperience) {
    MemorySystem ms;
    ms.resize(1);
    ms.record(0, item(1, MemoryKind::Talked, 2));
    ms.learn(0, ActionType::Gather, true, 1.0f);
    ms.observe_place(0, KnownPlace{{5, 5}, PlaceKind::Resource, Resource::Food, 4, 1, kNoAgent, 1.0f});
    ms.observe_place(0, KnownPlace{{1, 1}, PlaceKind::Storehouse, Resource::Count, 0, 1, kNoAgent, 1.0f});
    ms.consolidate(0, kTicksPerDay, false);
    EXPECT_TRUE(ms.of(0).episodic.empty());
    EXPECT_EQ(ms.of(0).strategy[static_cast<std::size_t>(ActionType::Gather)].tries, 0);
    ASSERT_EQ(ms.of(0).places.size(), 1u);
    EXPECT_EQ(ms.of(0).places[0].kind, PlaceKind::Storehouse);
}

TEST(Memory, StrategyValueTracksOutcomes) {
    MemorySystem ms;
    ms.resize(1);
    for (int i = 0; i < 5; ++i) ms.learn(0, ActionType::Explore, false, -0.5f);
    const auto& s = ms.of(0).strategy[static_cast<std::size_t>(ActionType::Explore)];
    EXPECT_EQ(s.tries, 5);
    EXPECT_EQ(s.successes, 0);
    EXPECT_LT(s.value, 0.0f);
}

TEST(Memory, HearsayDoesNotOverwriteOwnObservation) {
    MemorySystem ms;
    ms.resize(1);
    ms.observe_place(0, KnownPlace{{5, 5}, PlaceKind::Resource, Resource::Food, 4, 10, kNoAgent, 1.0f});
    ms.observe_place(0, KnownPlace{{5, 6}, PlaceKind::Resource, Resource::Food, 9, 20, 3, 0.5f});
    ASSERT_EQ(ms.of(0).places.size(), 1u);
    EXPECT_EQ(ms.of(0).places[0].source, kNoAgent);
    EXPECT_EQ(ms.of(0).places[0].last_amount, 4);
}

TEST(Memory, FixedPlacesLeaveHalfTheMemoryForResources) {
    MemorySystem ms;
    ms.resize(1);
    auto at = [](int x) { return Vec2i{static_cast<std::int16_t>(x * 5), 0}; };
    for (int i = 0; i < 20; ++i) ms.observe_place(0, KnownPlace{at(i), PlaceKind::Well, Resource::Count, 0, 0, kNoAgent, 1.0f});
    EXPECT_EQ(ms.of(0).places.size(), MemorySystem::kFixedPlaceCap);
    EXPECT_TRUE(ms.observe_place(0, KnownPlace{{0, 50}, PlaceKind::Home, Resource::Count, 0, 0, kNoAgent, 1.0f}));
    for (int i = 0; i < 20; ++i)
        EXPECT_TRUE(ms.observe_place(0, KnownPlace{{static_cast<std::int16_t>(i * 5), 100}, PlaceKind::Resource, Resource::Food, 5, 0, kNoAgent, 1.0f}));
    EXPECT_EQ(ms.of(0).places.size(), MemorySystem::kPlaceCap);
    const auto resources = std::ranges::count_if(ms.of(0).places, [](const KnownPlace& p) { return p.kind == PlaceKind::Resource; });
    EXPECT_EQ(static_cast<std::size_t>(resources), MemorySystem::kPlaceCap - MemorySystem::kFixedPlaceCap - 1);
}

TEST(Social, RelationshipsAreDirectedAndSparse) {
    SocialGraph g;
    g.resize(3);
    g.interact(0, 1, {0.1f, 0.2f, 0.3f, true, false}, 5);
    ASSERT_NE(g.find(0, 1), nullptr);
    EXPECT_EQ(g.find(1, 0), nullptr);
    EXPECT_EQ(g.edge_count(), 1u);
    EXPECT_FLOAT_EQ(g.find(0, 1)->trust, 0.2f);
}

TEST(Social, EdgeListIsCapped) {
    SocialGraph g;
    g.resize(200);
    for (AgentId b = 1; b < 120; ++b) g.interact(0, b, {0.1f, 0.0f, 0.0f, false, false}, b);
    EXPECT_EQ(g.of(0).size(), SocialGraph::kMaxEdges);
}

TEST(Social, ValuesAreClamped) {
    SocialGraph g;
    g.resize(2);
    for (int i = 0; i < 50; ++i) g.interact(0, 1, {0.5f, 0.5f, -0.5f, false, true}, 1);
    EXPECT_FLOAT_EQ(g.find(0, 1)->trust, 1.0f);
    EXPECT_FLOAT_EQ(g.find(0, 1)->affinity, -1.0f);
    EXPECT_EQ(g.find(0, 1)->conflicts, 50);
}

TEST(Groups, JoinLeaveAndDissolve) {
    GroupRegistry r;
    r.resize(4);
    GroupId g = r.create(0, GroupPurpose::Farming, "farmers", 1);
    EXPECT_TRUE(r.join(g, 1));
    EXPECT_FALSE(r.join(g, 1)) << "double join";
    EXPECT_TRUE(r.is_member(g, 1));
    r.leave(g, 0);
    r.leave(g, 1);
    EXPECT_FALSE(r.get(g)->active);
    EXPECT_FALSE(r.join(g, 2)) << "dissolved groups take no members";
}

TEST(Groups, MembershipLimitPerAgent) {
    GroupRegistry r;
    r.resize(5);
    GroupId a = r.create(1, GroupPurpose::Social, "a", 0);
    GroupId b = r.create(2, GroupPurpose::Social, "b", 0);
    GroupId c = r.create(3, GroupPurpose::Social, "c", 0);
    EXPECT_TRUE(r.join(a, 0));
    EXPECT_TRUE(r.join(b, 0));
    EXPECT_FALSE(r.join(c, 0));
}

TEST(Proposals, ExpireAfterDeadline) {
    ProposalBook book;
    Proposal p;
    p.from = 0;
    p.to = 1;
    p.expires = 10;
    book.open(p);
    EXPECT_EQ(book.expire(9), 0u);
    EXPECT_EQ(book.expire(10), 1u);
    EXPECT_EQ(book.first_open_for(1), nullptr);
}
