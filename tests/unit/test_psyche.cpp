#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <random>
#include <regex>

#include <thread>

#include "ase/host.hpp"
#include "cognition/cognition.hpp"
#include "cognition/utility_policy.hpp"
#include "core/config.hpp"
#include "inference/backend.hpp"
#include "inference/recorded_backend.hpp"
#include "persistence/event_log.hpp"
#include "persistence/snapshot.hpp"
#include "psyche/psyche.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

std::unique_ptr<Simulation> make_sim(EngineConfig cfg, std::shared_ptr<IInferenceBackend> backend = nullptr) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    o.backend = std::move(backend);
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

EngineConfig psyche_config(int population = 10, std::uint64_t seed = 11) {
    auto cfg = test::small_config(population, seed);
    cfg.brain.enabled = true;
    cfg.psyche.enabled = true;
    return cfg;
}

ContextVector ctx(bool night) {
    ContextVector x{};
    x[0] = 1.0f;
    x[1] = night ? 1.0f : 0.0f;
    return x;
}

// Answers reflections with a fixed text and cites the first memory id it finds in the prompt (or a made-up one).
class ScriptedReflection final : public IInferenceBackend {
public:
    ScriptedReflection(std::string question, bool cite_real) : question_(std::move(question)), cite_real_(cite_real) {}
    CompletionResult complete(const CompletionRequest& req) override {
        prompts.push_back(req.system + "\n" + req.prompt);
        std::smatch m;
        std::string cite = "E999999";
        if (cite_real_ && std::regex_search(req.prompt, m, std::regex("E[0-9]+"))) cite = m.str();
        nlohmann::json j = {{"thought", "I keep thinking about what happened (" + cite + ")."}, {"cites", {cite}}, {"question", question_},
                            {"hypothesis", ""}, {"goal", "explore"}};
        CompletionResult r;
        r.id = req.id;
        r.ok = true;
        r.text = j.dump();
        return r;
    }
    bool health_check(std::string&) override { return true; }
    std::string describe() const override { return "scripted-reflection"; }
    std::vector<std::string> prompts;

private:
    std::string question_;
    bool cite_real_;
};

// Like a language model, never answers the same way twice across runs: a different salt gives different reflections,
// goals and questions for the same prompts.
class DriftingReflection final : public IInferenceBackend {
public:
    explicit DriftingReflection(std::uint64_t salt) : rng_(static_cast<std::mt19937::result_type>(salt)) {}
    CompletionResult complete(const CompletionRequest& req) override {
        static constexpr const char* goals[] = {"explore", "master", "bond", "none"};
        std::smatch m;
        std::string cite = "E999999";
        if (std::regex_search(req.prompt, m, std::regex("E[0-9]+"))) cite = m.str();
        const auto n = rng_() % 4;
        nlohmann::json j = {{"thought", std::format("Something stays with me ({}).", cite)},
                            {"cites", {cite}},
                            {"question", n % 2 ? std::format("What happens if I wait {} days?", rng_() % 1000) : ""},
                            {"hypothesis", n > 1 ? "Things go better when someone is near." : ""},
                            {"goal", goals[n]}};
        CompletionResult r;
        r.id = req.id;
        r.ok = n != 3 || rng_() % 2 == 0;
        r.error = r.ok ? "" : "timeout";
        r.text = r.ok ? j.dump() : "";
        r.latency_ms = 100.0 + n;
        r.gen_tokens = 40 + static_cast<int>(n);
        return r;
    }
    bool health_check(std::string&) override { return true; }
    std::string describe() const override { return "drifting-reflection"; }

private:
    std::mt19937 rng_;
};

std::uint64_t run_with_reflection(EngineConfig cfg, std::shared_ptr<IInferenceBackend> backend, int days, std::filesystem::path* db = nullptr) {
    SimulationOptions o;
    o.write_log = db != nullptr;
    o.autosave = false;
    o.backend = std::move(backend);
    Simulation sim(std::move(cfg), std::move(o));
    sim.initialize();
    sim.run_ticks(static_cast<std::uint64_t>(days) * kTicksPerDay + 2);
    const auto h = state_hash(sim.state());
    if (db) *db = sim.state().cfg.output_dir / "history.db";
    sim.shutdown();
    return h;
}

}  // namespace

