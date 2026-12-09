#include <gtest/gtest.h>

#include "modern/modern.hpp"
#include "simulation/demography.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

// No illness arrives or spreads on its own, so each test decides who is ill.
EngineConfig quiet_config() {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease_arrival = 0.0f;
    cfg.modern.disease_household = 0.0f;
    cfg.modern.disease_recovery = 0.0f;
    cfg.modern.conversion = 0.0f;
    cfg.modern.faith_switch = 0.0f;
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

std::pair<AgentId, AgentId> two_adults(const WorldState& s) {
    AgentId first = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult) {
            if (first == kNoAgent) first = a;
            else return {first, a};
        }
    return {kNoAgent, kNoAgent};
}

float& religiosity(Citizen& c) { return c.culture[static_cast<std::size_t>(CultureDim::Religiosity)]; }

void raise_with_religiosity(Citizen& c, float v) {
    religiosity(c) = v;
    c.core[static_cast<std::size_t>(CultureDim::Religiosity)] = v;
}

}  // namespace

TEST(HealthFaith, IllnessPassesFaceToFaceButNotByPhone) {
    auto cfg = quiet_config();
    cfg.modern.disease_contact = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [a, b] = two_adults(s);
    ASSERT_NE(b, kNoAgent);
    s.modern.people[a].sick_days = 2;

    modern_conversation(s, a, b, 1.0f, false);
    EXPECT_FALSE(s.modern.people[b].sick());
    modern_conversation(s, a, b, 1.0f, true);
    EXPECT_TRUE(s.modern.people[b].sick());
    EXPECT_EQ(s.modern.counters.illnesses, 1u);
}

TEST(HealthFaith, UntreatedIllnessCanKillAndIsCountedAsItsCause) {
    auto sim = make_sim(quiet_config());
    auto& s = sim->state();
    const AgentId a = two_adults(s).first;
    s.modern.people[a].sick_days = 1;
    s.pop.health[a] = 5.0f;
    modern_daily(s);
    EXPECT_FALSE(s.pop.alive[a]);
    EXPECT_EQ(s.modern.counters.illness_deaths, 1u);
    EXPECT_EQ(s.counters.deaths, 1u);
}

TEST(HealthFaith, RecoveryLeavesImmunityAgainstTheNextContact) {
    auto cfg = quiet_config();
    cfg.modern.disease_recovery = 1.0f;
    cfg.modern.disease_contact = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [a, b] = two_adults(s);
    s.modern.people[b].sick_days = 3;
    s.pop.health[b] = 100.0f;
    modern_daily(s);
    ASSERT_FALSE(s.modern.people[b].sick());
    EXPECT_EQ(s.modern.people[b].immune_days, cfg.modern.disease_immunity_days);
    EXPECT_EQ(s.modern.counters.recoveries, 1u);

    s.modern.people[a].sick_days = 2;
    modern_conversation(s, a, b, 1.0f, true);
    EXPECT_FALSE(s.modern.people[b].sick());
}

TEST(HealthFaith, IllnessThatArrivesFromOutsideStaysOffWhenDiseaseIsOff) {
    auto cfg = quiet_config();
    cfg.modern.disease_arrival = 1.0f;
    auto on = make_sim(cfg);
    modern_daily(on->state());
    EXPECT_EQ(on->state().modern.counters.illnesses, 1u);

    cfg.modern.disease = false;
    auto off = make_sim(cfg);
    modern_daily(off->state());
    EXPECT_EQ(off->state().modern.counters.illnesses, 0u);
}

TEST(HealthFaith, FoundersWhoCareAboutReligionBelongToOneAndTheOthersDoNot) {
    auto sim = make_sim(quiet_config());
    const auto& s = sim->state();
    int with = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto& c = s.modern.people[a];
        const float r = c.culture[static_cast<std::size_t>(CultureDim::Religiosity)];
        if (r < 0.35f) EXPECT_EQ(c.faith, Faith::None) << a;
        else EXPECT_NE(c.faith, Faith::None) << a;
        with += c.faith != Faith::None;
    }
    EXPECT_GT(with, 0);
}

TEST(HealthFaith, TalkCanBringSomeoneIntoTheSpeakersReligion) {
    auto cfg = quiet_config();
    cfg.modern.conversion = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [a, b] = two_adults(s);
    auto& speaker = s.modern.people[a];
    auto& listener = s.modern.people[b];
    speaker.faith = Faith::Evangelical;
    religiosity(speaker) = 1.0f;
    listener.faith = Faith::None;
    listener.culture[static_cast<std::size_t>(CultureDim::Tradition)] = 0.0f;
    modern_conversation(s, a, b, 2.0f, false);
    EXPECT_EQ(listener.faith, Faith::Evangelical);
    EXPECT_EQ(s.modern.counters.conversions, 1u);
}

