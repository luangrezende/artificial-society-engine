#include "genesis/mind.hpp"

#include <algorithm>
#include <cmath>

namespace ase::genesis {

namespace {

constexpr std::array<std::string_view, static_cast<std::size_t>(Method::Count)> kMethodNames{
    "look", "heft", "bend", "soak", "burn", "load", "structure", "exposure", "told", "watched"};
constexpr std::array<const char*, kStructFeatures> kStructNames{
    "bias", "upright", "flat_raised", "on_upright", "on_flat", "neighbours", "bridges", "tied", "load_ratio",
    "stiffness", "height"};
constexpr std::array<const char*, kShelterFeatures> kShelterNames{"bias",  "covered", "cover_perm",
                                                                  "sides", "cover_insul", "fire"};
constexpr std::array<std::string_view, static_cast<std::size_t>(EpisodeKind::Count)> kEpisodeNames{
    "discovery", "misconception", "collapse", "soaked", "cold", "told_by", "taught", "hypothesis", "changed_mind",
    "fire", "mixed", "contradicted"};

float sigmoid(float z) { return 1.0f / (1.0f + std::exp(-std::clamp(z, -30.0f, 30.0f))); }

template <std::size_t N>
float dot(const std::array<float, N>& a, const std::array<float, N>& b) {
    float s = 0.0f;
    for (std::size_t i = 0; i < N; ++i) s += a[i] * b[i];
    return s;
}

}  // namespace

std::string_view method_name(Method m) {
    return m < Method::Count ? kMethodNames[static_cast<std::size_t>(m)] : std::string_view{"?"};
}
const char* struct_feature_name(std::size_t i) { return i < kStructFeatures ? kStructNames[i] : "?"; }
const char* shelter_feature_name(std::size_t i) { return i < kShelterFeatures ? kShelterNames[i] : "?"; }
std::string_view episode_name(EpisodeKind k) {
    return k < EpisodeKind::Count ? kEpisodeNames[static_cast<std::size_t>(k)] : std::string_view{"?"};
}
std::string_view goal_name(GoalKind g) {
    switch (g) {
        case GoalKind::StayDry: return "stay_dry";
        case GoalKind::StayWarm: return "stay_warm";
        case GoalKind::Count: break;
    }
    return "?";
}
std::string_view arm_name(Arm a) {
    switch (a) {
        case Arm::Learning: return "learning";
        case Arm::Frozen: return "frozen";
        case Arm::Recipe: return "recipe";
    }
    return "?";
}

float StabilityModel::predict(const StructFeatures& x) const { return sigmoid(dot(w, x)); }

void StabilityModel::learn(const StructFeatures& x, float label, float weight, float lr) {
    const float p = predict(x);
    const float pc = std::clamp(p, 1e-4f, 1.0f - 1e-4f);
    const float loss = -(label * std::log(pc) + (1.0f - label) * std::log(1.0f - pc));
    loss_ema += 0.1f * (loss - loss_ema);
    const float g = (label - p) * weight * lr;
    for (std::size_t i = 0; i < kStructFeatures; ++i) w[i] = std::clamp(w[i] + g * x[i], -8.0f, 8.0f);
    ++updates;
}

float ShelterModel::wet(const ShelterFeatures& x) const { return std::clamp(dot(w_wet, x), 0.0f, 1.5f); }
float ShelterModel::cold(const ShelterFeatures& x) const { return std::clamp(dot(w_cold, x), 0.0f, 1.5f); }

void ShelterModel::learn(const ShelterFeatures& x, float wet_rate, float cold_level, float lr) {
    // A negative wet rate means it was not raining: nothing was learned about rain.
    const float ew = wet_rate < 0.0f ? 0.0f : wet_rate - dot(w_wet, x);
    const float ec = cold_level - dot(w_cold, x);
    if (wet_rate >= 0.0f) wet_err_ema += 0.05f * (std::abs(ew) - wet_err_ema);
    cold_err_ema += 0.05f * (std::abs(ec) - cold_err_ema);
    for (std::size_t i = 0; i < kShelterFeatures; ++i) {
        w_wet[i] = std::clamp(w_wet[i] + lr * ew * x[i], -3.0f, 3.0f);
        w_cold[i] = std::clamp(w_cold[i] + lr * ec * x[i], -3.0f, 3.0f);
    }
    ++updates;
}

TrustIn& Individual::trust_in(AgentId other) {
    for (TrustIn& t : trust)
        if (t.other == other) return t;
    trust.push_back(TrustIn{.other = other});
    return trust.back();
}

void Individual::remember(Tick now, EpisodeKind kind, Provenance prov, float importance, float valence, AgentId other,
                          Matter m, Property p, float value, std::uint32_t ref) {
    Episode e;
    e.id = new_id();
    e.tick = now;
    e.kind = kind;
    e.provenance = prov;
    e.other = other;
    e.matter = m;
    e.property = p;
    e.value = value;
    e.importance = importance;
    e.valence = valence;
    e.ref = ref;
    life.push_back(e);
    // Autobiography keeps every important event and forgets the least important old ones beyond 400.
    if (life.size() > 400) {
        auto weakest = std::min_element(life.begin(), life.end() - 50, [](const Episode& a, const Episode& b) {
            return a.importance < b.importance;
        });
        life.erase(weakest);
    }
}

float update_belief(Belief& b, float value, float noise_var, Provenance prov, Tick now) {
    const float before = b.var;
    const float r = std::max(noise_var, 1e-5f);
    const float k = b.var / (b.var + r);
    b.mean = std::clamp(b.mean + k * (std::clamp(value, 0.0f, 1.0f) - b.mean), 0.0f, 1.0f);
    // Real pieces vary, so certainty about a kind of matter never goes below a floor.
    b.var = std::max(b.var * (1.0f - k), 0.0008f);
    ++b.n;
    b.provenance |= static_cast<std::uint8_t>(1u << static_cast<unsigned>(prov));
    if (b.first == kNever) b.first = now;
    b.last = now;
    return before - b.var;
}

float wellbeing(const Individual& p) {
    const Body& b = p.body;
    const Values& v = p.values;
    const float survival = (1.0f - b.hunger) + (1.0f - b.thirst) + b.health * 2.0f;
    const float safety = (1.0f - b.wet) * 0.5f + b.health * 0.5f;
    const float comfort = b.warmth * 0.6f + b.energy * 0.4f;
    return survival * 0.5f + v.safety * safety + v.comfort * comfort;
}

float mean_belief_var(const Individual& p) {
    float s = 0.0f;
    for (const auto& row : p.beliefs)
        for (const Belief& b : row) s += b.var;
    return s / static_cast<float>(kMatterCount * kPropertyCount);
}

float belief_error(const Individual& p, int* pairs) {
    float err = 0.0f;
    int n = 0;
    for (std::size_t m = 0; m < kMatterCount; ++m)
        for (std::size_t q = 0; q < kPropertyCount; ++q)
            if (p.beliefs[m][q].n > 0) {
                err += std::abs(p.beliefs[m][q].mean - typical(static_cast<Matter>(m))[q]);
                ++n;
            }
    if (pairs) *pairs = n;
    return n ? err / static_cast<float>(n) : 0.0f;
}

void drift(Individual& p, float Personality::*trait, float delta) {
    const float base = p.temperament.*trait;
    p.personality.*trait = std::clamp(p.personality.*trait + delta, std::max(0.0f, base - 0.3f), std::min(1.0f, base + 0.3f));
}

}  // namespace ase::genesis