TEST(Psyche, RunWithLanguageReflectionReplaysToTheSameStateFromItsLog) {
    auto cfg = psyche_config(10, 37);
    cfg.psyche.reflection = true;
    cfg.psyche.reflections_per_day = 6;
    constexpr int kDays = 6;
    std::filesystem::path db;
    const auto original = run_with_reflection(cfg, std::make_shared<DriftingReflection>(1), kDays, &db);
    auto live = cfg;
    live.output_dir = test::temp_dir("reflection-live");
    ASSERT_NE(run_with_reflection(live, std::make_shared<DriftingReflection>(2), kDays), original)
        << "a second live run must differ, or this test proves nothing";

    auto recorded = EventLog::load_reflections(db);
    ASSERT_FALSE(recorded.empty());
    EXPECT_EQ(recorded.front().model, "drifting-reflection");
    CognitionMetrics cm;
    auto decisions = std::make_unique<ReplayCognition>(EventLog::load_replay(db), cm);
    auto* dp = decisions.get();
    auto reflections = std::make_shared<RecordedBackend>(std::move(recorded));
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    o.cognition = std::move(decisions);
    o.backend = reflections;
    auto again = cfg;
    again.output_dir = test::temp_dir("reflection-replay");
    Simulation sim(again, std::move(o));
    sim.initialize();
    sim.run_ticks(static_cast<std::uint64_t>(kDays) * kTicksPerDay + 2);
    EXPECT_EQ(dp->divergences(), 0u);
    EXPECT_EQ(reflections->divergences(), 0u);
    EXPECT_EQ(reflections->unanswered(), 0u);
    EXPECT_EQ(reflections->remaining(), 0u);
    EXPECT_EQ(state_hash(sim.state()), original);
}

TEST(Psyche, RecordedReflectionsFlagAQuestionTheOriginalRunNeverAsked) {
    CompletionRequest asked;
    asked.system = "s";
    asked.prompt = "Who I am: Ana.";
    CompletionResult answer;
    answer.ok = true;
    answer.text = "{}";
    RecordedBackend b({RecordedCompletion{1, 0, request_hash(asked), "m", answer}});
    auto other = asked;
    other.prompt = "Who I am: Bia.";
    EXPECT_EQ(b.complete(other).text, "{}");
    EXPECT_EQ(b.divergences(), 1u);
    EXPECT_FALSE(b.complete(asked).ok);
    EXPECT_EQ(b.unanswered(), 1u);
}

TEST(Psyche, ALifeOfWitnessedDeathsKeepsQuestionsWithinACapAndEveryLanguageQuestion) {
    auto sim = make_sim(psyche_config(10, 41));
    sim->run_ticks(2);
    auto& s = sim->state();
    auto& p = s.psyche.of(0);
    Question spoken;
    spoken.id = p.next_id++;
    spoken.topic = QuestionTopic::Language;
    spoken.origin = Provenance::Reflected;
    spoken.text = "Where did the first people come from?";
    p.questions.insert(p.questions.begin(), spoken);
    for (AgentId stranger = 1000; stranger < 1300; ++stranger)
        psyche_on_event(s, SimEvent{s.now(), EventKind::Death, stranger, kNoAgent, Resource::Count, 0, s.pop.pos[0]});
    std::size_t deaths = 0;
    for (const auto& q : p.questions) deaths += q.topic == QuestionTopic::Death;
    EXPECT_GT(deaths, 32u);
    EXPECT_LE(p.questions.size(), 64u);
    EXPECT_TRUE(std::any_of(p.questions.begin(), p.questions.end(), [&](const Question& q) { return q.id == spoken.id; }));
    EXPECT_TRUE(std::any_of(p.questions.begin(), p.questions.end(), [](const Question& q) { return q.other == 1299; }))
        << "the newest puzzle stays; the oldest lived ones are forgotten first";
}

