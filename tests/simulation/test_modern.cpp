#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "psyche/psyche.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"
#include "../../apps/common/texts_pt.hpp"

using namespace ase;

namespace {

EngineConfig modern_config(int population = 10, std::uint64_t seed = 42) {
    auto cfg = test::small_config(population, seed);
    cfg.world.scenario = "modern_village";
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

AgentId first_with(const WorldState& s, Occupation job) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.modern.people[a].job == job) return a;
    return kNoAgent;
}

}  // namespace

TEST(Modern, VillageStartsWithTenPeopleFiveHomesAndItsServices) {
    auto sim = make_sim(modern_config());
    const auto& s = sim->state();
    ASSERT_TRUE(s.modern.active());
    EXPECT_EQ(s.pop.size(), 10u);
    std::set<BuildingId> homes(s.pop.home.begin(), s.pop.home.end());
    EXPECT_EQ(homes.size(), 5u);
    EXPECT_EQ(homes.count(kNoBuilding), 0u);
    for (BuildingId id : {s.modern.market_id, s.modern.town_hall, s.modern.clinic, s.modern.school, s.modern.church})
        EXPECT_NE(id, kNoBuilding);
    std::set<Occupation> jobs;
    for (const auto& c : s.modern.people) jobs.insert(c.job);
    for (Occupation j : {Occupation::Shopkeeper, Occupation::Doctor, Occupation::Teacher}) EXPECT_TRUE(jobs.count(j)) << occupation_name(j);
    EXPECT_EQ(s.modern.town.mayor, kNoAgent);  // the first mayor comes out of an election
    EXPECT_GT(s.modern.town.election_day, 0);
    int couples = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) couples += s.pop.partner[a] != kNoAgent && s.pop.partner[a] > a;
    EXPECT_EQ(couples, 3);
}

TEST(Modern, OtherScenariosAllocateNothing) {
    auto sim = make_sim(test::small_config(10));
    EXPECT_FALSE(sim->state().modern.active());
    EXPECT_TRUE(sim->state().modern.people.empty());
    for (AgentId a = 0; a < sim->state().pop.size(); ++a) {
        const auto o = observe(sim->state(), a, Trigger::Idle, ObservationLimits{});
        for (ActionType t : affordances(o)) EXPECT_FALSE(modern_action(t)) << action_name(t);
    }
}

TEST(Modern, MoneyAndResourcesAreConservedAndPeopleWork) {
    auto sim = make_sim(modern_config());
    sim->run_ticks(10 * kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_GT(s.modern.counters.shifts, 0u);
    EXPECT_GT(s.modern.counters.purchases, 0u);
    EXPECT_GE(s.modern.town.elections.size(), 1u);
}

TEST(Modern, SameSeedSameHistory) {
    auto a = make_sim(modern_config(10, 5));
    auto b = make_sim(modern_config(10, 5));
    a->run_ticks(3 * kTicksPerDay + 11);
    b->run_ticks(3 * kTicksPerDay + 11);
    EXPECT_EQ(state_hash(a->state()), state_hash(b->state()));
}

TEST(Modern, SnapshotRoundTripKeepsTheModernWorld) {
    auto sim = make_sim(modern_config(10, 3));
    sim->run_ticks(2 * kTicksPerDay + 40);
    const auto path = test::temp_dir("modern-snap") / "s.snap";
    const auto before = state_hash(sim->state());
    sim->save(path);
    auto other = make_sim(test::small_config(3, 99));
    other->load(path);
    EXPECT_EQ(state_hash(other->state()), before);
    EXPECT_TRUE(other->state().modern.active());
    EXPECT_EQ(other->state().modern.town.treasury, sim->state().modern.town.treasury);
    sim->run_ticks(kTicksPerDay);
    other->run_ticks(kTicksPerDay);
    EXPECT_EQ(state_hash(other->state()), state_hash(sim->state()));
}

TEST(Modern, ElectionGoesToTheMostVotedLivingCandidate) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    auto& t = s.modern.town;
    t.candidates = {2, 4, 6};
    t.tally = {1, 3, 2};
    s.world.clock.tick = static_cast<Tick>(t.election_day + 1) * kTicksPerDay;
    const int day = t.election_day;
    modern_daily(s);
    EXPECT_EQ(t.mayor, 4u);
    ASSERT_FALSE(t.elections.empty());
    EXPECT_EQ(t.elections.back().day, day);
    EXPECT_EQ(t.elections.back().turnout, 6);
    EXPECT_TRUE(t.candidates.empty());
    EXPECT_GT(t.election_day, day);
}