TEST(HealthFaith, ChildrenAreRaisedInTheirParentsReligionWhenTheyInheritTheCare) {
    auto sim = make_sim(quiet_config());
    auto& s = sim->state();
    const auto [mother, father] = two_adults(s);
    auto& m = s.modern.people;
    raise_with_religiosity(m[mother], 1.0f);
    raise_with_religiosity(m[father], 1.0f);
    m[mother].faith = Faith::Spiritist;
    m[father].faith = Faith::Evangelical;
    EXPECT_EQ(s.modern.people[give_birth(s, mother, father)].faith, Faith::Spiritist);

    s.modern.people[mother].faith = Faith::None;
    EXPECT_EQ(s.modern.people[give_birth(s, mother, father)].faith, Faith::Evangelical);

    raise_with_religiosity(s.modern.people[mother], 0.0f);
    raise_with_religiosity(s.modern.people[father], 0.0f);
    EXPECT_EQ(s.modern.people[give_birth(s, mother, father)].faith, Faith::None);
}

TEST(HealthFaith, PeopleWhoStopCaringLeaveTheirReligion) {
    auto sim = make_sim(quiet_config());
    auto& s = sim->state();
    const AgentId a = two_adults(s).first;
    s.modern.people[a].faith = Faith::Catholic;
    religiosity(s.modern.people[a]) = 0.1f;
    modern_daily(s);
    EXPECT_EQ(s.modern.people[a].faith, Faith::None);
    EXPECT_EQ(s.modern.counters.faith_lost, 1u);
}

TEST(HealthFaith, SnapshotKeepsIllnessImmunityAndReligion) {
    auto sim = make_sim(quiet_config());
    auto& m = sim->state().modern;
    m.people[1].sick_days = 4;
    m.people[2].immune_days = 9;
    m.people[3].faith = Faith::Spiritist;
    m.day_cases = 2;
    ModernSystem back;
    modern_from_blob(modern_to_blob(m), back);
    EXPECT_EQ(back.people[1].sick_days, 4);
    EXPECT_EQ(back.people[2].immune_days, 9);
    EXPECT_EQ(back.people[3].faith, Faith::Spiritist);
    EXPECT_EQ(back.day_cases, 2);
    EXPECT_EQ(modern_hash(back), modern_hash(m));
    m.people[3].faith = Faith::Catholic;
    EXPECT_NE(modern_hash(back), modern_hash(m));
}

TEST(HealthFaith, PanoramaReadsTheEpidemicAndTheMainReligion) {
    auto sim = make_sim(quiet_config());
    auto& s = sim->state();
    int ill = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = s.modern.people[a];
        c.faith = a < 7 ? Faith::Catholic : Faith::None;
        if (ill < 4) {
            c.sick_days = 1;
            ++ill;
        }
    }
    const auto p = sim->society().panorama;
    EXPECT_TRUE(p.disease);
    EXPECT_EQ(p.sick, 4u);
    EXPECT_EQ(p.spreading, view::Spreading::Epidemic);
    EXPECT_EQ(p.main_faith, "catholic");
    EXPECT_EQ(p.main_faith_count, 7u);
    EXPECT_EQ(p.main_faith_share, view::Share::Majority);
    ASSERT_FALSE(p.faiths.empty());
    EXPECT_EQ(p.faiths.back().name, "none");
}

TEST(HealthFaith, PanoramaLeavesOutNoReligionWhenEveryoneHasOne) {
    auto sim = make_sim(quiet_config());
    auto& s = sim->state();
    for (AgentId a = 0; a < s.pop.size(); ++a) s.modern.people[a].faith = Faith::Catholic;
    const auto p = sim->society().panorama;
    ASSERT_EQ(p.faiths.size(), 1u);
    EXPECT_EQ(p.faiths.front().name, "catholic");
}