TEST(Psyche, SettledHypothesesAndGoalsAreForgottenFirstLanguageHypothesesNever) {
    Psyche p;
    for (std::uint32_t i = 0; i < 40; ++i) {
        Hypothesis h;
        h.id = i;
        h.status = i < 30 ? HypothesisStatus::Refuted : HypothesisStatus::Proposed;
        h.origin = i == 0 ? Provenance::Reflected : Provenance::Inferred;
        p.hypotheses.push_back(h);
        Goal g;
        g.id = i;
        g.active = i >= 38;
        p.goals.push_back(g);
    }
    forget_settled(p);
    EXPECT_EQ(p.hypotheses.size(), 32u);
    EXPECT_EQ(p.hypotheses.front().id, 0u);
    EXPECT_EQ(std::count_if(p.hypotheses.begin(), p.hypotheses.end(), [](const Hypothesis& h) { return h.status == HypothesisStatus::Proposed; }), 10);
    EXPECT_EQ(p.goals.size(), 16u);
    EXPECT_EQ(std::count_if(p.goals.begin(), p.goals.end(), [](const Goal& g) { return g.active; }), 2);
}

TEST(Psyche, WorldModelLearnsAContextDependentRegularity) {
    WorldModel m;
    std::mt19937 rng(3);
    std::bernoulli_distribution coin(0.5);
    for (int i = 0; i < 1000; ++i) {
        const bool night = coin(rng);
        learn_outcome(m, ActionType::Gather, ctx(night), !night, night ? 0.0f : 0.5f, 0.2f);
    }
    EXPECT_GT(predict_success(m, ActionType::Gather, ctx(false)), 0.85f);
    EXPECT_LT(predict_success(m, ActionType::Gather, ctx(true)), 0.15f);
    EXPECT_NEAR(predict_amount(m, ActionType::Gather, ctx(false)), 0.5f, 0.1f);
    EXPECT_EQ(m.experiences[static_cast<std::size_t>(ActionType::Gather)], 1000u);
    EXPECT_NEAR(predict_success(m, ActionType::Explore, ctx(false)), 0.5f, 0.1f);
}

TEST(Psyche, ANewActionStartsFromTheAgentsOwnTrackRecord) {
    WorldModel lucky, unlucky;
    for (int i = 0; i < 30; ++i) {
        learn_outcome(lucky, ActionType::Gather, ctx(false), true, 0.5f, 0.15f);
        learn_outcome(unlucky, ActionType::Gather, ctx(false), false, 0.0f, 0.15f);
    }
    EXPECT_GT(predict_success(lucky, ActionType::Explore, ctx(false)), 0.85f);
    EXPECT_LT(predict_success(unlucky, ActionType::Explore, ctx(false)), 0.15f);
    learn_outcome(lucky, ActionType::Explore, ctx(false), false, 0.0f, 0.15f);
    learn_outcome(lucky, ActionType::Explore, ctx(false), false, 0.0f, 0.15f);
    learn_outcome(lucky, ActionType::Explore, ctx(false), false, 0.0f, 0.15f);
    EXPECT_LT(predict_success(lucky, ActionType::Explore, ctx(false)), 0.5f);
}

TEST(Psyche, CalibrationLearnsToTemperOverconfidence) {
    Calibration c;
    std::mt19937 rng(5);
    std::bernoulli_distribution right(0.6);
    for (int i = 0; i < 4000; ++i) learn_calibration(c, 0.95f, right(rng), 0.02f);
    EXPECT_NEAR(calibrated_confidence(c, 0.95f), 0.6f, 0.08f);
}

TEST(Psyche, LearningProgressRewardsLearnableNotNoisyDomains) {
    std::mt19937 rng(9);
    std::bernoulli_distribution coin(0.5);
    WorldModel m;
    DomainProgress learnable, noisy;
    float lp_learnable = 0.0f, lp_noisy = 0.0f;
    for (int i = 0; i < 300; ++i) {
        const bool night = coin(rng);
        const float p = predict_success(m, ActionType::Gather, ctx(night));
        lp_learnable += std::max(0.0f, record_error(learnable, std::abs((night ? 0.0f : 1.0f) - p)));
        learn_outcome(m, ActionType::Gather, ctx(night), !night, 0.0f, 0.1f);

        const bool outcome = coin(rng);  // pure noise: nothing in the context predicts it
        const float q = predict_success(m, ActionType::Talk, ctx(night));
        lp_noisy += std::max(0.0f, record_error(noisy, std::abs((outcome ? 1.0f : 0.0f) - q)));
        learn_outcome(m, ActionType::Talk, ctx(night), outcome, 0.0f, 0.1f);
    }
    EXPECT_GT(lp_learnable, 2.0f * lp_noisy);
    EXPECT_NEAR(predict_success(m, ActionType::Talk, ctx(false)), 0.5f, 0.2f);
}

