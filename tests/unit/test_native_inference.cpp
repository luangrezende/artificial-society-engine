#include <gtest/gtest.h>

#include <cstdlib>
#include <future>
#include <string>
#include <vector>

#include "cognition/observation.hpp"
#include "inference/backend.hpp"
#include "inference/native_text.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;
using Json = nlohmann::ordered_json;

namespace {

AgentObservation crowd_observation(std::unique_ptr<Simulation>& sim) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    sim = std::make_unique<Simulation>(test::small_config(6), std::move(o));
    sim->initialize();
    auto& s = sim->state();
    for (AgentId a = 0; a < 6; ++a) s.pop.pos[a] = s.world.plaza();
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    return observe(s, 0, Trigger::Idle, {});
}

std::string env(const char* name) {
#ifdef _WIN32
    char* buf = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&buf, &len, name) == 0 && buf) {
        out = buf;
        std::free(buf);
    }
    return out;
#else
    const char* v = std::getenv(name);
    return v ? v : "";
#endif
}

}  // namespace

TEST(NativeGrammar, NullSchemaMeansNoGrammar) {
    auto g = json_schema_to_gbnf(Json());
    ASSERT_TRUE(g.has_value());
    EXPECT_TRUE(g->empty());
}

TEST(NativeGrammar, ObjectKeepsSchemaOrderAndQuotesValues) {
    Json s = {{"type", "object"},
              {"properties", {{"action", {{"const", "move_to"}}},
                              {"place", {{"type", "string"}, {"enum", {"well", "say \"hi\""}}}},
                              {"amount", {{"type", "integer"}, {"minimum", 1}, {"maximum", 3}}},
                              {"reason", {{"type", "string"}, {"maxLength", 80}}}}},
              {"required", {"action", "place", "amount", "reason"}}};
    auto g = json_schema_to_gbnf(s);
    ASSERT_TRUE(g.has_value()) << g.error();
    const auto action = g->find(R"("\"action\"")"), place = g->find(R"("\"place\"")"),
               amount = g->find(R"("\"amount\"")"), reason = g->find(R"("\"reason\"")");
    ASSERT_NE(action, std::string::npos);
    EXPECT_LT(action, place);
    EXPECT_LT(place, amount);
    EXPECT_LT(amount, reason);
    EXPECT_NE(g->find(R"("\"move_to\"")"), std::string::npos);
    EXPECT_NE(g->find(R"("\"say \\\"hi\\\"\"")"), std::string::npos);
    EXPECT_NE(g->find(R"(("1" | "2" | "3"))"), std::string::npos);
    EXPECT_NE(g->find("char{0,80}"), std::string::npos);
}

TEST(NativeGrammar, VariantWithAnEmptyEnumIsDropped) {
    Json ok = {{"type", "object"}, {"properties", {{"action", {{"const", "idle"}}}}}, {"required", {"action"}}};
    Json impossible = {{"type", "object"},
                       {"properties", {{"action", {{"const", "talk"}}}, {"target", {{"type", "integer"}, {"enum", Json::array()}}}}},
                       {"required", {"action", "target"}}};
    auto g = json_schema_to_gbnf(Json{{"anyOf", {ok, impossible}}});
    ASSERT_TRUE(g.has_value()) << g.error();
    EXPECT_NE(g->find("idle"), std::string::npos);
    EXPECT_EQ(g->find("talk"), std::string::npos);
    EXPECT_FALSE(json_schema_to_gbnf(Json{{"anyOf", {impossible}}}).has_value());
}

TEST(NativeGrammar, CoversEveryActionTheEngineOffers) {
    std::unique_ptr<Simulation> sim;
    const auto obs = crowd_observation(sim);
    const auto schema = decision_schema(obs);
    auto g = json_schema_to_gbnf(schema);
    ASSERT_TRUE(g.has_value()) << g.error();
    for (const auto& v : schema["anyOf"])
        EXPECT_NE(g->find("\\\"" + v["properties"]["action"]["const"].get<std::string>() + "\\\""), std::string::npos);
}

TEST(NativeGrammar, ArraysAndFreeStringsAreSupported) {
    Json s = {{"type", "object"},
              {"properties", {{"thought", {{"type", "string"}}}, {"cites", {{"type", "array"}, {"items", {{"type", "string"}}}}}}},
              {"required", {"thought", "cites"}}};
    auto g = json_schema_to_gbnf(s);
    ASSERT_TRUE(g.has_value()) << g.error();
    EXPECT_NE(g->find("\"[\" ws"), std::string::npos);
    EXPECT_NE(g->find("string ::="), std::string::npos);
}

// Same bytes llama-server's chat templates produce with thinking disabled (checked against /apply-template).
TEST(NativeChat, RendersQwenAndGemmaTurns) {
    EXPECT_EQ(render_chat(ChatFormat::ChatMlNoThink, "S", "U"),
              "<|im_start|>system\nS<|im_end|>\n<|im_start|>user\nU<|im_end|>\n<|im_start|>assistant\n<think>\n\n</think>\n\n");
    EXPECT_EQ(render_chat(ChatFormat::Gemma4, "S", "U"), "<|turn>system\nS<turn|>\n<|turn>user\nU<turn|>\n<|turn>model\n");
    EXPECT_EQ(detect_chat_format("{{ '<|im_start|>' + role }}").value(), ChatFormat::ChatMlNoThink);
    EXPECT_EQ(detect_chat_format("{{ '<|turn>' + role }}").value(), ChatFormat::Gemma4);
    EXPECT_FALSE(detect_chat_format("[INST]").has_value());
    EXPECT_FALSE(parse_chat_format("llama3").has_value());
}

TEST(NativeBackend, MissingLibrariesAreAHealthFailureNotACrash) {
    InferenceConfig c;
    c.backend = "native";
    c.model = "does-not-exist.gguf";
    c.native_lib_dir = (test::temp_dir("native-missing")).string();
    auto b = make_backend(c);
    std::string err;
    EXPECT_FALSE(b->health_check(err));
    EXPECT_FALSE(err.empty());
    CompletionRequest r;
    r.id = 3;
    auto out = b->complete(r);
    EXPECT_FALSE(out.ok);
    EXPECT_EQ(out.id, 3u);
}

TEST(NativeBackend, ConfigRoundTripsOnlyForNative) {
    auto c = test::small_config();
    EXPECT_FALSE(config_to_json(c)["cognition"]["inference"].contains("native_lib_dir"));
    c.cognition.inference.backend = "native";
    c.cognition.inference.native_grammar_top_k = false;
    c.cognition.inference.native_chat_format = "gemma4";
    auto back = config_from_json(config_to_json(c));
    EXPECT_EQ(back.cognition.inference.backend, "native");
    EXPECT_FALSE(back.cognition.inference.native_grammar_top_k);
    EXPECT_EQ(back.cognition.inference.native_chat_format, "gemma4");
    auto j = config_to_json(c);
    j["cognition"]["inference"]["backend"] = "vllm";
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
}

// Runs a real model only when ASE_NATIVE_TEST_MODEL points at a GGUF (and the DLLs are in third_party/llama.cpp).
TEST(NativeBackend, RealModelAnswersConcurrentDecisionsWithValidJson) {
    const std::string model = env("ASE_NATIVE_TEST_MODEL");
    if (model.empty()) GTEST_SKIP() << "set ASE_NATIVE_TEST_MODEL to a GGUF to run";
    InferenceConfig c;
    c.backend = "native";
    c.model = model;
    c.slots = 4;
    if (auto dir = env("ASE_NATIVE_LIB_DIR"); !dir.empty()) c.native_lib_dir = dir;
    auto b = std::shared_ptr<IInferenceBackend>(make_backend(c));
    std::string err;
    ASSERT_TRUE(b->health_check(err)) << err;

    std::unique_ptr<Simulation> sim;
    const auto obs = crowd_observation(sim);
    std::vector<std::future<CompletionResult>> futs;
    for (std::uint64_t i = 0; i < 8; ++i)
        futs.push_back(std::async(std::launch::async, [&, i] {
            CompletionRequest r;
            r.id = i;
            r.system = std::string(system_prompt());
            r.prompt = render_prompt(obs);
            r.schema = decision_schema(obs);
            return b->complete(r);
        }));
    for (auto& f : futs) {
        auto r = f.get();
        ASSERT_TRUE(r.ok) << r.error;
        EXPECT_GT(r.gen_tokens, 0);
        auto d = parse_decision(r.text, obs);
        EXPECT_TRUE(d.has_value()) << r.text;
    }

    CompletionRequest bad;
    bad.id = 99;
    bad.prompt = "x";
    bad.schema = Json{{"type", Json::array({"object"})}};
    auto refused = b->complete(bad);
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.error.starts_with("schema")) << refused.error;

    c.slots = 2;
    auto other = make_backend(c);
    ASSERT_TRUE(other->health_check(err)) << err;
    EXPECT_EQ(other->model_info()["sequences"], 2);
    EXPECT_EQ(b->model_info()["sequences"], 4);
}