TEST(HealthFaith, SomeoneWhoCaresAboutReligionCanChangeItUnderOutsideInfluence) {
    auto cfg = quiet_config();
    cfg.modern.faith_switch = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        religiosity(s.modern.people[a]) = 0.0f;
        s.modern.people[a].faith = Faith::None;
    }
    const AgentId a = two_adults(s).first;
    auto& c = s.modern.people[a];
    c.faith = Faith::Catholic;
    religiosity(c) = 1.0f;
    c.culture[static_cast<std::size_t>(CultureDim::Tradition)] = 0.0f;
    modern_daily(s);
    EXPECT_NE(c.faith, Faith::Catholic);
    EXPECT_EQ(s.modern.counters.conversions + s.modern.counters.faith_lost, 1u);
}

TEST(HealthFaith, OutsideInfluenceLeadsSomeOutOfReligionAtTheCensusShare) {
    auto cfg = quiet_config();
    cfg.modern.faith_switch = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [a, b] = two_adults(s);
    int left = 0, changed = 0;
    for (int day = 0; day < 400; ++day) {
        for (AgentId x = 0; x < s.pop.size(); ++x) {
            auto& c = s.modern.people[x];
            const bool tracked = x == a || x == b;
            c.faith = tracked ? Faith::Catholic : Faith::None;
            religiosity(c) = tracked ? 1.0f : 0.0f;
            c.culture[static_cast<std::size_t>(CultureDim::Tradition)] = 0.0f;
            c.core = c.culture;
        }
        s.world.clock.tick += kTicksPerDay;
        modern_daily(s);
        for (AgentId x : {a, b}) {
            changed += s.modern.people[x].faith != Faith::Catholic;
            left += s.modern.people[x].faith == Faith::None;
        }
    }
    ASSERT_GT(changed, 700);
    EXPECT_NEAR(static_cast<double>(left) / changed, 0.093 / 0.39, 0.05);
}

TEST(HealthFaith, FullyTraditionalPeopleKeepTheirReligion) {
    auto cfg = quiet_config();
    cfg.modern.faith_switch = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = s.modern.people[a];
        c.faith = Faith::Spiritist;
        religiosity(c) = 1.0f;
        c.culture[static_cast<std::size_t>(CultureDim::Tradition)] = 1.0f;
    }
    modern_daily(s);
    EXPECT_EQ(s.modern.counters.conversions, 0u);
}

TEST(HealthFaith, AdultsDriftBackTowardTheValuesTheyGrewUpWith) {
    auto cfg = quiet_config();
    cfg.modern.culture_anchor = 0.5f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    auto& c = s.modern.people[two_adults(s).first];
    c.core[static_cast<std::size_t>(CultureDim::Religiosity)] = 0.2f;
    religiosity(c) = 0.8f;
    modern_daily(s);
    EXPECT_NEAR(religiosity(c), 0.5f, 1e-5f);
}

TEST(HealthFaith, ChildrenInheritTheirParentsFamilyValuesNotWhatTheVillageTaughtThem) {
    auto sim = make_sim(quiet_config());
    auto& s = sim->state();
    const auto [mother, father] = two_adults(s);
    for (AgentId p : {mother, father}) {
        auto& c = s.modern.people[p];
        c.core.fill(0.1f);
        c.culture.fill(0.9f);
    }
    const AgentId child = give_birth(s, mother, father);
    const auto& c = s.modern.people[child];
    for (std::size_t d = 0; d < kCultureDims; ++d) {
        EXPECT_LT(c.core[d], 0.5f) << d;
        EXPECT_FLOAT_EQ(c.culture[d], c.core[d]) << d;
    }
}

TEST(HealthFaith, SnapshotAndHashKeepFormativeValues) {
    auto sim = make_sim(quiet_config());
    auto& m = sim->state().modern;
    m.people[2].core[0] = 0.123f;
    ModernSystem back;
    modern_from_blob(modern_to_blob(m), back);
    EXPECT_FLOAT_EQ(back.people[2].core[0], 0.123f);
    EXPECT_EQ(modern_hash(back), modern_hash(m));
    m.people[2].core[0] = 0.5f;
    EXPECT_NE(modern_hash(back), modern_hash(m));
}

TEST(HealthFaith, BabiesDoNotTakeUpAReligionFromOutside) {
    auto cfg = quiet_config();
    cfg.modern.faith_switch = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto [mother, father] = two_adults(s);
    const AgentId baby = give_birth(s, mother, father);
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = s.modern.people[a];
        c.faith = Faith::Catholic;
        religiosity(c) = 1.0f;
        c.culture[static_cast<std::size_t>(CultureDim::Tradition)] = a == baby ? 0.0f : 1.0f;
    }
    modern_daily(s);
    EXPECT_EQ(s.modern.people[baby].faith, Faith::Catholic);
}
