#include "motivation/motivation.hpp"

#include <algorithm>
#include <cmath>

#include "core/rng.hpp"
#include "population/population.hpp"

namespace ase {

namespace {

constexpr std::array<std::string_view, kDriveCount> kDriveNames = {
    "survival", "comfort", "wealth", "knowledge", "belonging", "family", "altruism", "achievement"};

float centred(const Personality& p, Trait t) { return p.get(t) - 0.5f; }

float mean(const DriveArray& w) {
    float s = 0.0f;
    for (float x : w) s += x;
    return s / static_cast<float>(kDriveCount);
}

}  // namespace

std::string_view drive_name(Drive d) { return kDriveNames[idx(d)]; }

std::optional<Drive> parse_drive(std::string_view s) {
    for (std::size_t i = 0; i < kDriveCount; ++i)
        if (kDriveNames[i] == s) return static_cast<Drive>(i);
    return std::nullopt;
}

DriveArray set_point_from_personality(const Personality& p) {
    DriveArray w{};
    w[idx(Drive::Survival)] = 0.5f + 0.3f * centred(p, Trait::Neuroticism) - 0.2f * centred(p, Trait::RiskTolerance);
    w[idx(Drive::Comfort)] = 0.5f - 0.3f * centred(p, Trait::Conscientiousness) - 0.2f * centred(p, Trait::Ambition);
    w[idx(Drive::Wealth)] = 0.5f + 0.4f * centred(p, Trait::Ambition) - 0.2f * centred(p, Trait::Agreeableness);
    w[idx(Drive::Knowledge)] = 0.5f + 0.4f * centred(p, Trait::Curiosity) + 0.2f * centred(p, Trait::Openness);
    w[idx(Drive::Belonging)] = 0.5f + 0.4f * centred(p, Trait::Extraversion) + 0.1f * centred(p, Trait::Trust);
    w[idx(Drive::Family)] = 0.5f + 0.3f * centred(p, Trait::Agreeableness) + 0.1f * centred(p, Trait::Empathy);
    w[idx(Drive::Altruism)] = 0.5f + 0.4f * centred(p, Trait::Empathy) + 0.2f * centred(p, Trait::Agreeableness);
    w[idx(Drive::Achievement)] = 0.5f + 0.3f * centred(p, Trait::Ambition) + 0.2f * centred(p, Trait::Conscientiousness);
    return w;
}

void normalize(DriveArray& w, const MotiveConfig& cfg) {
    for (int pass = 0; pass < 3; ++pass) {
        const float m = mean(w);
        if (m <= 0.0f) {
            w.fill(kMeanWeight);
            return;
        }
        for (float& x : w) x = std::clamp(x * (kMeanWeight / m), cfg.min_weight, cfg.max_weight);
    }
}

Motives motives_from_set_point(DriveArray set_point, const MotiveConfig& cfg) {
    normalize(set_point, cfg);
    Motives m;
    m.set_point = set_point;
    m.weight = set_point;
    return m;
}

Motives founder_motives(const Personality& p, Rng& rng, const MotiveConfig& cfg) {
    DriveArray sp = set_point_from_personality(p);
    for (std::size_t d = 0; d < kDriveCount; ++d) sp[d] += cfg.initial_bias[d] + (rng.unit() - 0.5f) * 0.2f;
    return motives_from_set_point(sp, cfg);
}

Motives child_motives(const Personality& child, const Motives* mother, const Motives* father, Rng& rng, const MotiveConfig& cfg) {
    DriveArray sp = set_point_from_personality(child);
    const int parents = (mother ? 1 : 0) + (father ? 1 : 0);
    for (std::size_t d = 0; d < kDriveCount; ++d) {
        if (parents > 0) {
            float inherited = ((mother ? mother->set_point[d] : 0.0f) + (father ? father->set_point[d] : 0.0f)) / static_cast<float>(parents);
            sp[d] = 0.5f * sp[d] + 0.5f * inherited;
        }
        sp[d] += (rng.unit() - 0.5f) * 0.16f;
    }
    return motives_from_set_point(sp, cfg);
}

float personal_utility(const Motives& m, const RewardVector& r) {
    float u = 0.0f;
    for (std::size_t d = 0; d < kDriveCount; ++d) u += m.weight[d] * r.v[d];
    return u / kMeanWeight;
}

float lived_utility(const Motives& m, const RewardVector& r, const MotiveConfig& cfg) {
    return personal_utility(m, r) + cfg.body_weight * r[Drive::Survival];
}

void experience(Motives& m, const RewardVector& r) {
    for (std::size_t d = 0; d < kDriveCount; ++d) {
        if (r.v[d] == 0.0f) continue;
        m.salience[d] += std::abs(r.v[d]);
        m.received[d] = 0.9f * m.received[d] + 0.1f * r.v[d];
    }
}

void socialize(Motives& listener, const Motives& speaker, float agreeableness, float trust, const MotiveConfig& cfg) {
    const float k = cfg.social_rate * std::clamp(agreeableness, 0.0f, 1.0f) * std::clamp(trust, 0.0f, 1.0f);
    if (k <= 0.0f) return;
    for (std::size_t d = 0; d < kDriveCount; ++d) listener.social_pull[d] += k * (speaker.weight[d] - listener.weight[d]);
}

void upbringing(Motives& child, const Motives& parent, int parents, const MotiveConfig& cfg) {
    const float k = cfg.upbringing_rate / static_cast<float>(std::max(1, parents));
    for (std::size_t d = 0; d < kDriveCount; ++d) child.social_pull[d] += k * (parent.weight[d] - child.weight[d]);
}

void daily_update(Motives& m, const MotiveConfig& cfg) {
    float total = 0.0f;
    for (float s : m.salience) total += s;
    const float engaged = std::min(1.0f, total);
    const DriveArray before = m.weight;
    for (std::size_t d = 0; d < kDriveCount; ++d) {
        const float share = total > 0.0f ? m.salience[d] / total : 1.0f / static_cast<float>(kDriveCount);
        float delta = cfg.salience_rate * engaged * (share - 1.0f / static_cast<float>(kDriveCount)) * static_cast<float>(kDriveCount) * kMeanWeight
                    + cfg.relax_rate * (m.set_point[d] - m.weight[d])
                    + m.social_pull[d];
        if (!std::isfinite(delta)) delta = 0.0f;
        m.weight[d] = std::clamp(m.weight[d] + delta, cfg.min_weight, cfg.max_weight);
    }
    normalize(m.weight, cfg);
    for (std::size_t d = 0; d < kDriveCount; ++d)
        m.weight[d] = std::clamp(m.weight[d], before[d] - cfg.max_daily_change, before[d] + cfg.max_daily_change);
    m.salience.fill(0.0f);
    m.social_pull.fill(0.0f);
}

void push_history(std::deque<MotiveSample>& h, std::uint32_t day, const Motives& m, const MotiveConfig& cfg) {
    if (cfg.history_days <= 0) return;
    MotiveSample s;
    s.day = day;
    for (std::size_t d = 0; d < kDriveCount; ++d)
        s.weight[d] = static_cast<std::uint8_t>(std::clamp(std::lround(m.weight[d] * 200.0f), 0L, 255L));
    h.push_back(s);
    while (h.size() > static_cast<std::size_t>(cfg.history_days)) h.pop_front();
}

const RewardVector& expected_reward(ActionType a) {
    static const std::array<RewardVector, kActionCount> table = [] {
        std::array<RewardVector, kActionCount> t{};
        auto at = [&t](ActionType x) -> RewardVector& { return t[static_cast<std::size_t>(x)]; };
        at(ActionType::Idle).with(Drive::Comfort, 0.1f);
        at(ActionType::Explore).with(Drive::Knowledge, 0.5f);
        at(ActionType::Gather).with(Drive::Wealth, 0.3f);
        at(ActionType::Eat).with(Drive::Survival, 0.5f);
        at(ActionType::Drink).with(Drive::Survival, 0.5f);
        at(ActionType::Rest).with(Drive::Comfort, 0.3f);
        at(ActionType::Sleep).with(Drive::Comfort, 0.3f);
        at(ActionType::Talk).with(Drive::Belonging, 0.5f);
        at(ActionType::ShareInfo).with(Drive::Altruism, 0.3f).with(Drive::Belonging, 0.1f);
        at(ActionType::ProposeTrade).with(Drive::Wealth, 0.2f);
        at(ActionType::AcceptTrade).with(Drive::Wealth, 0.2f).with(Drive::Belonging, 0.1f);
        at(ActionType::AskHelp).with(Drive::Survival, 0.2f);
        at(ActionType::Give).with(Drive::Altruism, 0.4f).with(Drive::Wealth, -0.2f);
        at(ActionType::Deposit).with(Drive::Altruism, 0.2f).with(Drive::Wealth, -0.2f);
        at(ActionType::Take).with(Drive::Wealth, 0.3f).with(Drive::Altruism, -0.1f);
        at(ActionType::FormGroup).with(Drive::Belonging, 0.3f).with(Drive::Achievement, 0.2f);
        at(ActionType::JoinGroup).with(Drive::Belonging, 0.3f);
        at(ActionType::Build).with(Drive::Achievement, 0.4f).with(Drive::Comfort, 0.2f);
        at(ActionType::BuildRoad).with(Drive::Achievement, 0.3f).with(Drive::Altruism, 0.1f);
        at(ActionType::Plant).with(Drive::Achievement, 0.2f).with(Drive::Wealth, -0.1f);
        at(ActionType::PairUp).with(Drive::Family, 0.6f).with(Drive::Belonging, 0.2f);
        at(ActionType::Work).with(Drive::Wealth, 0.5f).with(Drive::Achievement, 0.2f);
        at(ActionType::Buy).with(Drive::Survival, 0.3f).with(Drive::Wealth, -0.2f);
        at(ActionType::Sell).with(Drive::Wealth, 0.4f);
        at(ActionType::Call).with(Drive::Belonging, 0.4f);
        at(ActionType::Vote).with(Drive::Belonging, 0.1f).with(Drive::Achievement, 0.1f);
        at(ActionType::VoteLaw).with(Drive::Belonging, 0.1f).with(Drive::Achievement, 0.1f);
        at(ActionType::RunForOffice).with(Drive::Achievement, 0.4f);
        at(ActionType::ProposeLaw).with(Drive::Achievement, 0.3f).with(Drive::Altruism, 0.1f);
        at(ActionType::Worship).with(Drive::Belonging, 0.3f).with(Drive::Comfort, 0.2f);
        at(ActionType::Study).with(Drive::Knowledge, 0.5f);
        at(ActionType::SeeDoctor).with(Drive::Survival, 0.5f);
        at(ActionType::Leisure).with(Drive::Comfort, 0.4f);
        return t;
    }();
    return table[static_cast<std::size_t>(a)];
}

}  // namespace ase