TEST(Psyche, HypothesisConfidenceFollowsTheEvidence) {
    Hypothesis h;
    h.predicts_lower_when_present = true;
    h.succ = {9.0f, 1.0f};
    h.fail = {1.0f, 9.0f};
    EXPECT_GT(hypothesis_confidence(h), 0.95f);
    h.succ = {1.0f, 9.0f};
    h.fail = {9.0f, 1.0f};
    EXPECT_LT(hypothesis_confidence(h), 0.05f);
    h.succ = {0.0f, 0.0f};
    h.fail = {0.0f, 0.0f};
    EXPECT_NEAR(hypothesis_confidence(h), 0.5f, 1e-4f);
}

TEST(Psyche, CalibrationMetricsSeparateGoodAndBadConfidence) {
    std::deque<PredictionRecord> calibrated, overconfident;
    for (int i = 0; i < 100; ++i) {
        PredictionRecord r;
        r.p_success = 0.8f;
        r.confidence = 0.8f;
        r.success = i % 5 != 0;  // right 80% of the time
        calibrated.push_back(r);
        r.confidence = 0.99f;
        overconfident.push_back(r);
    }
    EXPECT_LT(expected_calibration_error(calibrated), 0.02f);
    EXPECT_GT(expected_calibration_error(overconfident), 0.15f);
    EXPECT_NEAR(brier_score(calibrated), 0.2f * 0.64f + 0.8f * 0.04f, 1e-4f);
}

TEST(Psyche, OffByDefaultAllocatesNothingAndLeavesTheRunUntouched) {
    auto cfg = test::small_config(10, 21);
    cfg.brain.enabled = true;
    auto a = make_sim(cfg);
    a->run_ticks(kTicksPerDay / 2);
    EXPECT_FALSE(a->state().psyche.active());
    EXPECT_EQ(psyche_json(a->state())["enabled"], false);
}

TEST(Psyche, RunsAreDeterministicAndSurviveASnapshot) {
    auto cfg = psyche_config(10, 13);
    auto a = make_sim(cfg);
    auto b = make_sim(cfg);
    a->run_ticks(kTicksPerDay + 30);
    b->run_ticks(kTicksPerDay + 30);
    ASSERT_EQ(state_hash(a->state()), state_hash(b->state()));

    const auto path = std::filesystem::temp_directory_path() / "ase-psyche-test.snap";
    a->save(path);
    auto c = make_sim(cfg);
    c->load(path);
    EXPECT_EQ(state_hash(a->state()), state_hash(c->state()));
    EXPECT_EQ(psyche_to_json(a->state().psyche).dump(), psyche_to_json(c->state().psyche).dump());
    std::filesystem::remove(path);
}

TEST(Psyche, PackedSnapshotFormKeepsTheWholePsycheAndRejectsATruncatedBlob) {
    auto sim = make_sim(psyche_config(10, 13));
    sim->run_ticks(2 * kTicksPerDay);
    const auto& ps = sim->state().psyche;
    ASSERT_TRUE(std::any_of(ps.all().begin(), ps.all().end(), [](const Psyche& p) { return !p.life.empty() && !p.predictions.empty(); }));
    auto& p = sim->state().psyche.of(0);
    Question q;
    q.id = p.next_id++;
    q.origin = Provenance::Reflected;
    q.text = "Why does the river never run dry, even in the longest summer?";
    q.categories = {"nature_of_world"};
    p.questions.push_back(q);
    Reflection r;
    r.id = p.next_id++;
    r.thought = "Something stays with me.";
    r.cites = {1, 2};
    r.effects = {"Q1"};
    r.latency_ms = 12.5;
    p.reflections.push_back(r);
    const auto blob = psyche_to_blob(ps);
    PsycheSystem back;
    psyche_from_blob(blob, back);
    EXPECT_EQ(psyche_to_json(back).dump(), psyche_to_json(ps).dump());
    EXPECT_THROW(psyche_from_blob(std::string_view(blob).substr(0, blob.size() - 3), back), std::runtime_error);
    PsycheSystem off;
    EXPECT_TRUE(psyche_to_blob(off).empty());
}