TEST(Modern, LawChangesOnlyWithAMajority) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    auto& t = s.modern.town;
    const int tax = t.tax_pct;
    t.proposal = LawProposal{true, LawKind::TaxRate, tax + 5, 0, 0, 0, 1, 2};
    s.world.clock.tick = kTicksPerDay;
    modern_daily(s);
    EXPECT_EQ(t.tax_pct, tax);
    EXPECT_FALSE(t.proposal.open);
    t.proposal = LawProposal{true, LawKind::Benefit, 30, 0, 1, 1, 4, 1};
    s.world.clock.tick = 2 * kTicksPerDay;
    modern_daily(s);
    EXPECT_EQ(t.benefit, 30);
    ASSERT_EQ(t.laws.size(), 2u);
    EXPECT_FALSE(t.laws[0].passed);
    EXPECT_TRUE(t.laws[1].passed);
}

TEST(Modern, OnlyTheMayorProposesAndCallsNeedPhonesOnBothEnds) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    Decision law;
    law.action = ActionType::ProposeLaw;
    law.law = static_cast<std::uint8_t>(LawKind::TaxRate);
    law.law_value = 20;
    EXPECT_FALSE(validate(s, 0, law).ok);
    s.modern.town.mayor = 0;
    EXPECT_TRUE(validate(s, 0, law).ok) << validate(s, 0, law).why;

    AgentId caller = kNoAgent, callee = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && callee == kNoAgent; ++a)
        for (const auto& r : s.social.of(a))
            if (modern_has(s, a, Item::Phone) && modern_has(s, r.other, Item::Phone)) { caller = a; callee = r.other; break; }
    ASSERT_NE(callee, kNoAgent);
    Decision call;
    call.action = ActionType::Call;
    call.target = callee;
    EXPECT_TRUE(validate(s, caller, call).ok) << validate(s, caller, call).why;
    s.modern.people[callee].devices = 0;
    EXPECT_FALSE(validate(s, caller, call).ok);
}

TEST(Modern, AParentPaysForAChildAtTheMarket) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    AgentId child = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.stage(a) == LifeStage::Child && s.pop.mother[a] != kNoAgent) child = a;
    ASSERT_NE(child, kNoAgent);
    // The paying parent must not be the shopkeeper, who would get the money straight back.
    const bool mother_runs_shop = s.modern.people[s.pop.mother[child]].job == Occupation::Shopkeeper;
    const AgentId mother = mother_runs_shop ? s.pop.father[child] : s.pop.mother[child];
    const AgentId other = mother_runs_shop ? s.pop.mother[child] : s.pop.father[child];
    ASSERT_NE(mother, kNoAgent);
    s.modern.people[child].money = 0;
    s.modern.people[mother].money = 1000;
    if (other != kNoAgent) s.modern.people[other].money = 0;
    Decision buy;
    buy.action = ActionType::Buy;
    buy.resource = Resource::Food;
    buy.amount = 2;
    ASSERT_TRUE(validate(s, child, buy).ok) << validate(s, child, buy).why;
    const std::int64_t total = modern_money_total(s);
    s.pop.pos[child] = s.world.building(s.modern.market_id)->pos;
    begin_action(s, child, buy);
    std::string why;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == child) why = e.note;
    };
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 3 && s.pop.action[child].type == ActionType::Buy; ++i) tick_actions(s, ready);
    SCOPED_TRACE(why);
    EXPECT_LT(s.modern.people[mother].money, 1000) << (s.pop.traces[child].empty() ? "" : s.pop.traces[child].back().outcome)
                                                   << " action " << action_name(s.pop.action[child].type);
    EXPECT_EQ(s.modern.people[child].money, 0);
    EXPECT_EQ(modern_money_total(s), total);
}

