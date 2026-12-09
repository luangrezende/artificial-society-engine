#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "actions/decision.hpp"
#include "core/types.hpp"

namespace ase {

struct WorldState;
struct SimEvent;
struct AgentObservation;
struct Option;
class IInferenceBackend;
struct CompletionRequest;
struct CompletionResult;

// Where a piece of an agent's knowledge came from. Only Lived and Told can describe things that happened;
// Inferred, Imagined and Reflected are the agent's own constructions and never become lived memory.
enum class Provenance : std::uint8_t { Lived, Told, Inferred, Imagined, Reflected };
const char* to_string(Provenance p);

// Context the agent can perceive about itself and its surroundings when it acts. Binary or 0..1 features only.
inline constexpr std::size_t kContextFeatures = 16;
using ContextVector = std::array<float, kContextFeatures>;
const char* context_feature_name(std::size_t i);
// Features a conditional hypothesis may test (indices into ContextVector).
inline constexpr std::array<std::uint8_t, 12> kTestableFeatures{1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14};

// Learned forward model of the agent's own actions: P(success | action, context) and the expected amount. Per action,
// a prior from decayed success/failure counts plus logistic context weights trained on what the prior gets wrong,
// and a linear amount head. Built only from the agent's own outcomes.
struct WorldModel {
    std::array<float, kActionCount> succ{}, fail{};  // exponentially forgotten outcome counts
    std::array<std::array<float, kContextFeatures>, kActionCount> w_success{};
    std::array<std::array<float, kContextFeatures>, kActionCount> w_amount{};
    std::array<std::uint32_t, kActionCount> experiences{};
    std::uint32_t updates = 0;
};

// Online Platt scaling of the agent's confidence: how much it has learned to trust its own predictions.
struct Calibration {
    float gain = 1.0f;
    float offset = 0.0f;
};

struct PredictionRecord {
    Tick tick = 0;
    ActionType action = ActionType::Idle;
    float p_success = 0.5f;
    float confidence = 0.5f;  // calibrated probability that the predicted outcome (success if p >= .5) is right
    bool unknown = false;     // the agent judged it had too little experience to know
    bool success = false;
    float amount_error = 0.0f;
    std::uint16_t context_bits = 0;  // binary context features present when acting
    float base_rate = 0.5f;          // evaluation baseline: this agent's past success rate on the action, no context
};

// Learning progress per action domain: recent prediction error against older error.
struct DomainProgress {
    std::array<float, 32> errors{};
    std::uint8_t head = 0, count = 0;
    float learning_progress = 0.0f;
    float intrinsic_total = 0.0f;
    std::uint16_t stagnant_days = 0;  // days with high error and no progress: unpredictable for this agent
};

enum class Domain : std::uint8_t { Nature, Social, Craft, SelfCare, Count };
inline constexpr std::size_t kDomainCount = static_cast<std::size_t>(Domain::Count);
Domain domain_of(ActionType a);
const char* to_string(Domain d);

// What the agent believes about itself, learned from its own outcomes and its own conduct. Lags and errs.
struct SelfModel {
    std::array<float, kActionCount> competence{};   // believed success rate per action
    std::array<std::uint16_t, kActionCount> competence_n{};
    float sociability = 0.0f, generosity = 0.0f, exploration = 0.0f, industry = 0.0f;  // self-observed conduct
    std::uint32_t own_actions = 0;
    float curiosity = 0.5f;  // disposition; starts from the inherited temperament, moves with experience
    std::array<float, kDomainCount> interest{};
};

enum class HypothesisStatus : std::uint8_t { Proposed, Supported, Refuted, Abandoned, Untestable };
const char* to_string(HypothesisStatus s);

// "The outcome of <action> depends on <feature>": a conditional regularity the agent can test on its own outcomes.
struct Hypothesis {
    std::uint32_t id = 0;
    Tick created = 0, last_evidence = 0;
    Provenance origin = Provenance::Inferred;
    ActionType action = ActionType::Idle;
    std::uint8_t feature = 0;
    bool predicts_lower_when_present = true;
    std::array<float, 2> succ{}, fail{};  // outcomes since creation with the feature absent [0] / present [1]
    float confidence = 0.5f;             // the agent's posterior that the predicted direction holds
    float log_loss_pooled = 0.0f, log_loss_conditional = 0.0f;  // evaluated on outcomes after creation
    std::uint32_t tested = 0;
    HypothesisStatus status = HypothesisStatus::Proposed;
    std::string text;  // set only for language hypotheses (Reflected); never parsed into a mechanism
    std::vector<std::uint32_t> sources;  // autobiographical event ids that led to it
};

enum class QuestionTopic : std::uint8_t { Outcome, Person, Death, Self, Nature, Language };
const char* to_string(QuestionTopic t);

struct Question {
    std::uint32_t id = 0;
    Tick asked = 0;
    QuestionTopic topic = QuestionTopic::Outcome;
    Provenance origin = Provenance::Inferred;
    ActionType action = ActionType::Idle;
    AgentId other = kNoAgent;
    std::string text;  // language questions only
    std::vector<std::string> categories;  // deterministic lexicon classification (developer-side)
    bool open = true;
    std::vector<std::uint32_t> hypotheses;
    std::vector<std::uint32_t> sources;
};

enum class LifeEventKind : std::uint8_t {
    FirstSuccess, FirstFailure, Discovery, Bonded, ChildBorn, KinDied, SawDeath, GiftReceived, HelpRefused,
    HelpReceived, JoinedGroup, FoundedGroup, Built, LearnedFromOther, TaughtOther, Contradiction, HypothesisSupported,
    HypothesisRefuted, GoalSet, GoalReached, GoalAbandoned, Reflection, Hardship, CameOfAge, Surprise, Count
};
const char* to_string(LifeEventKind k);

struct LifeEvent {
    std::uint32_t id = 0;
    Tick tick = 0;
    LifeEventKind kind = LifeEventKind::Count;
    Provenance provenance = Provenance::Lived;
    AgentId other = kNoAgent;
    ActionType action = ActionType::Idle;
    Resource resource = Resource::Count;
    float importance = 0.5f;
    float valence = 0.0f;
    std::uint16_t chapter = 0;
    std::uint32_t ref = 0;  // hypothesis, goal or reflection id when the event is about one
};

struct Chapter {
    std::uint16_t index = 0;
    Tick began = 0;
    LifeEventKind opened_by = LifeEventKind::Count;
};

// Partial, possibly wrong model of another agent built only from interactions and what was seen.
struct OtherModel {
    AgentId other = kNoAgent;
    float coop_yes = 1.0f, coop_no = 1.0f;          // Beta counts: they granted / refused my requests
    float info_good = 1.0f, info_bad = 1.0f;        // Beta counts: places they told me held / did not
    std::array<std::uint16_t, kActionCount> seen{};  // what I saw them doing
    ActionType predicted_next = ActionType::Count;
    std::uint16_t action_predictions = 0, action_hits = 0;
    std::uint16_t coop_predictions = 0, coop_hits = 0;
    struct ToldPlace {
        Vec2i pos{};
        Resource resource = Resource::Count;
        std::uint16_t amount = 0;
        Tick when = 0;
    };
    std::vector<ToldPlace> told;  // what I believe they know because I told them
    float pending_coop = -1.0f;   // my predicted chance they grant the request I just made; < 0 when none
    Tick last_seen = 0;
};

struct ReceivedPlace {
    Vec2i pos{};
    Resource resource = Resource::Count;
    AgentId from = kNoAgent;
    Tick when = 0;
};

enum class GoalKind : std::uint8_t { Master, Investigate, Bond, Provide, Explore, Count };
const char* to_string(GoalKind g);

struct Goal {
    std::uint32_t id = 0;
    GoalKind kind = GoalKind::Count;
    Provenance origin = Provenance::Inferred;
    ActionType action = ActionType::Idle;
    AgentId other = kNoAgent;
    Resource resource = Resource::Count;
    std::uint32_t question = 0;
    Tick set = 0;
    float progress = 0.0f;
    bool active = true;
    bool reached = false;
};

// Alternative the agent imagined after acting, scored by its own world model; never written as lived memory.
struct Imagined {
    Tick tick = 0;
    ActionType chosen = ActionType::Idle;
    ActionType alternative = ActionType::Idle;
    float p_chosen = 0.0f, p_alternative = 0.0f;
    float regret = 0.0f;
    bool resolved = false;   // later tried in a similar context
    bool came_true = false;  // ... and the imagined outcome held
};

enum class WorkspaceContent : std::uint8_t { Need, Surprise, Social, Goal, Curiosity, Count };
const char* to_string(WorkspaceContent c);

struct Reflection {
    std::uint32_t id = 0;
    Tick tick = 0;
    std::string trigger;
    std::vector<std::uint32_t> context;  // life events retrieved into the prompt
    std::vector<std::uint32_t> cites;    // life events the text claims to rest on
    std::string thought;
    std::string question, hypothesis, goal;
    std::string model;                   // developer-side audit only; never shown to agents
    std::vector<std::string> effects;    // ids of what it created ("Q3", "H7", "G2")
    std::vector<std::string> contamination;  // out-of-world terms found in the output
    bool grounded = false;
    bool accepted = false;
    std::string rejected_because;
    double latency_ms = 0;
    // 1 - highest word overlap with any line of its own prompt: near 0 means the text restates what it was given.
    float question_novelty = -1.0f, hypothesis_novelty = -1.0f;
};

struct PendingPrediction {
    bool open = false;
    Tick tick = 0;
    ActionType action = ActionType::Idle;
    AgentId target = kNoAgent;
    Resource resource = Resource::Count;
    ContextVector x{};
    float p = 0.5f, amount = 0.0f, confidence = 0.5f;
    bool unknown = false;
};

struct Contradiction {
    Tick tick = 0;
    std::string belief;
    float believed = 0.0f, observed = 0.0f;
    bool revised = false;
};

struct Psyche {
    WorldModel world;
    Calibration calibration;
    SelfModel self;
    std::array<DomainProgress, kActionCount> progress{};
    std::deque<PredictionRecord> predictions;  // bounded
    PendingPrediction pending;
    ContextVector last_context{};
    std::vector<ActionType> last_alternatives;
    std::vector<Hypothesis> hypotheses;
    std::vector<Question> questions;
    std::vector<LifeEvent> life;
    std::vector<Chapter> chapters;
    std::vector<OtherModel> others;
    std::vector<ReceivedPlace> received;  // places others told me about, kept until I check them
    std::vector<Goal> goals;
    std::deque<Imagined> imagined;
    std::deque<Reflection> reflections;
    std::deque<Contradiction> contradictions;
    std::array<std::uint32_t, static_cast<std::size_t>(WorkspaceContent::Count)> workspace_wins{};
    WorkspaceContent attention = WorkspaceContent::Count;  // last winner
    WorkspaceContent attention_predicted = WorkspaceContent::Count;
    std::uint32_t attention_predictions = 0, attention_hits = 0;
    float surprise = 0.0f;            // EMA of |prediction error|
    float reflection_pressure = 0.0f;
    std::array<float, kActionCount> regret_bias{};
    std::uint16_t aversive_days = 0;
    std::uint8_t last_stage = 0;
    std::uint32_t intrinsic_rewards = 0;
    float intrinsic_total = 0.0f;
    std::uint32_t next_id = 1;
    std::uint32_t belief_revisions = 0, strategy_reviews = 0;
    std::array<std::uint8_t, kActionCount> fail_streak{};
    std::array<std::uint8_t, kActionCount> seen_first{};  // bit 0 success, bit 1 failure
    // Engine-side truth for evaluation only: recent real success per action. Never read by the agent's mechanisms.
    std::array<std::array<std::uint8_t, 20>, kActionCount> truth_window{};
    std::array<std::uint8_t, kActionCount> truth_head{}, truth_count{};
};

class PsycheSystem {
public:
    bool active() const { return !agents_.empty(); }
    std::size_t size() const { return agents_.size(); }
    void resize(std::size_t n) { agents_.resize(n); }
    void clear() { agents_.clear(); }
    Psyche& of(AgentId a) { return agents_[a]; }
    const Psyche& of(AgentId a) const { return agents_[a]; }
    std::vector<Psyche>& all() { return agents_; }
    const std::vector<Psyche>& all() const { return agents_; }

