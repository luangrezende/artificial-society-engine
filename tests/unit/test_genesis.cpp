#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "genesis/lab.hpp"

using namespace ase;
using namespace ase::genesis;

namespace {

// A flat, calm, dry meadow: only the structure rules are under test.
Nature meadow() {
    NatureConfig cfg;
    cfg.size = 16;
    Nature n;
    n.generate(cfg, 7);
    for (Cell& c : n.cells()) c = Cell{};
    n.env().wind = 0.0f;
    return n;
}

std::uint32_t piece(Nature& n, Matter m, Vec2i at) { return n.make_piece(m, typical(m), at, 0); }

Vec2i v(int x, int y) { return {static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)}; }

LabConfig small(Arm arm, int people = 3) {
    LabConfig c;
    c.people = people;
    c.arm = arm;
    c.nature.size = 30;
    return c;
}

}  // namespace

TEST(GenesisMatter, VariationIsDeterministicAndBounded) {
    const Properties a = vary(Matter::Wood, 3, 10, 0.08f);
    const Properties b = vary(Matter::Wood, 3, 10, 0.08f);
    const Properties c = vary(Matter::Wood, 3, 11, 0.08f);
    EXPECT_EQ(a, b);
    EXPECT_NE(a, c);
    for (std::size_t i = 0; i < kPropertyCount; ++i) {
        EXPECT_LE(std::abs(a[i] - typical(Matter::Wood)[i]), 0.0801f);
        EXPECT_GE(a[i], 0.0f);
        EXPECT_LE(a[i], 1.0f);
    }
}

TEST(GenesisMatter, FibreBindsEarthAndWaterWeakens) {
    const Properties daub = mix(typical(Matter::Earth), typical(Matter::Fiber));
    EXPECT_GT(daub[idx(Property::Strength)], typical(Matter::Earth)[idx(Property::Strength)]);
    EXPECT_LT(daub[idx(Property::Permeability)], typical(Matter::Fiber)[idx(Property::Permeability)]);
    const Properties soaked = wetted(typical(Matter::Earth), 1.0f);
    EXPECT_LT(soaked[idx(Property::LoadCapacity)], typical(Matter::Earth)[idx(Property::LoadCapacity)]);
    EXPECT_EQ(wetted(typical(Matter::Stone), 0.0f), typical(Matter::Stone));
}