TEST(Modern, PromptShowsTheModernWorldWithoutOutOfWorldWords) {
    auto sim = make_sim(modern_config());
    sim->run_ticks(8 * kTicksPerHour);
    const auto& s = sim->state();
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto o = observe(s, a, Trigger::Idle, ObservationLimits{});
        const auto prompt = render_prompt(o);
        EXPECT_NE(prompt.find("Money: R$"), std::string::npos);
        EXPECT_NE(prompt.find("Services:"), std::string::npos);
        EXPECT_TRUE(contamination_terms(prompt, true).empty()) << prompt;
        const auto schema = decision_schema(o);
        EXPECT_EQ(schema["anyOf"].size() >= affordances(o).size(), true);
    }
}

TEST(Modern, EverydayTechnologyIsNotContaminationOnlyInTheModernWorld) {
    EXPECT_TRUE(contamination_terms("I left my computer and phone at home and played a game.", true).empty());
    EXPECT_FALSE(contamination_terms("I left my computer at home.", false).empty());
    EXPECT_FALSE(contamination_terms("Maybe we live inside a simulation.", true).empty());
    EXPECT_FALSE(contamination_terms("Is the mayor an AI?", true).empty());
}

TEST(Modern, ParsedDecisionsReachEveryModernAction) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.modern.town.mayor = 0;
    auto o = observe(s, 0, Trigger::Idle, ObservationLimits{});
    auto law = parse_decision(R"({"action":"propose_law","law":"benefit","value":25,"reason":"help"})", o);
    ASSERT_TRUE(law.has_value()) << law.error();
    EXPECT_EQ(law->law, static_cast<std::uint8_t>(LawKind::Benefit));
    EXPECT_EQ(law->law_value, 25);
    auto buy = parse_decision(R"({"action":"buy","item":"car","reason":"x"})", o);
    const auto allowed = affordances(o);
    if (std::ranges::find(allowed, ActionType::Buy) != allowed.end()) {
        ASSERT_TRUE(buy.has_value()) << buy.error();
        EXPECT_EQ(buy->item, static_cast<std::uint8_t>(Item::Car));
    }
}

TEST(Modern, UnemployedAdultTakesTheVacancyByWorking) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(shop, kNoAgent);
    s.modern.people[shop].job = Occupation::None;  // the market has nobody now
    s.world.clock.tick = 9 * kTicksPerHour;
    Decision work;
    work.action = ActionType::Work;
    ASSERT_TRUE(validate(s, shop, work).ok) << validate(s, shop, work).why;
    begin_action(s, shop, work);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 80 && s.pop.action[shop].type == ActionType::Work; ++i) tick_actions(s, ready);
    EXPECT_EQ(s.modern.people[shop].job, Occupation::Shopkeeper);
    EXPECT_EQ(s.modern.people[shop].shifts_today, 1);
}

