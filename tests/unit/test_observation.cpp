#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <set>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

class ObservationTest : public ::testing::Test {
protected:
    void SetUp() override {
        SimulationOptions o;
        o.write_log = false;
        o.autosave = false;
        sim = std::make_unique<Simulation>(test::small_config(6), std::move(o));
        sim->initialize();
        s = &sim->state();
        for (AgentId a = 0; a < 6; ++a) s->pop.pos[a] = s->world.plaza();
        s->grid.rebuild(s->pop.pos, s->pop.alive);
        obs = observe(*s, 0, Trigger::Idle, {});
    }
    std::unique_ptr<Simulation> sim;
    WorldState* s = nullptr;
    AgentObservation obs;
};

bool schema_has_action(const nlohmann::ordered_json& schema, std::string_view name) {
    for (const auto& v : schema["anyOf"])
        if (v["properties"]["action"]["const"] == std::string(name)) return true;
    return false;
}

}  // namespace

TEST_F(ObservationTest, SeesOnlyAgentsWithinPerception) {
    s->pop.pos[5] = Vec2i{static_cast<std::int16_t>(s->world.plaza().x + kPerceptionRadius + 3), s->world.plaza().y};
    s->grid.rebuild(s->pop.pos, s->pop.alive);
    auto o = observe(*s, 0, Trigger::Idle, {});
    for (const auto& a : o.agents) EXPECT_NE(a.id, 5u);
    EXPECT_EQ(o.agents.size(), 4u);
}

TEST_F(ObservationTest, PromptStaysCompact) {
    auto p = render_prompt(obs);
    EXPECT_LT(p.size(), 2400u) << p;
    EXPECT_NE(p.find("Needs"), std::string::npos);
}

TEST_F(ObservationTest, PromptShowsOwnValuesAndOthersDistressOnlyWhenAsked) {
    obs.motives.fill(0.5f);
    obs.motives[static_cast<std::size_t>(Drive::Altruism)] = 0.9f;
    obs.motives[static_cast<std::size_t>(Drive::Knowledge)] = 0.7f;
    obs.motives[static_cast<std::size_t>(Drive::Wealth)] = 0.2f;
    ASSERT_FALSE(obs.agents.empty());
    obs.agents[0].looks_hungry = true;
    obs.prompt_inner = false;
    const auto plain = render_prompt(obs);
    EXPECT_EQ(plain.find("matters"), std::string::npos);
    EXPECT_EQ(plain.find("looks hungry"), std::string::npos);
    obs.prompt_inner = true;
    const auto inner = render_prompt(obs);
    EXPECT_NE(inner.find("What matters most to you: helping others, learning; least: owning things."), std::string::npos) << inner;
    EXPECT_NE(inner.find("looks hungry"), std::string::npos) << inner;
    EXPECT_LT(inner.size(), 2400u);
}

TEST_F(ObservationTest, ObservationCarriesThePromptSwitchesFromTheConfig) {
    s->cfg.cognition.prompt_inner = true;
    s->cfg.cognition.prompt_social_hints = true;
    const auto on = observe(*s, 0, Trigger::Idle, {});
    EXPECT_TRUE(on.prompt_inner);
    EXPECT_TRUE(on.prompt_social_hints);
    s->cfg.cognition.prompt_inner = false;
    s->cfg.cognition.prompt_social_hints = false;
    const auto off = observe(*s, 0, Trigger::Idle, {});
    EXPECT_FALSE(off.prompt_inner);
    EXPECT_FALSE(off.prompt_social_hints);
}

TEST_F(ObservationTest, SocialHintsSayWhatGivingAndAskingDoOnlyWhenAsked) {
    obs.inventory[idx(Resource::Wood)] = 5;
    obs.prompt_social_hints = false;
    const auto plain = render_prompt(obs);
    ASSERT_NE(plain.find("- give:"), std::string::npos) << plain;
    EXPECT_EQ(plain.find("trust you more"), std::string::npos);
    obs.prompt_social_hints = true;
    const auto hinted = render_prompt(obs);
    EXPECT_NE(hinted.find("they come to trust you more"), std::string::npos) << hinted;
    if (hinted.find("- ask_help:") != std::string::npos) EXPECT_NE(hinted.find("they decide"), std::string::npos);
}

