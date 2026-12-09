#include "brain/mind.hpp"

#include <algorithm>
#include <cmath>

namespace ase {

namespace {

std::uint32_t day_of(const WorldState& s) { return static_cast<std::uint32_t>(s.now() / kTicksPerDay); }

float deficit(const WorldState& s, AgentId a) { return s.pop.needs[a].hunger + s.pop.needs[a].thirst; }

float learned_utility(const WorldState& s, AgentId a, const RewardVector& r) {
    RewardVector seen = r;
    if (s.cfg.brain.survival_reward_only) seen = RewardVector{}.with(Drive::Survival, r[Drive::Survival]);
    return lived_utility(s.pop.motives[a], seen, s.cfg.motivation) * s.pop.genome[a].reward_sensitivity;
}

bool can_learn(const WorldState& s, AgentId a) {
    return s.cfg.brain.learning && a < s.brain.size() && s.pop.alive[a] != 0;
}

// Everyone who knew the person learns from the death as if it were their own: same situation, own values, and the
// rate of reward they would give up. The lesson the dead cannot use survives in others.
void learn_from_death(WorldState& s, AgentId dead, BrainInput situation) {
    const auto& cfg = s.cfg.brain;
    if (cfg.vicarious <= 0.0f) return;
    for (AgentId b = 0; b < s.pop.size(); ++b) {
        if (b == dead || !can_learn(s, b) || !s.social.find(b, dead)) continue;
        take_perspective(situation, s.pop.motives[b].weight);
        const float target = learned_utility(s, b, RewardVector{}.with(Drive::Survival, -1.0f)) + forfeited_value(s.brain.stats(b), cfg);
        const float lr = learning_rate(s.pop.genome[b], s.pop.age_years[b]) * cfg.vicarious;
        s.brain.train(b, situation, target, lr, cfg.td_clip, cfg.weight_clip);
        s.brain.remember(b, situation, target);
        ++s.brain.stats(b).vicarious_updates;
    }
}

// A child's own choices are also valued by each living parent from the parent's point of view; the child's network
// moves toward that valuation. What parents learned, including from others' deaths, reaches the next generation
// without any weights being inherited.
void learn_from_parents(WorldState& s, AgentId child, const BrainInput& choice) {
    const auto& cfg = s.cfg.brain;
    const auto st = s.pop.stage(child);
    if (cfg.teaching <= 0.0f || (st != LifeStage::Infant && st != LifeStage::Child) || !can_learn(s, child)) return;
    for (AgentId p : {s.pop.mother[child], s.pop.father[child]}) {
        if (p == kNoAgent || p >= s.brain.size() || !s.pop.alive[p]) continue;
        BrainInput seen = choice;
        take_perspective(seen, s.pop.motives[p].weight);
        const float advice = s.brain.forward(p, seen);
        const float lr = learning_rate(s.pop.genome[child], s.pop.age_years[child]) * cfg.teaching;
        s.brain.train(child, choice, advice, lr, cfg.td_clip, cfg.weight_clip);
        ++s.brain.stats(child).taught_updates;
    }
}

// Potential-based shaping with potential -(hunger + thirst): rewards what happened to the body between two decisions
// without changing which policy is best (Ng, Harada & Russell 1999), because it uses the same discount as the target.
void homeostatic_reward(WorldState& s, AgentId a) {
    const auto& p = s.brain.pending(a);
    if (!p.active || s.cfg.brain.homeostatic == 0.0f) return;
    const float gamma = time_discount(s.cfg.brain, s.now() - std::min(s.now(), p.opened));
    const float relieved = (p.deficit - gamma * deficit(s, a)) / 100.0f;
    add_reward(s.brain, a, learned_utility(s, a, RewardVector{}.with(Drive::Survival, s.cfg.brain.homeostatic * relieved)));
}

BrainInput encode_applied(const WorldState& s, AgentId a, const BrainState& state, const Decision& d) {
    AgentObservation view;
    if (d.target != kNoAgent) {
        SeenAgent t;
        t.id = d.target;
        if (const auto* r = s.social.find(a, d.target)) {
            t.trust = r->trust;
            t.affinity = r->affinity;
        }
        view.agents.push_back(t);
    }
    return encode(state, d, view);
}

}  // namespace

void mind_init_founder(WorldState& s, AgentId a, Rng& rng) {
    auto& pop = s.pop;
    pop.genome[a] = founder_genome(pop.personality[a], rng);
    pop.attraction[a] = drawn_attraction(s.cfg.simulation.seed, a);
    pop.motives[a] = founder_motives(pop.personality[a], rng, s.cfg.motivation);
    pop.motive_history[a].clear();
    if (!s.cfg.brain.enabled) return;
    mind_grow(s);
    s.brain.init_agent(a, brain_seed(s.cfg.simulation.seed, a), s.cfg.brain.init_scale);
}

void mind_init_child(WorldState& s, AgentId child, AgentId mother, AgentId father, const Genome& genome, Rng& rng) {
    auto& pop = s.pop;
    pop.genome[child] = genome;
    pop.attraction[child] = drawn_attraction(s.cfg.simulation.seed, child);
    const Motives* fm = father != kNoAgent ? &pop.motives[father] : nullptr;
    pop.motives[child] = child_motives(pop.personality[child], &pop.motives[mother], fm, rng, s.cfg.motivation);
    pop.motive_history[child].clear();
    if (!s.cfg.brain.enabled) return;
    mind_grow(s);
    s.brain.init_agent(child, brain_seed(s.cfg.simulation.seed, child), s.cfg.brain.init_scale);
}

void mind_grow(WorldState& s) {
    if (s.brain.params_per_agent() == 0) s.brain.configure(s.cfg.brain.hidden, s.cfg.brain.replay, s.cfg.brain.action_heads);
    if (s.brain.size() < s.pop.size()) s.brain.resize(s.pop.size());
}

void mind_reward(WorldState& s, AgentId a, const RewardVector& r) {
    auto& m = s.pop.motives[a];
    experience(m, r);
    if (a < s.brain.size()) add_reward(s.brain, a, learned_utility(s, a, r));
}

void mind_conversation(WorldState& s, AgentId a, AgentId b) {
    auto& pop = s.pop;
    for (auto [listener, speaker] : {std::pair{a, b}, std::pair{b, a}}) {
        const auto* r = s.social.find(listener, speaker);
        socialize(pop.motives[listener], pop.motives[speaker], pop.personality[listener].get(Trait::Agreeableness),
                  r ? r->trust : 0.0f, s.cfg.motivation);
    }
}

std::optional<Decision> mind_decide(WorldState& s, AgentId a, const AgentObservation& o, std::span<const Option> instincts) {
    const auto& cfg = s.cfg.brain;
    if (!cfg.enabled || a >= s.brain.size()) return std::nullopt;
    auto& pop = s.pop;
    const float lr = learning_rate(pop.genome[a], pop.age_years[a]);
    encode_state(o, pop.motives[a].weight, s.brain.last_state(a));
    if (instincts.empty()) {
        homeostatic_reward(s, a);
        close_transition(s.brain, a, 0.0f, false, lr, cfg, s.now());
        return std::nullopt;
    }
    homeostatic_reward(s, a);
    Rng rng(mix_seed(s.cfg.simulation.seed, 0x7E0'0000'0000ull ^ a), s.now() + 1);
    auto c = choose(s.brain, a, o, pop.motives[a].weight, pop.genome[a], instincts, cfg, rng);
    close_transition(s.brain, a, cfg.max_target ? c.best_q : c.expected_q, false, lr, cfg, s.now());
    learn_from_parents(s, a, c.x);
    ++s.brain.stats(a).decisions;
    Decision d = instincts[c.index].decision;
    d.source = DecisionSource::Neural;
    return d;
}

void mind_applied(WorldState& s, AgentId a, const Decision& d) {
    if (a >= s.brain.size()) return;
    open_transition(s.brain, a, encode_applied(s, a, s.brain.last_state(a), d), s.now());
    s.brain.pending(a).deficit = deficit(s, a);
}

void mind_death(WorldState& s, AgentId a, bool from_needs) {
    if (a >= s.brain.size()) return;
    if (!from_needs) {
        s.brain.pending(a).active = false;
        return;
    }
    const bool witnessed = s.brain.pending(a).active;
    const BrainInput situation = s.brain.pending(a).x;
    mind_reward(s, a, RewardVector{}.with(Drive::Survival, -1.0f));
    const float lr = learning_rate(s.pop.genome[a], s.pop.age_years[a]);
    close_transition(s.brain, a, 0.0f, true, lr, s.cfg.brain, s.now());
    if (witnessed) learn_from_death(s, a, situation);
}

void mind_daily(WorldState& s) {
    auto& pop = s.pop;
    const auto& mc = s.cfg.motivation;
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a] || pop.stage(a) == LifeStage::Adult || pop.stage(a) == LifeStage::Elder) continue;
        const int parents = (pop.mother[a] != kNoAgent && pop.alive[pop.mother[a]]) + (pop.father[a] != kNoAgent && pop.alive[pop.father[a]]);
        for (AgentId p : {pop.mother[a], pop.father[a]})
            if (p != kNoAgent && pop.alive[p]) upbringing(pop.motives[a], pop.motives[p], parents, mc);
    }
    const auto day = day_of(s);
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a]) continue;
        daily_update(pop.motives[a], mc);
        push_history(pop.motive_history[a], day, pop.motives[a], mc);
        if (a < s.brain.size()) sample_history(s.brain, a, day, brain_seed(s.cfg.simulation.seed, a), s.cfg.brain);
    }
}