TEST(Modern, ObservatoryShowsTheTownAndEachCitizenOnlyInTheModernWorld) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    auto& t = s.modern.town;
    t.candidates = {2, 4};
    t.tally = {1, 3};
    s.world.clock.tick = static_cast<Tick>(t.election_day + 1) * kTicksPerDay;
    modern_daily(s);

    const auto town = sim->society().town;
    ASSERT_TRUE(town.on);
    EXPECT_EQ(town.mayor, 4);
    ASSERT_EQ(town.elections.size(), 1u);
    EXPECT_EQ(town.elections[0].winner, 4);
    EXPECT_EQ(town.money_total, modern_money_total(s));
    EXPECT_TRUE(town.money_ok);
    float people = 0;
    for (const auto& j : town.jobs) people += j.value;
    EXPECT_EQ(people, static_cast<float>(sim->society().alive));
    EXPECT_FALSE(town.history.empty());

    const auto mayor = sim->agent_detail(4).citizen;
    ASSERT_TRUE(mayor.on);
    EXPECT_TRUE(mayor.mayor);
    EXPECT_EQ(mayor.money, s.modern.people[4].money);
    EXPECT_EQ(mayor.job, occupation_name(s.modern.people[4].job));
    EXPECT_EQ(mayor.culture.size(), kCultureDims);
    EXPECT_NE(sim->economy_text().find("Modern village"), std::string::npos);

    auto old = make_sim(test::small_config(10));
    EXPECT_FALSE(old->society().town.on);
    EXPECT_FALSE(old->agent_detail(0).citizen.on);
    EXPECT_EQ(old->economy_text().find("Modern village"), std::string::npos);
}

TEST(Modern, GroupNamesShowInPortugueseByPurposeAndFounder) {
    EXPECT_EQ(ase::pt::group_name("Bruna Miranda's mutual_aid group"), "Ajuda mútua de Bruna Miranda");
    EXPECT_EQ(ase::pt::group_name("Ana's farming group"), "Lavoura de Ana");
    EXPECT_EQ(ase::pt::group_name("Ana's unknown group"), "Ana's unknown group");
    EXPECT_EQ(ase::pt::group_name("Clube"), "Clube");
}

TEST(Modern, AFarmerWhoseFieldsGaveNothingIsUnemployedAgainAndGetsTheBenefit) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    AgentId farmer = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult && s.pop.age_years[a] < 60.0f &&
            s.modern.people[a].job != Occupation::Shopkeeper) farmer = a;
    ASSERT_NE(farmer, kNoAgent);
    auto& c = s.modern.people[farmer];
    c.job = Occupation::Farmer;
    c.devices = 0;
    s.modern.town.benefit = 50;
    s.world.clock.tick = 9 * kTicksPerHour;
    Decision work;
    work.action = ActionType::Work;
    ASSERT_TRUE(validate(s, farmer, work).ok) << validate(s, farmer, work).why;
    begin_action(s, farmer, work);
    for (int y = 0; y < s.world.height(); ++y)
        for (int x = 0; x < s.world.width(); ++x) {
            Tile& t = s.world.at(Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)});
            if (t.terrain == Terrain::Field) t.amount = 0;
        }
    std::string left;
    s.on_event = [&](const SimEvent& e) {
        if (e.a == farmer && e.kind == EventKind::JobChanged) left = e.note;
    };
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 120 && s.pop.action[farmer].type == ActionType::Work; ++i) tick_actions(s, ready);
    EXPECT_EQ(c.job, Occupation::None);
    EXPECT_EQ(left, "left: the fields gave nothing");

    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (a != farmer && s.modern.people[a].job == Occupation::None) s.modern.people[a].job = Occupation::Remote;
    const std::int64_t before = s.modern.counters.benefits;
    modern_daily(s);
    EXPECT_EQ(s.modern.counters.benefits - before, 50);
}

TEST(Modern, TheVillageDoctorCannotGoToTheClinicToSeeThemself) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId doctor = first_with(s, Occupation::Doctor);
    ASSERT_NE(doctor, kNoAgent);
    Decision visit;
    visit.action = ActionType::SeeDoctor;
    EXPECT_FALSE(validate(s, doctor, visit).ok);
    s.pop.health[doctor] = 40.0f;
    const auto offered = affordances(observe(s, doctor, Trigger::Idle, ObservationLimits{}));
    EXPECT_EQ(std::count(offered.begin(), offered.end(), ActionType::SeeDoctor), 0);
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (a != doctor && s.pop.alive[a]) {
            EXPECT_TRUE(validate(s, a, visit).ok) << validate(s, a, visit).why;
            break;
        }
}
