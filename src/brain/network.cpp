#include "brain/network.hpp"

#include <algorithm>
#include <cmath>

#include "core/rng.hpp"

namespace ase {

void BrainSystem::configure(int hidden, int replay, bool action_heads) {
    hidden_ = static_cast<std::size_t>(std::max(1, hidden));
    heads_ = action_heads ? kActionCount : 1;
    params_ = kBrainInputs * hidden_ + hidden_ + heads_ * (hidden_ + 1);
    replay_cap_ = static_cast<std::size_t>(std::max(0, replay));
    const std::size_t n = size();
    arena_.assign(n * params_, 0.0f);
    replay_.assign(n * replay_cap_, ReplayItem{});
}

void BrainSystem::resize(std::size_t n) {
    if (params_ == 0) configure(static_cast<int>(hidden_), static_cast<int>(replay_cap_), heads_ > 1);
    arena_.resize(n * params_, 0.0f);
    stats_.resize(n);
    pending_.resize(n);
    replay_.resize(n * replay_cap_);
    replay_count_.resize(n, 0);
    replay_head_.resize(n, 0);
    history_.resize(n);
    last_state_.resize(n);
}

std::vector<float> BrainSystem::initial_params(std::uint64_t seed, float init_scale) const {
    std::vector<float> p(params_, 0.0f);
    Rng rng(seed, 0xB2A1);
    const float bound = init_scale * std::sqrt(6.0f / static_cast<float>(kBrainInputs));
    for (std::size_t i = 0; i < kBrainInputs * hidden_; ++i) p[i] = (rng.unit() * 2.0f - 1.0f) * bound;
    for (std::size_t h = 0; h < hidden_; ++h) p[b1() + h] = 0.01f;
    for (std::size_t i = 0; i < heads_ * hidden_; ++i) p[w2(0) + i] = (rng.unit() * 2.0f - 1.0f) * 0.01f;
    for (std::size_t k = 0; k < heads_; ++k) p[b2(k)] = 0.0f;
    return p;
}

std::size_t BrainSystem::head_of(const BrainInput& x) const {
    if (heads_ == 1) return 0;
    for (std::size_t k = 0; k < kActionCount; ++k)
        if (x[kStateFeatures + k] != 0.0f) return k;
    return 0;
}

void BrainSystem::init_agent(AgentId a, std::uint64_t seed, float init_scale) {
    auto init = initial_params(seed, init_scale);
    std::copy(init.begin(), init.end(), params(a).begin());
    stats_[a] = {};
    pending_[a] = {};
    replay_count_[a] = 0;
    replay_head_[a] = 0;
    history_[a].clear();
}

void BrainSystem::pre_activations(std::span<const float> p, const BrainInput& x, std::span<float> pre) const {
    std::copy_n(p.begin() + static_cast<std::ptrdiff_t>(b1()), hidden_, pre.begin());
    for (std::size_t j = 0; j < kBrainInputs; ++j) {
        if (x[j] == 0.0f) continue;
        const float* col = p.data() + w1(j, 0);
        for (std::size_t h = 0; h < hidden_; ++h) pre[h] += x[j] * col[h];
    }
}

void BrainSystem::hidden_activations(AgentId a, const BrainInput& x, std::span<float> out) const {
    pre_activations(params(a), x, out);
    for (auto& v : out) v = std::max(0.0f, v);
}

BrainSystem::LayerView BrainSystem::layers(AgentId a) const {
    const auto p = params(a);
    return {p.subspan(0, kBrainInputs * hidden_), p.subspan(b1(), hidden_), p.subspan(w2(0), heads_ * hidden_), p.subspan(b2(0), heads_),
            hidden_, heads_};
}

float BrainSystem::forward(AgentId a, const BrainInput& x) const {
    std::vector<float> q;
    forward_many(a, std::span<const BrainInput>(&x, 1), q);
    return q[0];
}

void BrainSystem::forward_many(AgentId a, std::span<const BrainInput> xs, std::vector<float>& q) const {
    const auto p = params(a);
    q.assign(xs.size(), 0.0f);
    if (xs.empty()) return;
    std::vector<float> base(p.begin() + static_cast<std::ptrdiff_t>(b1()), p.begin() + static_cast<std::ptrdiff_t>(w2(0)));
    const auto& first = xs[0];
    for (std::size_t j = 0; j < kStateFeatures; ++j) {
        const float v = first[j];
        if (v == 0.0f) continue;
        const float* col = p.data() + w1(j, 0);
        for (std::size_t h = 0; h < hidden_; ++h) base[h] += v * col[h];
    }
    std::vector<float> pre(hidden_);
    for (std::size_t c = 0; c < xs.size(); ++c) {
        std::copy(base.begin(), base.end(), pre.begin());
        for (std::size_t j = kStateFeatures; j < kBrainInputs; ++j) {
            const float v = xs[c][j];
            if (v == 0.0f) continue;
            const float* col = p.data() + w1(j, 0);
            for (std::size_t h = 0; h < hidden_; ++h) pre[h] += v * col[h];
        }
        const std::size_t k = head_of(xs[c]);
        float out = p[b2(k)];
        for (std::size_t h = 0; h < hidden_; ++h) out += p[w2(k) + h] * std::max(0.0f, pre[h]);
        q[c] = out;
    }
}

float BrainSystem::train(AgentId a, const BrainInput& x, float target, float lr, float td_clip, float weight_clip) {
    auto p = params(a);
    std::vector<float> pre(hidden_);
    pre_activations(p, x, pre);
    const std::size_t k = head_of(x);
    float q = p[b2(k)];
    for (std::size_t h = 0; h < hidden_; ++h) q += p[w2(k) + h] * std::max(0.0f, pre[h]);

    const float td = target - q;
    if (!std::isfinite(td)) return 0.0f;
    const float g = std::clamp(td, -td_clip, td_clip) * lr;
    double moved = 0.0;
    auto step = [&](std::size_t i, float delta) {
        const float before = p[i];
        p[i] = std::clamp(before + delta, -weight_clip, weight_clip);
        moved += std::abs(p[i] - before);
    };
    for (std::size_t h = 0; h < hidden_; ++h) {
        if (pre[h] <= 0.0f) continue;
        const float back = g * p[w2(k) + h];
        for (std::size_t j = 0; j < kBrainInputs; ++j)
            if (x[j] != 0.0f) step(w1(j, h), back * x[j]);
        step(b1() + h, back);
    }
    for (std::size_t h = 0; h < hidden_; ++h) step(w2(k) + h, g * std::max(0.0f, pre[h]));
    step(b2(k), g);

    auto& st = stats_[a];
    ++st.updates;
    st.last_td = td;
    st.td_ema = st.updates == 1 ? std::abs(td) : 0.95f * st.td_ema + 0.05f * std::abs(td);
    st.total_abs_delta += moved;
    return td;
}

void BrainSystem::remember(AgentId a, const BrainInput& x, float target) {
    if (replay_cap_ == 0) return;
    auto& head = replay_head_[a];
    auto& count = replay_count_[a];
    replay_[a * replay_cap_ + head] = ReplayItem{x, target};
    head = static_cast<std::uint16_t>((head + 1) % replay_cap_);
    count = static_cast<std::uint16_t>(std::min<std::size_t>(count + 1, replay_cap_));
}

void BrainSystem::replay_one(AgentId a, float lr, float td_clip, float weight_clip) {
    const auto count = replay_count_[a];
    if (count == 0) return;
    const std::size_t oldest = (replay_head_[a] + replay_cap_ - count) % replay_cap_;
    const std::size_t pick = (oldest + stats_[a].updates % count) % replay_cap_;
    const auto item = replay_[a * replay_cap_ + pick];
    train(a, item.x, item.target, lr, td_clip, weight_clip);
}

float BrainSystem::norm(AgentId a) const {
    double s = 0.0;
    for (float w : params(a)) s += static_cast<double>(w) * w;
    return static_cast<float>(std::sqrt(s));
}

float BrainSystem::drift(AgentId a, std::uint64_t seed, float init_scale) const {
    const auto init = initial_params(seed, init_scale);
    const auto p = params(a);
    double s = 0.0;
    for (std::size_t i = 0; i < params_; ++i) {
        const double d = static_cast<double>(p[i]) - init[i];
        s += d * d;
    }
    return static_cast<float>(std::sqrt(s));
}

std::size_t BrainSystem::bytes() const {
    return arena_.size() * sizeof(float) + replay_.size() * sizeof(ReplayItem) + pending_.size() * sizeof(BrainTransition) +
           stats_.size() * sizeof(BrainStats);
}

}  // namespace ase