nlohmann::json mind_json(const WorldState& s) {
    const auto& pop = s.pop;
    std::vector<AgentId> living;
    for (AgentId a = 0; a < pop.size(); ++a)
        if (pop.alive[a]) living.push_back(a);
    const double n = static_cast<double>(std::max<std::size_t>(1, living.size()));
    nlohmann::json drives = nlohmann::json::object();
    double off_set_point = 0.0;
    for (std::size_t d = 0; d < kDriveCount; ++d) {
        double sum = 0, sq = 0, sp = 0;
        for (AgentId a : living) {
            const double w = pop.motives[a].weight[d];
            sum += w;
            sq += w * w;
            sp += pop.motives[a].set_point[d];
            off_set_point += std::abs(w - pop.motives[a].set_point[d]);
        }
        const double mean = sum / n;
        drives[std::string(drive_name(static_cast<Drive>(d)))] = {
            {"mean", mean}, {"sd", std::sqrt(std::max(0.0, sq / n - mean * mean))}, {"set_point_mean", sp / n}};
    }
    nlohmann::json out = {{"drives", drives}, {"mean_abs_off_set_point", off_set_point / n}};

    double founder_days = 0.0, person_days = 0.0;
    std::size_t founders = 0;
    for (AgentId a = 0; a < pop.size(); ++a) {
        const Tick from = pop.born_at[a] == kNever ? 0 : pop.born_at[a];
        const Tick to = pop.alive[a] ? s.now() : pop.died_at[a];
        const double days = static_cast<double>(to > from ? to - from : 0) / kTicksPerDay;
        person_days += days;
        if (pop.born_at[a] == kNever) {
            founder_days += days;
            ++founders;
        }
    }
    nlohmann::json begun = nlohmann::json::object();
    for (std::size_t i = 0; i < kActionCount; ++i)
        if (s.counters.by_action[i] > 0) begun[std::string(action_name(static_cast<ActionType>(i)))] = s.counters.by_action[i];
    out["survival"] = {{"founders", founders},
                       {"founder_mean_days_lived", founder_days / static_cast<double>(std::max<std::size_t>(1, founders))},
                       {"person_days", person_days},
                       {"need_deaths", s.counters.deaths - s.counters.old_age_deaths}};
    out["actions_begun"] = begun;

    auto genome_means = [&](auto&& include) {
        double n_ = 0, lr = 0, ex = 0, pl = 0, rs = 0, tr = 0;
        for (AgentId a = 0; a < pop.size(); ++a) {
            if (!include(a)) continue;
            const auto& g = pop.genome[a];
            ++n_;
            lr += g.learning_rate;
            ex += g.exploration;
            pl += g.plasticity;
            rs += g.reward_sensitivity;
            tr += g.learning_trust;
        }
        const double d = std::max(1.0, n_);
        return nlohmann::json{{"n", n_}, {"learning_rate", lr / d}, {"exploration", ex / d}, {"plasticity", pl / d}, {"reward_sensitivity", rs / d}, {"learning_trust", tr / d}};
    };
    out["genome"] = {{"founders", genome_means([&](AgentId a) { return pop.born_at[a] == kNever; })},
                     {"born", genome_means([&](AgentId a) { return pop.born_at[a] != kNever; })},
                     {"living", genome_means([&](AgentId a) { return pop.alive[a] != 0; })}};
    nlohmann::json brain = {{"enabled", s.cfg.brain.enabled}, {"learning", s.cfg.brain.learning}};
    if (s.brain.size() > 0) {
        double updates = 0, drift = 0, td = 0, reward = 0, moved = 0, vicarious = 0, taught = 0;
        for (AgentId a = 0; a < s.brain.size(); ++a) {
            vicarious += s.brain.stats(a).vicarious_updates;
            taught += s.brain.stats(a).taught_updates;
        }
        std::size_t learned = 0;
        for (AgentId a : living) {
            const auto& st = s.brain.stats(a);
            updates += st.updates;
            td += st.td_ema;
            reward += st.reward_ema;
            moved += st.total_abs_delta;
            const float dr = s.brain.drift(a, brain_seed(s.cfg.simulation.seed, a), s.cfg.brain.init_scale);
            drift += dr;
            learned += dr > 0.0f;
        }
        brain["params_per_agent"] = s.brain.params_per_agent();
        brain["networks"] = s.brain.size();
        brain["bytes"] = s.brain.bytes();
        brain["living_with_changed_weights"] = learned;
        brain["mean_updates"] = updates / n;
        brain["mean_drift_l2"] = drift / n;
        brain["mean_abs_td"] = td / n;
        brain["mean_reward_per_transition"] = reward / n;
        brain["mean_total_abs_delta"] = moved / n;
        brain["vicarious_updates"] = vicarious;
        brain["taught_updates"] = taught;
    }
    out["brain"] = brain;
    return out;
}

}  // namespace ase