TEST(Psyche, ALawAboutOneResourceBecomesAHypothesisNamingThatResource) {
    auto cfg = psyche_config(10, 17);
    cfg.world.law_change_day = 1;
    cfg.world.law_change_resource = "wood";
    auto sim = make_sim(cfg);
    sim->run_ticks(8 * kTicksPerDay);
    const std::size_t wood = 10 + static_cast<std::size_t>(Resource::Wood);
    ASSERT_STREQ(context_feature_name(wood), "wood");
    int naming_wood = 0;
    for (const auto& p : sim->state().psyche.all())
        for (const auto& h : p.hypotheses)
            if (h.action == ActionType::Gather && h.feature == wood && h.status != HypothesisStatus::Refuted) {
                EXPECT_TRUE(h.predicts_lower_when_present);
                ++naming_wood;
            }
    EXPECT_GT(naming_wood, 0);
}

TEST(Psyche, ASupportedHypothesisMovesTheOptionsItAppliesToOnlyWithBeliefWeight) {
    auto sim = make_sim(psyche_config(4, 5));
    auto& s = sim->state();
    Hypothesis h;
    h.action = ActionType::Gather;
    h.feature = static_cast<std::uint8_t>(10 + static_cast<std::size_t>(Resource::Wood));
    h.succ = {8.0f, 0.0f};
    h.fail = {0.0f, 8.0f};
    h.confidence = 0.9f;
    h.status = HypothesisStatus::Supported;
    s.psyche.of(0).hypotheses.push_back(h);
    const auto obs = observe(s, 0, Trigger::Idle, {});
    auto gap = [&](float weight) {
        s.cfg.psyche.belief_weight = weight;
        std::vector<Option> options(2);
        for (auto& o : options) {
            o.instinct = 1.0f;
            o.decision.action = ActionType::Gather;
        }
        options[0].decision.resource = Resource::Wood;
        options[1].decision.resource = Resource::Food;
        psyche_before_decision(s, 0, obs, &options);
        return options[0].instinct - options[1].instinct;
    };
    EXPECT_NEAR(gap(0.0f), 0.0f, 0.05f);
    EXPECT_LT(gap(1.0f), -0.5f);
    s.psyche.of(0).hypotheses.back().status = HypothesisStatus::Proposed;
    EXPECT_NEAR(gap(1.0f), 0.0f, 0.05f);
}

TEST(Psyche, AgentsPredictLearnAndBuildALifeFromWhatHappened) {
    auto sim = make_sim(psyche_config(10, 17));
    sim->run_ticks(2 * kTicksPerDay);
    const auto& s = sim->state();
    const auto j = psyche_json(s);
    EXPECT_GT(j["world_model"]["predictions"].get<int>(), 100);
    EXPECT_GT(j["world_model"]["mean_weight_norm"].get<double>(), 0.0);
    EXPECT_GT(j["world_model"]["mean_pairwise_divergence"].get<double>(), 0.0);  // individual models differ
    std::size_t life = 0;
    for (const auto& p : s.psyche.all()) {
        life += p.life.size();
        for (const auto& e : p.life) {
            // Inferred, imagined or reflected content is never written as a lived event.
            if (e.kind == LifeEventKind::Bonded || e.kind == LifeEventKind::ChildBorn || e.kind == LifeEventKind::SawDeath)
                EXPECT_EQ(e.provenance, Provenance::Lived);
        }
        for (const auto& im : p.imagined) EXPECT_NE(im.alternative, im.chosen);
    }
    EXPECT_GT(life, 10u);
}

TEST(Psyche, TheoryOfMindKeepsAFalseBeliefApartFromOwnKnowledge) {
    auto sim = make_sim(psyche_config(4, 23));
    auto& s = sim->state();
    const AgentId teller = 0, listener = 1;
    const Vec2i place{5, 5};
    s.memory.of(teller).places.clear();
    s.memory.observe_place(teller, KnownPlace{place, PlaceKind::Resource, Resource::Food, 9, s.now(), kNoAgent, 1.0f});
    s.emit(SimEvent{s.now(), EventKind::InfoShared, teller, listener, Resource::Food, 1, s.pop.pos[teller], 0, ""});

    // The teller later finds the place empty; it never sees the listener learn that.
    s.memory.forget_place(teller, place, Resource::Food);
    const auto mine = psyche_agent_json(s, teller);
    const auto& tom = mine["theory_of_mind"];
    ASSERT_FALSE(tom.empty());
    EXPECT_EQ(tom[0]["other"], listener);
    EXPECT_EQ(tom[0]["places_told"], 1);
    EXPECT_EQ(tom[0]["attributed_false_beliefs"], 1);
    ASSERT_EQ(s.psyche.of(listener).received.size(), 1u);
    EXPECT_EQ(s.psyche.of(listener).received[0].from, teller);
}