TEST(GenesisStructure, UnsupportedRaisedFlatFalls) {
    Nature n = meadow();
    Structures s;
    const auto el = s.place(n, piece(n, Matter::Wood, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    ASSERT_TRUE(el);
    const auto falls = s.settle(n, 0);
    ASSERT_EQ(falls.size(), 1u);
    EXPECT_EQ(falls[0].reason, FailReason::NoSupport);
    EXPECT_TRUE(s.elements().empty());
    EXPECT_FALSE(n.piece(falls[0].piece).placed);
}

TEST(GenesisStructure, FlatOnOnePostTipsUnlessTied) {
    Nature n = meadow();
    Structures s;
    const auto post = s.place(n, piece(n, Matter::Wood, v(5, 5)), v(5, 5), 0, Orientation::Upright, 0, 0);
    ASSERT_TRUE(s.place(n, piece(n, Matter::Leaves, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0));
    EXPECT_EQ(s.settle(n, 0).size(), 1u);  // the cover tips off

    const auto cover = s.place(n, piece(n, Matter::Leaves, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    ASSERT_TRUE(cover);
    ASSERT_TRUE(s.bind(n, *cover, *post, piece(n, Matter::Fiber, v(5, 5))));
    EXPECT_TRUE(s.settle(n, 0).empty());
    EXPECT_GT(s.shelter(n, v(5, 5)).rain, 0.5f);
}

TEST(GenesisStructure, StiffBeamBridgesTwoPostsButLeavesDoNot) {
    Nature n = meadow();
    Structures s;
    s.place(n, piece(n, Matter::Wood, v(4, 5)), v(4, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Wood, v(6, 5)), v(6, 5), 0, Orientation::Upright, 0, 0);
    const auto beam = s.place(n, piece(n, Matter::Wood, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    EXPECT_TRUE(s.settle(n, 0).empty());
    EXPECT_TRUE(s.find(*beam));

    Nature n2 = meadow();
    Structures s2;
    s2.place(n2, piece(n2, Matter::Wood, v(4, 5)), v(4, 5), 0, Orientation::Upright, 0, 0);
    s2.place(n2, piece(n2, Matter::Wood, v(6, 5)), v(6, 5), 0, Orientation::Upright, 0, 0);
    s2.place(n2, piece(n2, Matter::Leaves, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    const auto falls = s2.settle(n2, 0);
    ASSERT_EQ(falls.size(), 1u);
    EXPECT_EQ(falls[0].reason, FailReason::NoSupport);
}

TEST(GenesisStructure, WeakPostsBreakUnderAHeavySpan) {
    Nature n = meadow();
    Structures s;
    s.place(n, piece(n, Matter::Leaves, v(4, 5)), v(4, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Leaves, v(6, 5)), v(6, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Stone, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    const auto falls = s.settle(n, 0);
    ASSERT_FALSE(falls.empty());
    EXPECT_EQ(falls[0].reason, FailReason::Overload);
    EXPECT_GT(falls[0].load_kg, falls[0].capacity_kg);
    // One post breaks, the stone span left on a single post tips, the other post stands.
    ASSERT_EQ(s.elements().size(), 1u);
    EXPECT_EQ(s.elements()[0].orientation, Orientation::Upright);
}

TEST(GenesisStructure, WindTakesALightCoverAndATieHoldsIt) {
    Nature n = meadow();
    Structures s;
    s.place(n, piece(n, Matter::Wood, v(4, 5)), v(4, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Wood, v(6, 5)), v(6, 5), 0, Orientation::Upright, 0, 0);
    const auto beam = s.place(n, piece(n, Matter::Wood, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    const auto thatch = s.place(n, piece(n, Matter::Leaves, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    ASSERT_TRUE(s.settle(n, 0).empty());
    n.env().wind = 0.6f;
    auto falls = s.settle(n, 0);
    ASSERT_EQ(falls.size(), 1u);
    EXPECT_EQ(falls[0].element, *thatch);
    EXPECT_EQ(falls[0].reason, FailReason::Wind);

    n.env().wind = 0.0f;
    const auto thatch2 = s.place(n, piece(n, Matter::Leaves, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    ASSERT_TRUE(s.bind(n, *thatch2, *beam, piece(n, Matter::Fiber, v(5, 5))));
    n.env().wind = 0.6f;
    EXPECT_TRUE(s.settle(n, 0).empty());
}

TEST(GenesisStructure, ShelterComesFromWhatIsThere) {
    Nature n = meadow();
    Structures s;
    EXPECT_EQ(s.shelter(n, v(5, 5)).rain, 0.0f);
    s.place(n, piece(n, Matter::Wood, v(4, 5)), v(4, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Wood, v(6, 5)), v(6, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Wood, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    const float wood_only = s.shelter(n, v(5, 5)).rain;
    EXPECT_NEAR(wood_only, 1.0f - typical(Matter::Wood)[idx(Property::Permeability)], 1e-5f);
    s.place(n, piece(n, Matter::Stone, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    ASSERT_TRUE(s.settle(n, 0).empty());
    const CellShelter sh = s.shelter(n, v(5, 5));
    EXPECT_GT(sh.rain, wood_only);
    EXPECT_EQ(sh.covers, 2);
    EXPECT_EQ(sh.sides, 2);
    EXPECT_EQ(sh.cover_matter, Matter::Stone);
    EXPECT_EQ(s.capacity(n, v(5, 5)), 1);
}

TEST(GenesisStructure, RemovingAPostBringsDownWhatItHeld) {
    Nature n = meadow();
    Structures s;
    const auto post = s.place(n, piece(n, Matter::Wood, v(4, 5)), v(4, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Wood, v(6, 5)), v(6, 5), 0, Orientation::Upright, 0, 0);
    s.place(n, piece(n, Matter::Wood, v(5, 5)), v(5, 5), 1, Orientation::Flat, 0, 0);
    ASSERT_TRUE(s.settle(n, 0).empty());
    const auto out = s.remove(n, *post, 0);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[1].reason, FailReason::NoSupport);
}

TEST(GenesisMind, BeliefConvergesWithEvidenceAndKeepsAFloor) {
    Belief b;
    for (int i = 0; i < 40; ++i) update_belief(b, 0.8f, 0.01f, Provenance::Lived, static_cast<Tick>(i));
    EXPECT_NEAR(b.mean, 0.8f, 0.01f);
    EXPECT_GE(b.var, 0.0008f);
    EXPECT_EQ(b.n, 40);
    EXPECT_EQ(b.first, 0u);
    Belief told;
    const float drop_noisy = update_belief(told, 0.9f, 0.2f, Provenance::Told, 0);
    Belief lived;
    const float drop_clear = update_belief(lived, 0.9f, 0.01f, Provenance::Lived, 0);
    EXPECT_GT(drop_clear, drop_noisy);
    EXPECT_GT(lived.mean, told.mean);
}

TEST(GenesisMind, StabilityModelLearnsFromOutcomes) {
    StabilityModel m;
    StructFeatures floating{};
    floating[0] = 1.0f;
    floating[2] = 1.0f;
    StructFeatures post{};
    post[0] = 1.0f;
    post[1] = 1.0f;
    for (int i = 0; i < 200; ++i) {
        m.learn(floating, 0.0f, 1.0f, 0.3f);
        m.learn(post, 1.0f, 1.0f, 0.3f);
    }
    EXPECT_LT(m.predict(floating), 0.2f);
    EXPECT_GT(m.predict(post), 0.8f);
}

TEST(GenesisLab, SameSeedSameHistory) {
    Lab a, b, c;
    a.init(small(Arm::Learning), 5);
    b.init(small(Arm::Learning), 5);
    c.init(small(Arm::Learning), 6);
    a.run_days(2);
    b.run_days(2);
    c.run_days(2);
    EXPECT_EQ(a.state_hash(), b.state_hash());
    EXPECT_NE(a.state_hash(), c.state_hash());
}

TEST(GenesisLab, SavedLabContinuesExactly) {
    Lab a;
    a.init(small(Arm::Learning), 9);
    a.run_days(1);
    const auto saved = a.save();
    Lab b;
    b.load(nlohmann::json::parse(saved.dump()));
    EXPECT_EQ(a.state_hash(), b.state_hash());
    a.run_days(1);
    b.run_days(1);
    EXPECT_EQ(a.state_hash(), b.state_hash());
}

TEST(GenesisLab, VersionOneSaveLoadsWithNoPlantRememberedBare) {
    Lab a;
    a.init(small(Arm::Learning), 9);
    a.run_days(1);
    auto saved = a.save();
    saved["version"] = 1;
    for (auto& pj : saved["people"]) pj.erase("stripped");
    Lab b;
    b.load(saved);
    for (const Individual& p : b.people()) {
        ASSERT_EQ(p.stripped.size(), p.map.size());
        EXPECT_TRUE(std::all_of(p.stripped.begin(), p.stripped.end(), [](std::uint8_t s) { return s == 0; }));
    }
    EXPECT_TRUE(std::any_of(a.people()[0].stripped.begin(), a.people()[0].stripped.end(), [](std::uint8_t s) { return s != 0; }));
}

TEST(GenesisLab, FrozenMindsGatherEvidenceButDoNotLearn) {
    Lab lab;
    lab.init(small(Arm::Frozen), 3);
    lab.run_days(2);
    std::size_t evidence = 0;
    for (const Individual& p : lab.people()) {
        evidence += p.evidence.size();
        for (const auto& row : p.beliefs)
            for (const Belief& b : row) {
                EXPECT_EQ(b.n, 0);
                EXPECT_FLOAT_EQ(b.mean, 0.5f);
            }
        EXPECT_EQ(lab.brain().stats(p.id).updates, 0u);
    }
    EXPECT_GT(evidence, 0u);
}

TEST(GenesisLab, LearningMindsKnowMoreThanTheyStartedWith) {
    Lab lab;
    lab.init(small(Arm::Learning), 3);
    lab.run_days(3);
    int known = 0;
    for (const Individual& p : lab.people())
        for (const auto& row : p.beliefs)
            for (const Belief& b : row) known += b.n > 0;
    EXPECT_GT(known, 0);
    std::uint32_t updates = 0;
    for (const Individual& p : lab.people()) updates += lab.brain().stats(p.id).updates;
    EXPECT_GT(updates, 0u);
}

TEST(GenesisLab, ChangingOneMindLeavesTheOthersAlone) {
    Lab lab;
    lab.init(small(Arm::Learning, 4), 11);
    lab.run_days(1);
    std::vector<Individual> before(lab.people().begin(), lab.people().end());
    Belief& b = lab.people()[0].beliefs[idx(Matter::Stone)][idx(Property::Mass)];
    update_belief(b, 0.0f, 0.0001f, Provenance::Lived, 0);
    lab.people()[0].stability.learn(StructFeatures{1.0f}, 0.0f, 1.0f, 0.5f);
    EXPECT_NE(lab.people()[0].beliefs[idx(Matter::Stone)][idx(Property::Mass)].mean,
              before[0].beliefs[idx(Matter::Stone)][idx(Property::Mass)].mean);
    for (std::size_t i = 1; i < before.size(); ++i) {
        const Individual& p = lab.people()[i];
        for (std::size_t m = 0; m < kMatterCount; ++m)
            for (std::size_t q = 0; q < kPropertyCount; ++q) {
                EXPECT_EQ(p.beliefs[m][q].mean, before[i].beliefs[m][q].mean);
                EXPECT_EQ(p.beliefs[m][q].var, before[i].beliefs[m][q].var);
            }
        EXPECT_EQ(p.stability.w, before[i].stability.w);
    }
}

TEST(GenesisLab, PropertyDiscoveriesMatchTheEngineTruthAndTheirEvidence) {
    Lab lab;
    lab.init(small(Arm::Learning, 5), 2);
    lab.run_days(6);
    int checked = 0;
    for (const Discovery& d : lab.discoveries()) {
        if (d.kind != DiscoveryKind::Property && d.kind != DiscoveryKind::Misconception) continue;
        ++checked;
        const float truth = typical(d.matter)[idx(d.property)];
        EXPECT_EQ(d.truth, truth);
        EXPECT_EQ(d.kind == DiscoveryKind::Property, std::abs(d.believed - truth) < 0.15f);
        ASSERT_FALSE(d.evidence.empty());
        for (const Evidence& e : lab.people()[d.author].evidence)
            if (std::find(d.evidence.begin(), d.evidence.end(), e.id) != d.evidence.end()) {
                EXPECT_EQ(e.matter, d.matter);
                EXPECT_EQ(e.property, d.property);
            }
    }
    EXPECT_GT(checked, 0);
}

TEST(GenesisLab, CoverDiscoveryIsTheAuthorsOwnRoofOverThem) {
    Lab lab;
    lab.init(small(Arm::Recipe, 3), 4);
    std::size_t seen = 0;
    int covers = 0;
    for (int t = 0; t < 8 * 144; ++t) {
        lab.step();
        for (; seen < lab.discoveries().size(); ++seen) {
            const Discovery& d = lab.discoveries()[seen];
            if (d.kind != DiscoveryKind::Cover) continue;
            ++covers;
            const Individual& p = lab.people()[d.author];
            bool own = false;
            for (std::uint32_t id : d.elements)
                if (const Element* e = lab.structures().find(id)) {
                    EXPECT_EQ(e->cell, p.pos);
                    EXPECT_EQ(e->orientation, Orientation::Flat);
                    EXPECT_GE(e->z, 1);
                    own |= e->builder == p.id;
                }
            EXPECT_TRUE(own);
            EXPECT_GE(d.consequence, kShelteredRain);
        }
    }
    EXPECT_GT(covers, 0);
}

TEST(GenesisStructure, ATreeCanopyAloneCountsAsShelter) {
    Nature n = meadow();
    n.cells()[n.index(v(3, 3))].ground = Ground::Forest;
    Structures s;
    const CellShelter under = s.shelter(n, v(3, 3));
    EXPECT_TRUE(under.canopy);
    EXPECT_GE(under.rain, kShelteredRain);
    EXPECT_EQ(s.capacity(n, v(3, 3)), 1);
    EXPECT_EQ(s.shelter(n, v(5, 5)).rain, 0.0f);
}

TEST(GenesisLab, KnownRecipeBuildsARoofThatKeepsRainOffWithoutATree) {
    Lab lab;
    lab.init(small(Arm::Recipe, 2), 4);
    lab.run_days(6);
    int built = 0;
    for (const Individual& p : lab.people()) {
        if (p.home.x < 0) continue;
        bool own_roof = false;
        for (const Element& e : lab.structures().elements())
            own_roof |= e.cell == p.home && e.orientation == Orientation::Flat && e.z >= 1 && e.builder == p.id;
        Nature treeless = lab.nature();  // the same world with any tree over the home taken away
        treeless.cells()[treeless.index(p.home)].ground = Ground::Grass;
        const CellShelter s = lab.structures().shelter(treeless, p.home);
        if (own_roof && s.rain >= kShelteredRain) ++built;
    }
    EXPECT_GT(built, 0);
}

TEST(GenesisLab, APlantSeenStrippedIsNotSoughtAgainOnceOutOfSight) {
    LabConfig cfg = small(Arm::Frozen, 1);
    cfg.social = false;
    cfg.nature.climate.enabled = false;
    cfg.nature.regrow_per_hour = 0.0f;
    Lab lab;
    lab.init(cfg, 5);
    for (Cell& c : lab.nature().cells()) c = Cell{};
    const Vec2i home = v(5, 15), stripped = v(13, 15), full = v(18, 15);
    lab.nature().cell(stripped) = Cell{Ground::Bush, 0, 4};
    lab.nature().cell(full) = Cell{Ground::Bush, 4, 4};
    Individual& p = lab.people()[0];
    p.hands.clear();
    p.map[lab.nature().index(stripped)] = static_cast<std::uint8_t>(Ground::Bush);
    p.map[lab.nature().index(full)] = static_cast<std::uint8_t>(Ground::Bush);

    // Standing next to the bare bush the person sees it has nothing to take, then goes home, out of sight of it.
    p.pos = v(12, 15);
    lab.step();
    p.pos = home;
    p.hands.clear();
    ASSERT_GT(chebyshev(home, stripped), lab.config().perception);

    int to_stripped = 0, to_full = 0;
    for (int k = 0; k < 60; ++k) {
        p.body.hunger = 0.95f;
        const Intent in = lab.decide(p.id);
        if (in.act != Act::Separate || in.matter != Matter::Food) continue;
        to_stripped += in.cell == stripped;
        to_full += in.cell == full;
    }
    EXPECT_EQ(to_stripped, 0);
    EXPECT_GT(to_full, 0);
}
