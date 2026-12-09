#include "brain/policy.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>

namespace ase {

namespace {

constexpr std::size_t kActionBase = kStateFeatures;
constexpr std::size_t kResourceBase = kActionBase + kActionCount;
constexpr std::size_t kTargetBase = kResourceBase + kResourceCount + 1;
constexpr std::size_t kMotiveBase = kStateFeatures - 3 - kDriveCount;

float unit(float x, float scale) { return std::clamp(x / scale, 0.0f, 1.0f); }

}  // namespace

void encode_state(const AgentObservation& o, const DriveArray& motives, std::span<float, kStateFeatures> out) {
    std::fill(out.begin(), out.end(), 0.0f);
    std::size_t i = 0;
    for (float n : {o.needs.hunger, o.needs.thirst, o.needs.fatigue, o.needs.loneliness, o.needs.safety}) out[i++] = unit(n, 100.0f);
    out[i++] = unit(o.health, 100.0f);
    const auto& e = o.emotions;
    for (float v : {e.happiness, e.fear, e.stress, e.anger, e.frustration, e.satisfaction}) out[i++] = std::clamp(v, 0.0f, 1.0f);
    for (std::size_t r = 0; r < kResourceCount; ++r) out[i++] = unit(o.inventory[r], 10.0f);
    out[i++] = o.night ? 1.0f : 0.0f;
    const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(o.hour) / 24.0f;
    out[i++] = std::sin(angle);
    out[i++] = std::cos(angle);
    out[i++] = o.homeless ? 1.0f : 0.0f;
    out[i++] = unit(static_cast<float>(o.agents.size()), 6.0f);
    out[i++] = unit(static_cast<float>(std::count_if(o.agents.begin(), o.agents.end(), [](const SeenAgent& s) { return s.known; })), 6.0f);
    out[i++] = o.pending ? 1.0f : 0.0f;
    out[i++] = o.storehouse_known ? 1.0f : 0.0f;
    out[i++] = o.water_reachable ? 1.0f : 0.0f;
    for (std::size_t r = 0; r < kResourceCount; ++r)
        out[i++] = std::find(o.gatherable.begin(), o.gatherable.end(), static_cast<Resource>(r)) != o.gatherable.end() ? 1.0f : 0.0f;
    // What exploring produces is knowing where things are; without it in the state, no horizon can show its value.
    int resource_places = 0;
    for (Resource r : {Resource::Food, Resource::Water}) {
        int known = 0, nearest = 1 << 20;
        for (const auto& p : o.places)
            if (p.kind == PlaceKind::Resource && p.resource == r && p.amount > 0) {
                ++known;
                nearest = std::min(nearest, p.distance);
            }
        out[i++] = unit(static_cast<float>(known), 4.0f);
        out[i++] = known > 0 ? unit(static_cast<float>(nearest), 40.0f) : 1.0f;
    }
    for (const auto& p : o.places) resource_places += p.kind == PlaceKind::Resource && p.amount > 0;
    out[i++] = unit(static_cast<float>(resource_places), 8.0f);
    assert(i == kMotiveBase);
    for (float w : motives) out[i++] = w;
    out[i++] = o.stage == LifeStage::Child || o.stage == LifeStage::Infant ? 1.0f : 0.0f;
    out[i++] = o.partner != kNoAgent ? 1.0f : 0.0f;
    out[i++] = o.pregnant ? 1.0f : 0.0f;
    assert(i == kStateFeatures);
}

BrainInput encode(std::span<const float, kStateFeatures> state, const Decision& d, const AgentObservation& o) {
    BrainInput x{};
    std::copy(state.begin(), state.end(), x.begin());
    x[kActionBase + static_cast<std::size_t>(d.action)] = 1.0f;
    Resource r = d.resource != Resource::Count ? d.resource : d.request_resource;
    x[kResourceBase + (r == Resource::Count ? kResourceCount : idx(r))] = 1.0f;
    if (d.target != kNoAgent) {
        x[kTargetBase] = 1.0f;
        for (const auto& s : o.agents)
            if (s.id == d.target) {
                x[kTargetBase + 1] = std::clamp(s.trust, -1.0f, 1.0f);
                x[kTargetBase + 2] = std::clamp(s.affinity, -1.0f, 1.0f);
            }
    }
    return x;
}

NeuralChoice choose(const BrainSystem& brains, AgentId a, const AgentObservation& o, const DriveArray& motives,
                    const Genome& g, std::span<const Option> options, const BrainConfig& cfg, Rng& rng) {
    NeuralChoice c;
    if (options.empty()) return c;
    std::array<float, kStateFeatures> state{};
    encode_state(o, motives, state);
    std::vector<BrainInput> xs;
    xs.reserve(options.size());
    for (const auto& op : options) xs.push_back(encode(state, op.decision, o));
    brains.forward_many(a, xs, c.q);
    c.best_q = *std::max_element(c.q.begin(), c.q.end());

    c.score.resize(options.size());
    const float influence = cfg.influence * g.learning_trust / 0.5f;
    for (std::size_t i = 0; i < options.size(); ++i)
        c.score[i] = options[i].instinct + motive_bias(motives, options[i].decision.action) + influence * c.q[i];
    const float top = *std::max_element(c.score.begin(), c.score.end());
    const float tau = std::max(0.005f, g.exploration);
    std::vector<double> p(options.size());
    double total = 0.0;
    for (std::size_t i = 0; i < options.size(); ++i) total += p[i] = std::exp(static_cast<double>((c.score[i] - top) / tau));
    double expected = 0.0;
    for (std::size_t i = 0; i < options.size(); ++i) expected += p[i] * c.q[i];
    c.expected_q = static_cast<float>(expected / total);
    double pick = static_cast<double>(rng.unit()) * total;
    c.index = options.size() - 1;
    for (std::size_t i = 0; i < options.size(); ++i) {
        pick -= p[i];
        if (pick <= 0.0) { c.index = i; break; }
    }
    c.x = xs[c.index];
    return c;
}

void take_perspective(BrainInput& x, const DriveArray& own) {
    std::copy(own.begin(), own.end(), x.begin() + static_cast<std::ptrdiff_t>(kMotiveBase));
}

float forfeited_value(const BrainStats& st, const BrainConfig& cfg) {
    if (!cfg.average_reward || st.hours_ema <= 0.0f) return 0.0f;
    return -(st.reward_ema / st.hours_ema) * cfg.half_life_hours / std::numbers::ln2_v<float>;
}

std::uint64_t brain_seed(std::uint64_t world_seed, AgentId a) { return mix_seed(world_seed, 0xB4A1'0000'0000ull ^ a); }

float learning_rate(const Genome& g, float age_years) { return g.learning_rate * stage_plasticity(g, age_years); }

float time_discount(const BrainConfig& cfg, Tick elapsed) {
    if (cfg.half_life_hours <= 0.0f) return 0.0f;
    const float hours = static_cast<float>(elapsed) / static_cast<float>(kTicksPerHour);
    return std::exp2(-hours / cfg.half_life_hours);
}

void open_transition(BrainSystem& brains, AgentId a, const BrainInput& x, Tick now) {
    auto& p = brains.pending(a);
    p.x = x;
    p.reward = 0.0f;
    p.opened = now;
    p.active = true;
}

void add_reward(BrainSystem& brains, AgentId a, float utility) {
    auto& p = brains.pending(a);
    if (p.active && std::isfinite(utility)) p.reward += utility;
}

void close_transition(BrainSystem& brains, AgentId a, float next_value, bool terminal, float lr, const BrainConfig& cfg, Tick now) {
    auto& p = brains.pending(a);
    if (!p.active) return;
    p.active = false;
    auto& st = brains.stats(a);
    const Tick elapsed = now - std::min(now, p.opened);
    const float hours = static_cast<float>(elapsed) / static_cast<float>(kTicksPerHour);
    float reward = p.reward;
    if (cfg.average_reward && st.hours_ema > 0.0f) reward -= st.reward_ema / st.hours_ema * hours;
    st.reward_ema = 0.95f * st.reward_ema + 0.05f * p.reward;
    st.hours_ema = 0.95f * st.hours_ema + 0.05f * hours;
    if (!cfg.learning) return;
    const float target = reward + (terminal ? 0.0f : time_discount(cfg, elapsed) * next_value);
    brains.train(a, p.x, target, lr, cfg.td_clip, cfg.weight_clip);
    brains.remember(a, p.x, target);
    brains.replay_one(a, lr, cfg.td_clip, cfg.weight_clip);
}

void sample_history(BrainSystem& brains, AgentId a, std::uint32_t day, std::uint64_t seed, const BrainConfig& cfg) {
    if (cfg.history_days <= 0) return;
    const auto& st = brains.stats(a);
    auto& h = brains.history()[a];
    h.push_back(BrainSample{day, brains.norm(a), brains.drift(a, seed, cfg.init_scale), st.td_ema, st.reward_ema, st.updates});
    while (h.size() > static_cast<std::size_t>(cfg.history_days)) h.pop_front();
}

}  // namespace ase
