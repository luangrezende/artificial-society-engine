#pragma once

// What the Mind Inspector shows about one agent: only state the engine actually holds, with its provenance.
// Generated text (reflections) is a record of what the shared language model wrote for the agent, not access to
// any inner experience.

#include <cstdint>
#include <string>
#include <vector>

namespace ase::view {

struct MindAction {
    std::string action;
    float believed = 0;        // the agent's self-model competence
    float actual_recent = -1;  // engine-side success over the last outcomes (evaluation only); -1 = none
    float p_now = 0.5f;        // its world model's prediction in its current context
    float learning_progress = 0;
    float intrinsic_total = 0;
    int n = 0, experiences = 0;
    bool unpredictable = false;
};

struct MindHypothesis {
    std::uint32_t id = 0;
    std::string origin, status, action, feature, text;
    bool lower_when_present = true;
    float confidence = 0.5f, log_loss_gain = 0;
    int tested = 0;
    std::vector<std::uint32_t> sources;
    std::uint64_t created = 0;
};

struct MindQuestion {
    std::uint32_t id = 0;
    std::string topic, origin, action, other, text;
    std::vector<std::string> categories;
    bool open = true;
    std::vector<std::uint32_t> sources, hypotheses;
    std::uint64_t asked = 0;
};

struct MindLifeEvent {
    std::uint32_t id = 0;
    std::uint64_t tick = 0;
    std::string kind, provenance, other, action;
    float importance = 0, valence = 0;
    int chapter = 0;
    std::uint32_t ref = 0;
};

struct MindOther {
    std::int64_t id = -1;
    std::string name;
    float cooperation = 0.5f, reliability = 0.5f;
    float action_accuracy = -1, cooperation_accuracy = -1;  // -1 = no prediction resolved yet
    std::string predicted_action;
    int places_told = 0, false_beliefs = 0;
};

struct MindGoal {
    std::uint32_t id = 0;
    std::string kind, origin, action, other;
    std::uint64_t set = 0;
    float progress = 0;
    bool active = true, reached = false;
};

struct MindReflection {
    std::uint32_t id = 0;
    std::uint64_t tick = 0;
    std::string trigger, thought, question, hypothesis, goal, model, rejected_because;
    std::vector<std::uint32_t> context, cites;
    std::vector<std::string> effects, contamination;
    bool grounded = false, accepted = false;
};

struct MindImagined {
    std::uint64_t tick = 0;
    std::string chosen, alternative;
    float p_alternative = 0, regret = 0;
    bool resolved = false, came_true = false;
};

struct MindContradiction {
    std::uint64_t tick = 0;
    std::string belief;
    float believed = 0, observed = 0;
};

struct MindPrediction {
    std::uint64_t tick = 0;
    std::string action;
    float p = 0.5f, confidence = 0.5f;
    bool unknown = false, success = false;
};

struct MindDetail {
    std::int64_t id = -1;
    std::string name;
    float curiosity = 0, surprise = 0, reflection_pressure = 0;
    int aversive_days = 0;
    std::vector<std::pair<std::string, float>> interests, conduct;
    std::vector<MindAction> actions;
    int world_updates = 0, world_parameters = 0;
    float world_weight_norm = 0;
    float calibration_gain = 1, calibration_offset = 0, brier = 0, ece = 0;
    int predictions = 0, belief_revisions = 0, strategy_reviews = 0;
    std::vector<MindPrediction> recent_predictions;
    std::vector<MindHypothesis> hypotheses;
    std::vector<MindQuestion> questions;
    std::vector<MindLifeEvent> life;
    std::vector<MindOther> others;
    std::vector<MindGoal> goals;
    std::vector<MindImagined> imagined;
    std::vector<MindReflection> reflections;
    std::vector<MindContradiction> contradictions;
    std::vector<std::pair<std::string, int>> workspace_wins;
    std::string attention;
    float attention_schema_accuracy = -1;
};

}  // namespace ase::view