    // Wall time inside the psyche's per-decision, per-event and daily work (language reflection excluded); a cost
    // measurement, so it is neither hashed nor saved.
    double busy_ms = 0;
    // The same time split by entry point: before a decision, decision applied, event, daily.
    std::array<double, 4> busy_by_entry_ms{};

private:
    std::vector<Psyche> agents_;
};

// Pure model functions (unit-tested on their own).
float predict_success(const WorldModel& m, ActionType a, const ContextVector& x);
// Same, with overall_success_rate(m) computed once by a caller that scores many options.
float predict_success(const WorldModel& m, ActionType a, const ContextVector& x, float general);
float overall_success_rate(const WorldModel& m);
float predict_amount(const WorldModel& m, ActionType a, const ContextVector& x);
void learn_outcome(WorldModel& m, ActionType a, const ContextVector& x, bool success, float amount, float lr);
float calibrated_confidence(const Calibration& c, float p_success);
void learn_calibration(Calibration& c, float raw_confidence, bool correct, float lr);
// Pushes |error| and returns the domain's learning progress (older mean error minus recent mean error).
float record_error(DomainProgress& d, float abs_error);
// Posterior that p(success | present) differs from p(success | absent) in the hypothesis' predicted direction.
float hypothesis_confidence(const Hypothesis& h);
float brier_score(const std::deque<PredictionRecord>& r);
float expected_calibration_error(const std::deque<PredictionRecord>& r, int bins = 10);

// Engine glue. All of these are no-ops while psyche.enabled is false.
void psyche_init(WorldState& s);
void psyche_birth(WorldState& s, AgentId child);
// Captures the agent's perceived context, updates its models of the people it sees, and, when options are given,
// shifts their instinct scores by curiosity, metacognition, goals, regret and (optionally) the workspace winner.
void psyche_before_decision(WorldState& s, AgentId a, const AgentObservation& o, std::vector<Option>* options);
void psyche_decision_applied(WorldState& s, AgentId a, const Decision& d);
void psyche_decision_rejected(WorldState& s, AgentId a, const Decision& d);
void psyche_on_event(WorldState& s, const SimEvent& e);
// Daily, cheap, no language model: hypothesis tests, contradictions, goals, questions, chapters, aversive monitor.
void psyche_daily(WorldState& s);
// Language reflection for the agents with the most reflection pressure, within the configured budget.
// Synchronous; returns the number of reflections attempted. on_reply sees every exchange, so a run can record them
// and a replay can serve them back (ADR 0013).
using ReflectionReplyHook = std::function<void(AgentId, const CompletionRequest&, const CompletionResult&)>;
int psyche_reflect(WorldState& s, IInferenceBackend& backend, const std::string& model_label, const ReflectionReplyHook& on_reply = {});
// The in-world prompt for one agent (exposed so tests can check epistemic isolation).
std::string reflection_prompt(const WorldState& s, AgentId a, std::vector<std::uint32_t>* context_ids = nullptr);
// style "facts" (default) or "phrased" (control arm with ready-made sentences), as psyche.reflection_prompt.
std::string_view reflection_system_prompt(std::string_view style = "facts");
// Out-of-world terms in a text (engine, hardware, model or observer vocabulary).
std::vector<std::string> contamination_terms(std::string_view text, bool modern_world = false);
// Deterministic lexicon categories for language questions/hypotheses (origin, nature_of_world, death, purpose...).
std::vector<std::string> inquiry_categories(std::string_view text);
// Jaccard overlap of the word sets of two texts, 0..1.
float word_overlap(std::string_view a, std::string_view b);
bool psyche_aversive_alarm(const WorldState& s);

nlohmann::json psyche_agent_json(const WorldState& s, AgentId a);
nlohmann::json psyche_json(const WorldState& s);
std::uint64_t psyche_hash(const WorldState& s);
// Keeps questions, hypotheses and goals within their caps over a long life: settled items are forgotten first,
// then the oldest lived question; language (Reflected) questions and hypotheses are never dropped.
void forget_settled(Psyche& p);
// Heap and inline bytes one psyche holds, counted from container capacities (scale benchmarks).
std::size_t psyche_bytes(const Psyche& p);
nlohmann::json psyche_to_json(const PsycheSystem& p);
void psyche_from_json(const nlohmann::json& j, PsycheSystem& p);
// Snapshot form: every field packed in binary (persist.cpp); JSON is far too slow for a daily autosave of a
// thousand people. Empty when the psyche is off; a truncated or malformed blob throws.
std::string psyche_to_blob(const PsycheSystem& p);
void psyche_from_blob(std::string_view blob, PsycheSystem& p);

}  // namespace ase