TEST_F(ObservationTest, DecisionPromptsNeverMentionAnythingOutsideTheWorld) {
    std::string all = std::string(system_prompt()) + render_prompt(obs);
    std::ranges::transform(all, all.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (std::string_view w : {"simulat", "computer", "artificial", "virtual", "game", "program", "developer", "observer", "json"})
        EXPECT_EQ(all.find(w), std::string::npos) << w;
}

TEST_F(ObservationTest, FormatLineIsAControlThatOnlyAddsTheJsonRequest) {
    const std::string_view plain = system_prompt(), control = system_prompt(true);
    EXPECT_TRUE(control.starts_with(plain));
    EXPECT_EQ(control.substr(plain.size()), " Reply with a single JSON object.");
    EXPECT_TRUE(plain.ends_with("not orders."));
}

TEST_F(ObservationTest, SchemaOffersOnlyAffordableActions) {
    obs.inventory = {};
    auto schema = decision_schema(obs);
    EXPECT_FALSE(schema_has_action(schema, "eat"));
    EXPECT_FALSE(schema_has_action(schema, "build"));
    EXPECT_FALSE(schema_has_action(schema, "accept_trade"));
    EXPECT_TRUE(schema_has_action(schema, "talk"));
}

TEST_F(ObservationTest, SchemaPutsReasonLast) {
    auto schema = decision_schema(obs);
    for (const auto& v : schema["anyOf"]) {
        const auto& props = v["properties"];
        EXPECT_EQ(props.begin().key(), "action");
        std::string last;
        for (auto it = props.begin(); it != props.end(); ++it) last = it.key();
        EXPECT_EQ(last, "reason");
    }
}

TEST_F(ObservationTest, ParseMapsPlaceLabelToPosition) {
    ASSERT_FALSE(obs.places.empty());
    auto d = parse_decision(R"({"action":"move_to","place":"P1","reason":"go"})", obs);
    ASSERT_TRUE(d) << d.error();
    EXPECT_TRUE(d->has_place);
    EXPECT_EQ(d->place, obs.places[0].pos);
    EXPECT_EQ(d->source, DecisionSource::Llm);
}

TEST_F(ObservationTest, ParseRejectsInvalidJson) {
    EXPECT_FALSE(parse_decision("{\"action\": ", obs));
    EXPECT_FALSE(parse_decision("not json at all", obs));
    EXPECT_FALSE(parse_decision("[1,2]", obs));
}

TEST_F(ObservationTest, ParseRejectsUnknownAction) {
    EXPECT_FALSE(parse_decision(R"({"action":"teleport","reason":"x"})", obs));
    EXPECT_FALSE(parse_decision(R"({"action":"run_shell","reason":"rm -rf /"})", obs));
}

TEST_F(ObservationTest, ParseRejectsUnseenTarget) {
    auto d = parse_decision(R"({"action":"talk","target":999,"reason":"hi"})", obs);
    EXPECT_FALSE(d);
}

TEST_F(ObservationTest, ParseRejectsUnavailableAction) {
    obs.inventory = {};
    auto d = parse_decision(R"({"action":"eat","reason":"hungry"})", obs);
    ASSERT_FALSE(d);
    EXPECT_NE(d.error().find("not available"), std::string::npos);
}

TEST_F(ObservationTest, ParseIgnoresActorIdentityInOutput) {
    auto d = parse_decision(R"({"action":"rest","agent":3,"self":4,"reason":"tired"})", obs);
    ASSERT_TRUE(d);
    EXPECT_EQ(d->action, ActionType::Rest);
}

TEST_F(ObservationTest, ReasonIsSanitizedAndBounded) {
    std::string long_reason(500, 'x');
    auto d = parse_decision(std::string(R"({"action":"rest","reason":"a\nb\tc)") + long_reason + "\"}", obs);
    ASSERT_TRUE(d);
    EXPECT_LE(d->reason.size(), 120u);
    EXPECT_EQ(d->reason.find('\n'), std::string::npos);
}

TEST_F(ObservationTest, UtilityPolicyIsDeterministicForSameSeed) {
    Rng a(5, 1), b(5, 1);
    auto d1 = utility_decide(obs, a);
    auto d2 = utility_decide(obs, b);
    EXPECT_EQ(d1.action, d2.action);
    EXPECT_EQ(d1.target, d2.target);
}

TEST_F(ObservationTest, UtilityPolicyEatsWhenStarvingWithFood) {
    obs.needs.hunger = 95;
    obs.inventory[idx(Resource::Food)] = 3;
    Rng r(1);
    EXPECT_EQ(utility_decide(obs, r).action, ActionType::Eat);
}

TEST_F(ObservationTest, SoftmaxChoiceSpreadsOverOptionsAtTheGenomesTemperature) {
    UtilityChoiceConfig best{UtilitySampling::Best, 0.0f, 0.0f};
    UtilityChoiceConfig soft{UtilitySampling::Softmax, 0.0f, 0.0f};
    obs.exploration = 1e-4f;
    Rng r0(9);
    const auto greedy = utility_decide(obs, r0, best).action;
    for (std::uint64_t i = 0; i < 50; ++i) {
        Rng r(i);
        EXPECT_EQ(utility_decide(obs, r, soft).action, greedy);
    }
    obs.exploration = 0.3f;
    std::set<ActionType> seen;
    for (std::uint64_t i = 0; i < 200; ++i) {
        Rng r(i);
        seen.insert(utility_decide(obs, r, soft).action);
    }
    EXPECT_GT(seen.size(), 1u);
}

TEST_F(ObservationTest, InstinctsSampleWithoutAStrategyBonusByDefault) {
    const UtilityChoiceConfig d;
    EXPECT_EQ(d.sampling, UtilitySampling::Softmax);
    EXPECT_EQ(d.strategy_weight, 0.0f);
    obs.strategy[static_cast<std::size_t>(ActionType::Sleep)] = StrategyStat{9, 9, 1.0f};
    std::map<ActionType, int> with, without;
    for (std::uint64_t i = 0; i < 300; ++i) {
        Rng a(i), b(i);
        ++with[utility_decide(obs, a).action];
        obs.strategy[static_cast<std::size_t>(ActionType::Sleep)] = {};
        ++without[utility_decide(obs, b).action];
        obs.strategy[static_cast<std::size_t>(ActionType::Sleep)] = StrategyStat{9, 9, 1.0f};
    }
    EXPECT_EQ(with, without);
}

TEST_F(ObservationTest, StrategyWeightDecidesHowMuchPastPayoffCounts) {
    obs.needs = {};
    Rng r0(2);
    const UtilityChoiceConfig plain{UtilitySampling::Best, 0.0f, 0.0f};
    const auto usual = utility_decide(obs, r0, plain).action;
    const auto opts = instinct_options(obs);
    const auto other = std::find_if(opts.begin(), opts.end(), [&](const Option& o) { return o.decision.action != usual; });
    ASSERT_NE(other, opts.end());
    auto& st = obs.strategy[static_cast<std::size_t>(other->decision.action)];
    st.tries = 5;
    st.value = 1.0f;
    Rng r1(2), r2(2);
    EXPECT_EQ(utility_decide(obs, r1, plain).action, usual);
    EXPECT_EQ(utility_decide(obs, r2, UtilityChoiceConfig{UtilitySampling::Best, 100.0f, 0.0f}).action, other->decision.action);
}

TEST_F(ObservationTest, UtilityDecisionsAlwaysPassWorldValidation) {
    Rng r(3);
    for (AgentId a = 0; a < 6; ++a) {
        auto o = observe(*s, a, Trigger::Idle, {});
        for (int i = 0; i < 20; ++i) {
            auto d = utility_decide(o, r);
            auto v = validate(*s, a, d);
            EXPECT_TRUE(v.ok) << action_name(d.action) << ": " << v.why;
        }
    }
}

TEST_F(ObservationTest, HybridRoutesSocialEventsToDeliberation) {
    obs.trigger = Trigger::Proposal;
    EXPECT_TRUE(needs_deliberation(obs, obs.tick, 1000));
    obs.trigger = Trigger::Idle;
    EXPECT_FALSE(needs_deliberation(obs, obs.tick, 1000));
}

TEST_F(ObservationTest, PromptListsEveryAllowedActionForTheModel) {
    auto p = render_prompt(obs);
    for (auto act : affordances(obs)) EXPECT_NE(p.find(std::format("- {}:", action_name(act))), std::string::npos) << action_name(act);
}

TEST_F(ObservationTest, MoveToNeverOffersThePlaceTheAgentIsAt) {
    auto here = std::find_if(obs.places.begin(), obs.places.end(), [](const SeenPlace& p) { return p.distance == 0; });
    ASSERT_NE(here, obs.places.end()) << "agents start at the plaza, which they know";
    auto schema = decision_schema(obs);
    for (const auto& v : schema["anyOf"])
        if (v["properties"]["action"]["const"] == "move_to")
            for (const auto& label : v["properties"]["place"]["enum"]) EXPECT_NE(label.get<std::string>(), here->label);
    EXPECT_NE(render_prompt(obs).find("(you are here"), std::string::npos);
}

TEST(Observation, ModernBuildSchemaListsOpenableKinds) {
    const auto kinds_of = [](const AgentObservation& o) {
        std::vector<std::string> out;
        for (const auto& v : decision_schema(o)["anyOf"])
            if (v["properties"]["action"]["const"] == "build")
                for (const auto& k : v["properties"]["kind"]["enum"]) out.push_back(k.get<std::string>());
        return out;
    };
    const auto quiet = [] {
        SimulationOptions opts;
        opts.write_log = false;
        opts.autosave = false;
        return opts;
    };

    auto modern_cfg = test::small_config(10, 42);
    modern_cfg.world.scenario = "modern_village";
    Simulation modern(modern_cfg, quiet());
    modern.initialize();
    auto o = observe(modern.state(), 0, Trigger::Idle, {});
    ASSERT_TRUE(o.modern.on);
    o.modern.can_open = {true, false, false};
    o.modern.open_bill = {3000, 0, 0};
    o.modern.material_price = {11, 10, 3};
    o.modern.material_base = {8, 10, 3};
    const auto listed = kinds_of(o);
    EXPECT_NE(std::find(listed.begin(), listed.end(), "sawmill"), listed.end());
    EXPECT_NE(std::find(listed.begin(), listed.end(), "house"), listed.end());
    EXPECT_EQ(std::find(listed.begin(), listed.end(), "quarry"), listed.end());
    EXPECT_NE(render_prompt(o).find("sawmill"), std::string::npos);

    Simulation established(test::small_config(6), quiet());
    established.initialize();
    auto e = observe(established.state(), 0, Trigger::Idle, {});
    e.inventory[idx(Resource::Wood)] = 5;
    EXPECT_EQ(kinds_of(e), (std::vector<std::string>{"house", "storehouse", "well"}));
}