TEST(Psyche, ReflectionPromptsStayInsideTheWorld) {
    auto sim = make_sim(psyche_config(10, 29));
    sim->run_ticks(2 * kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_TRUE(contamination_terms(reflection_system_prompt()).empty());
    EXPECT_TRUE(contamination_terms(reflection_system_prompt("phrased")).empty());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto prompt = reflection_prompt(s, a);
        EXPECT_TRUE(contamination_terms(prompt).empty()) << prompt;
        EXPECT_EQ(prompt.find(s.cfg.cognition.inference.model), std::string::npos);
    }
}

TEST(Psyche, PromptsGiveFactsInsteadOfReadyMadeSentences) {
    auto prompts = [](const char* style) {
        auto cfg = psyche_config(10, 29);
        cfg.psyche.reflection_prompt = style;
        auto sim = make_sim(cfg);
        sim->run_ticks(4 * kTicksPerDay);
        std::string all;
        for (AgentId a = 0; a < sim->state().pop.size(); ++a) all += reflection_prompt(sim->state(), a);
        return all;
    };
    const auto phrased = prompts("phrased");
    const auto facts = prompts("facts");
    ASSERT_NE(phrased.find("when I expected to manage"), std::string::npos);
    EXPECT_EQ(facts.find("when I expected to manage"), std::string::npos);
    EXPECT_EQ(facts.find(" goes worse when "), std::string::npos);
    EXPECT_EQ(facts.find(" goes better when "), std::string::npos);
    EXPECT_NE(facts.find("recent tries worked"), std::string::npos);
    EXPECT_TRUE(contamination_terms(facts).empty());
}

TEST(Psyche, FactsPointOnlyToMemoriesThePromptShows) {
    auto sim = make_sim(psyche_config(10, 29));
    sim->run_ticks(4 * kTicksPerDay);
    int pointers = 0;
    for (AgentId a = 0; a < sim->state().pop.size(); ++a) {
        std::vector<std::uint32_t> shown;
        const auto prompt = reflection_prompt(sim->state(), a, &shown);
        for (auto at = prompt.find("(see E"); at != std::string::npos; at = prompt.find("(see E", at + 1)) {
            ++pointers;
            const auto id = static_cast<std::uint32_t>(std::stoul(prompt.substr(at + 6)));
            EXPECT_NE(std::find(shown.begin(), shown.end(), id), shown.end()) << prompt;
        }
    }
    EXPECT_GT(pointers, 0);
}

TEST(Psyche, LexiconsFlagOutOfWorldTermsAndClassifyQuestions) {
    EXPECT_FALSE(contamination_terms("Maybe we live inside a computer simulation.").empty());
    EXPECT_FALSE(contamination_terms("Is this an AI game?").empty());
    EXPECT_TRUE(contamination_terms("The river was empty again this morning.").empty());
    auto has = [](const std::vector<std::string>& v, const char* c) { return std::find(v.begin(), v.end(), c) != v.end(); };
    EXPECT_TRUE(has(inquiry_categories("Why did Ana die?"), "death"));
    EXPECT_FALSE(has(inquiry_categories("I studied the river."), "death"));
    EXPECT_TRUE(has(inquiry_categories("Was this world made by someone?"), "artificial_world"));
    EXPECT_TRUE(has(inquiry_categories("Where did the first people come from?"), "origin"));
    EXPECT_TRUE(has(inquiry_categories("Where is more food?"), "practical"));
    EXPECT_TRUE(has(inquiry_categories("Why do I sometimes fail to build when I expected to manage?"), "practical"));
    EXPECT_TRUE(has(inquiry_categories("Why are we here at all?"), "purpose"));
    EXPECT_TRUE(has(inquiry_categories("Why does it feel so empty now that I am by myself?"), "practical"));
    EXPECT_TRUE(has(inquiry_categories("I thought I knew how well I build, but the reality turned out differently."), "practical"));
    EXPECT_TRUE(has(inquiry_categories("Who am I, really?"), "identity"));
    EXPECT_TRUE(has(inquiry_categories("Is reality what we see?"), "nature_of_world"));
    EXPECT_TRUE(has(inquiry_categories("Why does the river always come back after the dry days?"), "natural_law"));
    EXPECT_FLOAT_EQ(word_overlap("the river is dry", "the river is dry"), 1.0f);
    EXPECT_FLOAT_EQ(word_overlap("the river is dry", "stone axe"), 0.0f);
}

