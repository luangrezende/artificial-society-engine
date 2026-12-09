#include <algorithm>
#include <cmath>
#include <numbers>

#include "psyche/psyche.hpp"

namespace ase {

namespace {
float sigmoid(float z) { return 1.0f / (1.0f + std::exp(-std::clamp(z, -30.0f, 30.0f))); }
float logit(float p) {
    p = std::clamp(p, 1e-4f, 1.0f - 1e-4f);
    return std::log(p / (1.0f - p));
}
float dot(const std::array<float, kContextFeatures>& w, const ContextVector& x) {
    float z = 0.0f;
    for (std::size_t i = 0; i < kContextFeatures; ++i) z += w[i] * x[i];
    return z;
}
constexpr float kWeightClip = 6.0f;
}  // namespace

const char* to_string(Provenance p) {
    switch (p) {
        case Provenance::Lived: return "lived";
        case Provenance::Told: return "told";
        case Provenance::Inferred: return "inferred";
        case Provenance::Imagined: return "imagined";
        case Provenance::Reflected: return "reflected";
    }
    return "?";
}

const char* context_feature_name(std::size_t i) {
    static constexpr const char* names[kContextFeatures] = {
        "bias", "night", "hungry", "thirsty", "tired", "crowded", "alone", "target_trusted",
        "target_unknown", "low_health", "food", "water", "wood", "stone", "fiber", "carrying"};
    return i < kContextFeatures ? names[i] : "?";
}

Domain domain_of(ActionType a) {
    switch (a) {
        case ActionType::Explore: case ActionType::Gather: case ActionType::MoveTo: case ActionType::Plant: return Domain::Nature;
        case ActionType::Talk: case ActionType::ShareInfo: case ActionType::ProposeTrade: case ActionType::AcceptTrade:
        case ActionType::RejectTrade: case ActionType::Give: case ActionType::AskHelp: case ActionType::FormGroup:
        case ActionType::JoinGroup: case ActionType::LeaveGroup: case ActionType::PairUp:
            return Domain::Social;
        case ActionType::Build: case ActionType::BuildRoad: case ActionType::Deposit: case ActionType::Take: return Domain::Craft;
        default: return Domain::SelfCare;
    }
}

const char* to_string(Domain d) {
    switch (d) {
        case Domain::Nature: return "nature";
        case Domain::Social: return "social";
        case Domain::Craft: return "craft";
        case Domain::SelfCare: return "self_care";
        case Domain::Count: break;
    }
    return "?";
}

const char* to_string(HypothesisStatus s) {
    switch (s) {
        case HypothesisStatus::Proposed: return "proposed";
        case HypothesisStatus::Supported: return "supported";
        case HypothesisStatus::Refuted: return "refuted";
        case HypothesisStatus::Abandoned: return "abandoned";
        case HypothesisStatus::Untestable: return "untestable";
    }
    return "?";
}

const char* to_string(QuestionTopic t) {
    switch (t) {
        case QuestionTopic::Outcome: return "outcome";
        case QuestionTopic::Person: return "person";
        case QuestionTopic::Death: return "death";
        case QuestionTopic::Self: return "self";
        case QuestionTopic::Nature: return "nature";
        case QuestionTopic::Language: return "language";
    }
    return "?";
}

const char* to_string(LifeEventKind k) {
    static constexpr const char* names[] = {
        "first_success", "first_failure", "discovery", "bonded", "child_born", "kin_died", "saw_death", "gift_received",
        "help_refused", "help_received", "joined_group", "founded_group", "built", "learned_from_other", "taught_other",
        "contradiction", "hypothesis_supported", "hypothesis_refuted", "goal_set", "goal_reached", "goal_abandoned",
        "reflection", "hardship", "came_of_age", "surprise"};
    static_assert(std::size(names) == static_cast<std::size_t>(LifeEventKind::Count));
    return k < LifeEventKind::Count ? names[static_cast<std::size_t>(k)] : "?";
}

const char* to_string(GoalKind g) {
    switch (g) {
        case GoalKind::Master: return "master";
        case GoalKind::Investigate: return "investigate";
        case GoalKind::Bond: return "bond";
        case GoalKind::Provide: return "provide";
        case GoalKind::Explore: return "explore";
        case GoalKind::Count: break;
    }
    return "?";
}

const char* to_string(WorkspaceContent c) {
    switch (c) {
        case WorkspaceContent::Need: return "need";
        case WorkspaceContent::Surprise: return "surprise";
        case WorkspaceContent::Social: return "social";
        case WorkspaceContent::Goal: return "goal";
        case WorkspaceContent::Curiosity: return "curiosity";
        case WorkspaceContent::Count: break;
    }
    return "none";
}

float overall_success_rate(const WorldModel& m) {
    float all_succ = 0.0f, all_fail = 0.0f;
    for (std::size_t k = 0; k < kActionCount; ++k) {
        all_succ += m.succ[k];
        all_fail += m.fail[k];
    }
    return (all_succ + 1.0f) / (all_succ + all_fail + 2.0f);
}

float predict_success(const WorldModel& m, ActionType a, const ContextVector& x) { return predict_success(m, a, x, overall_success_rate(m)); }

float predict_success(const WorldModel& m, ActionType a, const ContextVector& x, float general) {
    constexpr float kPriorStrength = 2.0f;
    const auto i = static_cast<std::size_t>(a);
    // An action with little experience starts from how the agent's own attempts usually go, not from a coin flip.
    const float prior = (m.succ[i] + kPriorStrength * general) / (m.succ[i] + m.fail[i] + kPriorStrength);
    float z = logit(prior);
    // Centred features: absence pushes as much as presence, so the prior stays the average over contexts.
    for (std::size_t k = 1; k < kContextFeatures; ++k) z += m.w_success[i][k] * (x[k] - 0.5f);
    return sigmoid(z);
}

float predict_amount(const WorldModel& m, ActionType a, const ContextVector& x) {
    return std::clamp(dot(m.w_amount[static_cast<std::size_t>(a)], x), 0.0f, 1.0f);
}

void learn_outcome(WorldModel& m, ActionType a, const ContextVector& x, bool success, float amount, float lr) {
    constexpr float kForget = 0.98f;      // old outcomes fade, so the prior follows a world (and a self) that changes
    constexpr float kContextRate = 0.3f;  // context weights learn slower than the prior: they only explain its residual
    constexpr float kShrink = 0.0002f;     // L2 pull to zero keeps a context effect only while the data keep supporting it
    const auto i = static_cast<std::size_t>(a);
    const float err_s = (success ? 1.0f : 0.0f) - predict_success(m, a, x);
    const float err_a = std::clamp(amount, 0.0f, 1.0f) - dot(m.w_amount[i], x);
    for (std::size_t k = 0; k < kContextFeatures; ++k) {
        if (k > 0) {
            const float w = m.w_success[i][k];
            m.w_success[i][k] = std::clamp(w + lr * kContextRate * err_s * (x[k] - 0.5f) - kShrink * w, -kWeightClip, kWeightClip);
        }
        m.w_amount[i][k] = std::clamp(m.w_amount[i][k] + lr * err_a * x[k], -kWeightClip, kWeightClip);
    }
    m.succ[i] = m.succ[i] * kForget + (success ? 1.0f : 0.0f);
    m.fail[i] = m.fail[i] * kForget + (success ? 0.0f : 1.0f);
    ++m.experiences[i];
    ++m.updates;
}

float calibrated_confidence(const Calibration& c, float p_success) {
    const float raw = std::max(p_success, 1.0f - p_success);
    return std::clamp(sigmoid(c.gain * logit(raw) + c.offset), 0.01f, 0.99f);
}

void learn_calibration(Calibration& c, float raw_confidence, bool correct, float lr) {
    const float z = logit(raw_confidence);
    const float q = sigmoid(c.gain * z + c.offset);
    const float err = (correct ? 1.0f : 0.0f) - q;
    c.gain = std::clamp(c.gain + lr * err * z, 0.05f, 5.0f);
    c.offset = std::clamp(c.offset + lr * err, -3.0f, 3.0f);
}

float record_error(DomainProgress& d, float abs_error) {
    d.errors[d.head] = abs_error;
    d.head = static_cast<std::uint8_t>((d.head + 1) % d.errors.size());
    if (d.count < d.errors.size()) ++d.count;
    if (d.count < 8) {
        d.learning_progress = 0.0f;
        return 0.0f;
    }
    const std::size_t half = d.count / 2;
    float sum[2] = {0.0f, 0.0f}, sq[2] = {0.0f, 0.0f};
    for (std::size_t k = 0; k < 2 * half; ++k) {
        // k = 0 is the newest entry; window 0 is the recent half.
        const float e = d.errors[(d.head + d.errors.size() - 1 - k) % d.errors.size()];
        const std::size_t w = k < half ? 0 : 1;
        sum[w] += e;
        sq[w] += e * e;
    }
    const auto n = static_cast<float>(half);
    const float recent = sum[0] / n, older = sum[1] / n;
    const float var = std::max(0.0f, sq[0] / n - recent * recent) + std::max(0.0f, sq[1] / n - older * older);
    // Raw differences between noisy windows are positive half the time; only change beyond two standard errors
    // counts as progress, so unpredictable outcomes stop paying (the "noisy TV" problem).
    const float margin = 2.0f * std::sqrt(var / n);
    const float diff = older - recent;
    d.learning_progress = std::abs(diff) > margin ? diff - std::copysign(margin, diff) : 0.0f;
    return d.learning_progress;
}

float hypothesis_confidence(const Hypothesis& h) {
    // Beta(1,1) posteriors per condition, normal approximation of the difference of means.
    const float a0 = h.succ[0] + 1.0f, b0 = h.fail[0] + 1.0f, a1 = h.succ[1] + 1.0f, b1 = h.fail[1] + 1.0f;
    const float m0 = a0 / (a0 + b0), m1 = a1 / (a1 + b1);
    const float v0 = a0 * b0 / ((a0 + b0) * (a0 + b0) * (a0 + b0 + 1.0f));
    const float v1 = a1 * b1 / ((a1 + b1) * (a1 + b1) * (a1 + b1 + 1.0f));
    const float diff = h.predicts_lower_when_present ? m0 - m1 : m1 - m0;
    const float z = diff / std::sqrt(v0 + v1 + 1e-6f);
    return 0.5f * std::erfc(-z / std::numbers::sqrt2_v<float>);
}

float brier_score(const std::deque<PredictionRecord>& r) {
    if (r.empty()) return 0.0f;
    float sum = 0.0f;
    for (const auto& p : r) {
        const float y = p.success ? 1.0f : 0.0f;
        sum += (p.p_success - y) * (p.p_success - y);
    }
    return sum / static_cast<float>(r.size());
}

float expected_calibration_error(const std::deque<PredictionRecord>& r, int bins) {
    if (r.empty() || bins < 1) return 0.0f;
    std::vector<float> conf(static_cast<std::size_t>(bins)), acc(static_cast<std::size_t>(bins));
    std::vector<int> n(static_cast<std::size_t>(bins));
    for (const auto& p : r) {
        const bool correct = (p.p_success >= 0.5f) == p.success;
        auto b = static_cast<std::size_t>(std::clamp(static_cast<int>(p.confidence * static_cast<float>(bins)), 0, bins - 1));
        conf[b] += p.confidence;
        acc[b] += correct ? 1.0f : 0.0f;
        ++n[b];
    }
    float ece = 0.0f;
    for (std::size_t b = 0; b < n.size(); ++b)
        if (n[b] > 0) ece += static_cast<float>(n[b]) * std::abs(acc[b] / static_cast<float>(n[b]) - conf[b] / static_cast<float>(n[b]));
    return ece / static_cast<float>(r.size());
}

}  // namespace ase