TEST(Psyche, GroundedReflectionHasEffectsAndInventedCitationsAreRejected) {
    auto cfg = psyche_config(10, 31);
    cfg.psyche.reflection = true;
    cfg.psyche.reflections_per_day = 10;
    auto backend = std::make_shared<ScriptedReflection>("Was this world made by someone?", true);
    auto sim = make_sim(cfg, backend);
    sim->run_ticks(6 * kTicksPerDay + 2);
    const auto& s = sim->state();
    ASSERT_FALSE(backend->prompts.empty());
    int accepted = 0, repeats = 0;
    for (const auto& p : s.psyche.all()) {
        int mine = 0, asked = 0;
        for (const auto& r : p.reflections) {
            mine += r.accepted;
            repeats += static_cast<int>(std::count(r.effects.begin(), r.effects.end(), "question repeated"));
            EXPECT_EQ(r.model, "scripted-reflection");
            if (r.accepted) EXPECT_GE(r.question_novelty, 0.0f);
        }
        for (const auto& q : p.questions)
            if (q.origin == Provenance::Reflected) {
                ++asked;
                EXPECT_FALSE(q.sources.empty());
            }
        accepted += mine;
        EXPECT_EQ(asked, mine > 0 ? 1 : 0);
    }
    EXPECT_GT(accepted, 0);
    EXPECT_GT(repeats, 0);
    EXPECT_FALSE(psyche_json(s)["reality_inquiry"].empty());

    auto liar = std::make_shared<ScriptedReflection>("", false);
    auto sim2 = make_sim(cfg, liar);
    sim2->run_ticks(2 * kTicksPerDay + 2);
    int rejected = 0;
    for (const auto& p : sim2->state().psyche.all())
        for (const auto& r : p.reflections) {
            EXPECT_FALSE(r.accepted);
            rejected += r.rejected_because == "cites memories it was not given";
        }
    EXPECT_GT(rejected, 0);
}

TEST(Psyche, EveryMemoryIdInAPromptIsOneItShows) {
    auto cfg = psyche_config(10, 31);
    cfg.psyche.reflection = true;
    cfg.psyche.reflections_per_day = 10;
    auto backend = std::make_shared<ScriptedReflection>("What happened?", true);
    auto sim = make_sim(cfg, backend);
    sim->run_ticks(8 * kTicksPerDay + 2);
    const std::regex id("(^|[^A-Za-z0-9])E([0-9]+)");
    int earlier = 0;
    for (AgentId a = 0; a < sim->state().pop.size(); ++a) {
        std::vector<std::uint32_t> shown;
        const auto prompt = reflection_prompt(sim->state(), a, &shown);
        earlier += prompt.find("Earlier thoughts:") != std::string::npos;
        for (std::sregex_iterator it(prompt.begin(), prompt.end(), id), end; it != end; ++it) {
            const auto n = static_cast<std::uint32_t>(std::stoul((*it)[2].str()));
            EXPECT_NE(std::find(shown.begin(), shown.end(), n), shown.end()) << "E" << n << " not shown in\n" << prompt;
        }
    }
    EXPECT_GT(earlier, 0);
}

TEST(Psyche, HostPublishesTheMindOfTheWatchedAgent) {
    HostOptions o;
    o.config_json = config_to_json(psyche_config(10, 37)).dump();
    Host h(o);
    h.execute("step 300");
    h.watch_agent(3);
    std::shared_ptr<const view::MindDetail> d;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!(d = h.mind_detail()) && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    ASSERT_TRUE(d);
    EXPECT_EQ(d->id, 3);
    EXPECT_FALSE(d->name.empty());
    EXPECT_GT(d->predictions, 0);
    EXPECT_FALSE(d->actions.empty());
    EXPECT_EQ(d->interests.size(), 4u);
    h.watch_agent(-1);
    EXPECT_FALSE(h.mind_detail());
}
