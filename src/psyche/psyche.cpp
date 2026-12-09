#include "psyche/psyche.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

#include "actions/actions.hpp"
#include "brain/mind.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "simulation/state.hpp"

namespace ase {

namespace {

constexpr std::size_t kPredictionCap = 128;
constexpr std::size_t kLifeCap = 256;
constexpr std::size_t kOthersCap = 24;
constexpr std::size_t kToldCap = 12;
constexpr std::size_t kReceivedCap = 24;
constexpr std::size_t kImaginedCap = 32;
constexpr std::size_t kContradictionCap = 32;
constexpr std::size_t kQuestionCap = 64;
constexpr std::size_t kHypothesisCap = 32;
constexpr std::size_t kGoalCap = 16;
constexpr std::size_t kHypothesesPerAction = 3;
constexpr std::size_t kActiveGoals = 2;
constexpr int kSightRadius = 4;
constexpr int kWitnessRadius = 6;

std::size_t ai(ActionType a) { return static_cast<std::size_t>(a); }

bool alive(const WorldState& s, AgentId a) { return a < s.pop.size() && s.pop.alive[a]; }

bool on(const WorldState& s) { return s.cfg.psyche.enabled && s.psyche.active(); }

enum class Entry : std::uint8_t { Decide, Applied, Event, Daily };

struct Busy {
    Busy(PsycheSystem& p, Entry e) : ps(p), entry(e) {}
    PsycheSystem& ps;
    Entry entry;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    Busy(const Busy&) = delete;
    Busy& operator=(const Busy&) = delete;
    ~Busy() {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ps.busy_ms += ms;
        ps.busy_by_entry_ms[static_cast<std::size_t>(entry)] += ms;
    }
};

ContextVector base_context(const WorldState& s, AgentId a) {
    ContextVector x{};
    x[0] = 1.0f;
    const auto& n = s.pop.needs[a];
    x[1] = s.world.clock.is_night() ? 1.0f : 0.0f;
    x[2] = n.hunger > 60.0f ? 1.0f : 0.0f;
    x[3] = n.thirst > 60.0f ? 1.0f : 0.0f;
    x[4] = n.fatigue > 60.0f ? 1.0f : 0.0f;
    int near = 0;
    s.grid.for_each_in_radius(s.pop.pos[a], kSightRadius, [&](AgentId b) {
        if (b != a && alive(s, b)) ++near;
    });
    x[5] = near >= 3 ? 1.0f : 0.0f;
    x[6] = near == 0 ? 1.0f : 0.0f;
    x[9] = s.pop.health[a] < 50.0f ? 1.0f : 0.0f;
    int carried = 0;
    for (auto v : s.pop.inventory[a]) carried += v;
    x[15] = std::min(1.0f, static_cast<float>(carried) / static_cast<float>(kCarryCap));
    return x;
}

Resource decision_resource(const Decision& d) { return d.resource != Resource::Count ? d.resource : d.request_resource; }

ContextVector with_option(ContextVector x, const WorldState& s, AgentId a, AgentId target, Resource r) {
    x[7] = x[8] = 0.0f;
    for (std::size_t i = 10; i < 15; ++i) x[i] = 0.0f;
    if (target != kNoAgent && target < s.pop.size()) {
        const auto* rel = s.social.find(a, target);
        x[7] = rel && rel->trust > 0.3f ? 1.0f : 0.0f;
        x[8] = rel ? 0.0f : 1.0f;
    }
    if (r < Resource::Count) x[10 + static_cast<std::size_t>(r)] = 1.0f;
    return x;
}

std::uint16_t context_bits(const ContextVector& x) {
    std::uint16_t bits = 0;
    for (std::size_t i = 1; i < kContextFeatures; ++i)
        if (x[i] > 0.5f) bits = static_cast<std::uint16_t>(bits | (1u << i));
    return bits;
}

float comfort_gate(const WorldState& s, AgentId a) {
    const float g = std::clamp(1.0f - s.pop.needs[a].max() / 100.0f, 0.0f, 1.0f);
    return g * g;
}

float stakes(const WorldState& s, AgentId a) { return std::clamp(s.pop.needs[a].max() / 100.0f, 0.0f, 1.0f); }

bool unpredictable(const DomainProgress& d) { return d.stagnant_days >= 3; }

std::uint16_t chapter_of(const Psyche& p) { return p.chapters.empty() ? 0 : p.chapters.back().index; }

bool opens_chapter(LifeEventKind k) {
    switch (k) {
        case LifeEventKind::Bonded: case LifeEventKind::ChildBorn: case LifeEventKind::KinDied:
        case LifeEventKind::FoundedGroup: case LifeEventKind::JoinedGroup: case LifeEventKind::CameOfAge:
            return true;
        default:
            return false;
    }
}

std::uint32_t add_life(Psyche& p, Tick now, LifeEventKind kind, Provenance prov, float importance, float valence,
                       AgentId other = kNoAgent, ActionType action = ActionType::Idle, Resource r = Resource::Count, std::uint32_t ref = 0) {
    if (opens_chapter(kind)) p.chapters.push_back(Chapter{static_cast<std::uint16_t>(p.chapters.size()), now, kind});
    LifeEvent e;
    e.id = p.next_id++;
    e.tick = now;
    e.kind = kind;
    e.provenance = prov;
    e.other = other;
    e.action = action;
    e.resource = r;
    e.importance = importance;
    e.valence = valence;
    e.chapter = chapter_of(p);
    e.ref = ref;
    p.life.push_back(e);
    if (p.life.size() > kLifeCap) {
        // Forgetting keeps what mattered: the least important event goes, chapter openings stay.
        auto victim = p.life.end();
        for (auto it = p.life.begin(); it != p.life.end(); ++it) {
            if (opens_chapter(it->kind)) continue;
            if (victim == p.life.end() || it->importance < victim->importance) victim = it;
        }
        if (victim != p.life.end()) p.life.erase(victim);
    }
    p.reflection_pressure += importance * 0.5f;
    return e.id;
}

OtherModel& other_model(Psyche& p, AgentId other, Tick now) {
    for (auto& m : p.others)
        if (m.other == other) return m;
    if (p.others.size() >= kOthersCap) {
        auto oldest = std::min_element(p.others.begin(), p.others.end(), [](const OtherModel& x, const OtherModel& y) { return x.last_seen < y.last_seen; });
        p.others.erase(oldest);
    }
    OtherModel m;
    m.other = other;
    m.last_seen = now;
    p.others.push_back(m);
    return p.others.back();
}

OtherModel* find_other(Psyche& p, AgentId other) {
    for (auto& m : p.others)
        if (m.other == other) return &m;
    return nullptr;
}

bool has_life(const Psyche& p, LifeEventKind k, AgentId other) {
    return std::any_of(p.life.begin(), p.life.end(), [&](const LifeEvent& e) { return e.kind == k && e.other == other; });
}

Question* open_question(Psyche& p, QuestionTopic t, ActionType a, AgentId other) {
    for (auto& q : p.questions)
        if (q.open && q.topic == t && q.action == a && q.other == other) return &q;
    return nullptr;
}

Question& ask(Psyche& p, Tick now, QuestionTopic t, ActionType a, AgentId other, std::vector<std::uint32_t> sources) {
    if (auto* q = open_question(p, t, a, other)) return *q;
    Question q;
    q.id = p.next_id++;
    q.asked = now;
    q.topic = t;
    q.action = a;
    q.other = other;
    q.sources = std::move(sources);
    p.questions.push_back(std::move(q));
    forget_settled(p);
    p.reflection_pressure += 0.3f;
    return p.questions.back();
}

// Proposes "outcome of <action> depends on <feature>" from the agent's own recent outcomes for that action.
void propose_hypothesis(Psyche& p, Tick now, ActionType action, std::uint32_t question_id) {
    std::size_t active = 0;
    for (const auto& h : p.hypotheses)
        if (h.action == action && (h.status == HypothesisStatus::Proposed || h.status == HypothesisStatus::Supported)) ++active;
    if (active >= kHypothesesPerAction) return;
    float best_gap = 0.25f;
    int best_feature = -1;
    bool lower = true;
    for (auto f : kTestableFeatures) {
        const bool taken = std::any_of(p.hypotheses.begin(), p.hypotheses.end(), [&](const Hypothesis& h) {
            return h.action == action && h.feature == f && h.status != HypothesisStatus::Refuted && h.status != HypothesisStatus::Abandoned;
        });
        if (taken) continue;
        int n[2] = {0, 0}, ok[2] = {0, 0};
        for (const auto& r : p.predictions) {
            if (r.action != action) continue;
            const int present = (r.context_bits >> f) & 1u;
            ++n[present];
            ok[present] += r.success ? 1 : 0;
        }
        if (n[0] < 2 || n[1] < 2) continue;
        const float r0 = static_cast<float>(ok[0]) / static_cast<float>(n[0]);
        const float r1 = static_cast<float>(ok[1]) / static_cast<float>(n[1]);
        if (std::abs(r0 - r1) > best_gap) {
            best_gap = std::abs(r0 - r1);
            best_feature = f;
            lower = r1 < r0;
        }
    }
    if (best_feature < 0) return;
    Hypothesis h;
    h.id = p.next_id++;
    h.created = h.last_evidence = now;
    h.origin = Provenance::Inferred;
    h.action = action;
    h.feature = static_cast<std::uint8_t>(best_feature);
    h.predicts_lower_when_present = lower;
    // Evidence counts start at zero: the outcomes that suggested it are not reused to confirm it.
    for (auto& q : p.questions)
        if (q.id == question_id) {
            q.hypotheses.push_back(h.id);
            h.sources = q.sources;
        }
    p.hypotheses.push_back(std::move(h));
    forget_settled(p);
}

void test_hypotheses(Psyche& p, Tick now, ActionType action, const ContextVector& x, bool success) {
    for (auto& h : p.hypotheses) {
        if (h.action != action || h.origin == Provenance::Reflected) continue;
        if (h.status != HypothesisStatus::Proposed && h.status != HypothesisStatus::Supported) continue;
        const int present = x[h.feature] > 0.5f ? 1 : 0;
        const float s_all = h.succ[0] + h.succ[1], f_all = h.fail[0] + h.fail[1];
        const float p_pooled = (s_all + 1.0f) / (s_all + f_all + 2.0f);
        const float p_cond = (h.succ[present] + 1.0f) / (h.succ[present] + h.fail[present] + 2.0f);
        h.log_loss_pooled += -std::log(success ? p_pooled : 1.0f - p_pooled);
        h.log_loss_conditional += -std::log(success ? p_cond : 1.0f - p_cond);
        (success ? h.succ : h.fail)[static_cast<std::size_t>(present)] += 1.0f;
        ++h.tested;
        h.last_evidence = now;
        h.confidence = hypothesis_confidence(h);
    }
}

// The strongest supported belief about this action, as how much better or worse it expects this context to go than usual.
float belief_shift(const Psyche& p, ActionType action, const ContextVector& x) {
    float best = 0.0f;
    for (const auto& h : p.hypotheses) {
        if (h.action != action || h.origin == Provenance::Reflected || h.status != HypothesisStatus::Supported) continue;
        const int present = x[h.feature] > 0.5f ? 1 : 0;
        const float s_all = h.succ[0] + h.succ[1], f_all = h.fail[0] + h.fail[1];
        const float p_pooled = (s_all + 1.0f) / (s_all + f_all + 2.0f);
        const float p_cond = (h.succ[present] + 1.0f) / (h.succ[present] + h.fail[present] + 2.0f);
        const float shift = h.confidence * (p_cond - p_pooled);
        if (std::abs(shift) > std::abs(best)) best = shift;
    }
    return best;
}

void resolve_imagined(Psyche& p, Tick now, ActionType action, bool success) {
    for (auto& im : p.imagined) {
        if (im.resolved || im.alternative != action || now - im.tick > 2 * kTicksPerDay) continue;
        im.resolved = true;
        im.came_true = (im.p_alternative >= 0.5f) == success;
        break;
    }
}

void imagine_alternatives(WorldState& s, AgentId a, Psyche& p, const PendingPrediction& pp, bool success) {
    if (success || p.last_alternatives.empty()) return;
    const auto& strategy = s.memory.of(a).strategy;
    Imagined best;
    best.tick = s.now();
    best.chosen = pp.action;
    best.p_chosen = pp.p;
    float best_value = 0.0f;
    for (ActionType alt : p.last_alternatives) {
        if (alt == pp.action) continue;
        ContextVector x = pp.x;
        const float pa = predict_success(p.world, alt, x);
        const float value = pa * std::max(0.1f, strategy[ai(alt)].value + 0.5f);
        if (value > best_value) {
            best_value = value;
            best.alternative = alt;
            best.p_alternative = pa;
        }
    }
    if (best_value <= 0.0f) return;
    best.regret = best_value;
    p.regret_bias[ai(best.alternative)] = std::min(1.0f, p.regret_bias[ai(best.alternative)] + 0.3f * best.regret);
    p.imagined.push_back(best);
    while (p.imagined.size() > kImaginedCap) p.imagined.pop_front();
}

void conduct(SelfModel& self, ActionType t) {
    auto ema = [](float& v, bool hit) { v += 0.05f * ((hit ? 1.0f : 0.0f) - v); };
    ema(self.sociability, t == ActionType::Talk || t == ActionType::ShareInfo || t == ActionType::ProposeTrade ||
                              t == ActionType::AskHelp || t == ActionType::PairUp || t == ActionType::JoinGroup || t == ActionType::FormGroup);
    ema(self.generosity, t == ActionType::Give || t == ActionType::ShareInfo || t == ActionType::AcceptTrade || t == ActionType::Deposit);
    ema(self.exploration, t == ActionType::Explore);
    ema(self.industry, t == ActionType::Gather || t == ActionType::Build || t == ActionType::BuildRoad || t == ActionType::Plant);
    ++self.own_actions;
}

void resolve(WorldState& s, AgentId a, bool success, float amount) {
    auto& p = s.psyche.of(a);
    if (!p.pending.open) return;
    const auto pp = p.pending;
    p.pending.open = false;
    const auto& cfg = s.cfg.psyche;
    const Tick now = s.now();
    const float y = success ? 1.0f : 0.0f;
    const float err = std::abs(y - pp.p);

    PredictionRecord rec;
    rec.tick = now;
    rec.action = pp.action;
    rec.p_success = pp.p;
    rec.confidence = pp.confidence;
    rec.unknown = pp.unknown;
    rec.success = success;
    rec.amount_error = std::abs(std::clamp(amount, 0.0f, 1.0f) - pp.amount);
    rec.context_bits = context_bits(pp.x);
    if (const auto n = p.truth_count[ai(pp.action)]; n > 0) {
        int ok = 0;
        for (std::size_t i = 0; i < n; ++i) ok += p.truth_window[ai(pp.action)][i];
        rec.base_rate = static_cast<float>(ok) / static_cast<float>(n);
    }
    p.predictions.push_back(rec);
    while (p.predictions.size() > kPredictionCap) p.predictions.pop_front();

    auto& tw = p.truth_window[ai(pp.action)];
    tw[p.truth_head[ai(pp.action)]] = success ? 1 : 0;
    p.truth_head[ai(pp.action)] = static_cast<std::uint8_t>((p.truth_head[ai(pp.action)] + 1) % tw.size());
    if (p.truth_count[ai(pp.action)] < tw.size()) ++p.truth_count[ai(pp.action)];

    const float plasticity = 0.5f + s.pop.genome[a].plasticity;
    if (cfg.world_model) learn_outcome(p.world, pp.action, pp.x, success, amount, cfg.learning_rate * plasticity);
    if (cfg.metacognition) learn_calibration(p.calibration, std::max(pp.p, 1.0f - pp.p), (pp.p >= 0.5f) == success, 0.05f);
    p.surprise = 0.9f * p.surprise + 0.1f * err;
    p.reflection_pressure += err * pp.confidence * 0.2f;

    if (cfg.curiosity) {
        auto& dp = p.progress[ai(pp.action)];
        const float lp = record_error(dp, err);
        const float r = cfg.curiosity_gain * p.self.curiosity * std::max(0.0f, lp) * (0.25f + 0.75f * comfort_gate(s, a));
        if (r > 1e-4f) {
            dp.intrinsic_total += r;
            p.intrinsic_total += r;
            ++p.intrinsic_rewards;
            mind_reward(s, a, RewardVector{}.with(Drive::Knowledge, r));
            auto& interest = p.self.interest[static_cast<std::size_t>(domain_of(pp.action))];
            interest = std::min(1.0f, interest + r);
            p.self.curiosity = std::min(1.0f, p.self.curiosity + 0.01f * r);
        }
    }

    if (cfg.self_model) {
        auto& c = p.self.competence[ai(pp.action)];
        auto& n = p.self.competence_n[ai(pp.action)];
        c = n == 0 ? y : c + 0.1f * (y - c);
        if (n < 0xFFFF) ++n;
    }

    auto& first = p.seen_first[ai(pp.action)];
    if (success && !(first & 1u)) {
        first |= 1u;
        add_life(p, now, LifeEventKind::FirstSuccess, Provenance::Lived, 0.35f, 0.4f, pp.target, pp.action, pp.resource);
    } else if (!success && !(first & 2u)) {
        first |= 2u;
        add_life(p, now, LifeEventKind::FirstFailure, Provenance::Lived, 0.3f, -0.3f, pp.target, pp.action, pp.resource);
    }

    auto& streak = p.fail_streak[ai(pp.action)];
    streak = success ? 0 : static_cast<std::uint8_t>(std::min(255, streak + 1));
    if (cfg.metacognition && streak >= 3 && !pp.unknown && pp.p >= 0.5f) {
        // Confident and repeatedly wrong: the agent reviews the strategy instead of insisting.
        ++p.strategy_reviews;
        p.regret_bias[ai(pp.action)] = std::max(-1.0f, p.regret_bias[ai(pp.action)] - 0.5f);
        streak = 0;
    }

    if (cfg.hypotheses) {
        test_hypotheses(p, now, pp.action, pp.x, success);
        const auto n = p.world.experiences[ai(pp.action)];
        if (err > 0.6f && !pp.unknown && n >= static_cast<std::uint32_t>(cfg.min_experiences)) {
            const auto memory = add_life(p, now, LifeEventKind::Surprise, Provenance::Lived, 0.3f, success ? 0.2f : -0.2f, pp.target, pp.action, pp.resource);
            auto& q = ask(p, now, QuestionTopic::Outcome, pp.action, kNoAgent, {memory});
            propose_hypothesis(p, now, pp.action, q.id);
        }
    }
    if (cfg.imagination) {
        resolve_imagined(p, now, pp.action, success);
        imagine_alternatives(s, a, p, pp, success);
    }
}

void note_received_check(WorldState& s, AgentId a, Vec2i where, Resource r, bool found) {
    auto& p = s.psyche.of(a);
    for (auto it = p.received.begin(); it != p.received.end(); ++it) {
        if (it->resource != r || chebyshev(it->pos, where) > 1) continue;
        if (auto* m = find_other(p, it->from)) (found ? m->info_good : m->info_bad) += 1.0f;
        p.received.erase(it);
        return;
    }
}

void coop_outcome(WorldState& s, AgentId asker, AgentId responder, float granted) {
    auto& p = s.psyche.of(asker);
    auto& m = other_model(p, responder, s.now());
    if (m.pending_coop >= 0.0f) {
        ++m.coop_predictions;
        if ((m.pending_coop >= 0.5f) == (granted >= 0.5f)) ++m.coop_hits;
        m.pending_coop = -1.0f;
    }
    if (granted >= 0.5f) m.coop_yes += granted;
    else m.coop_no += 1.0f - granted;
}

std::vector<AgentId> kin_of(const WorldState& s, AgentId a) {
    std::vector<AgentId> k;
    const auto& pop = s.pop;
    for (AgentId x : {pop.partner[a], pop.mother[a], pop.father[a]})
        if (alive(s, x)) k.push_back(x);
    for (AgentId c = 0; c < pop.size(); ++c)
        if (alive(s, c) && c != a && (pop.mother[c] == a || pop.father[c] == a)) k.push_back(c);
    return k;
}

void init_agent(WorldState& s, AgentId a) {
    auto& p = s.psyche.of(a);
    p = Psyche{};
    const auto& per = s.pop.personality[a];
    p.self.curiosity = std::clamp(0.5f * per.get(Trait::Curiosity) + 0.5f * per.get(Trait::Openness), 0.05f, 1.0f);
    p.last_stage = static_cast<std::uint8_t>(s.pop.stage(a));
    p.chapters.push_back(Chapter{0, s.now(), LifeEventKind::Count});
}

bool goal_matches(const Goal& g, const Decision& d) {
    switch (g.kind) {
        case GoalKind::Master: case GoalKind::Investigate: return d.action == g.action;
        case GoalKind::Bond: return d.target == g.other && (d.action == ActionType::Talk || d.action == ActionType::Give || d.action == ActionType::ShareInfo);
        case GoalKind::Provide: return d.action == ActionType::Gather && d.resource == g.resource;
        case GoalKind::Explore: return d.action == ActionType::Explore;
        case GoalKind::Count: break;
    }
    return false;
}

std::size_t active_goals(const Psyche& p) {
    return static_cast<std::size_t>(std::count_if(p.goals.begin(), p.goals.end(), [](const Goal& g) { return g.active; }));
}

void set_goal(Psyche& p, Tick now, Goal g) {
    if (active_goals(p) >= kActiveGoals) return;
    for (const auto& x : p.goals)
        if (x.active && x.kind == g.kind && x.action == g.action && x.other == g.other) return;
    g.id = p.next_id++;
    g.set = now;
    p.goals.push_back(g);
    forget_settled(p);
    add_life(p, now, LifeEventKind::GoalSet, g.origin, 0.4f, 0.2f, g.other, g.action, g.resource, g.id);
}

void end_goal(Psyche& p, Tick now, Goal& g, bool reached) {
    g.active = false;
    g.reached = reached;
    add_life(p, now, reached ? LifeEventKind::GoalReached : LifeEventKind::GoalAbandoned, Provenance::Lived,
             reached ? 0.6f : 0.35f, reached ? 0.6f : -0.2f, g.other, g.action, g.resource, g.id);
}

void daily_goals(WorldState& s, AgentId a, Psyche& p) {
    const Tick now = s.now();
    for (auto& g : p.goals) {
        if (!g.active) continue;
        const float age_days = static_cast<float>(now - g.set) / static_cast<float>(kTicksPerDay);
        switch (g.kind) {
            case GoalKind::Master:
                g.progress = p.self.competence[ai(g.action)];
                if (g.progress >= 0.8f && p.self.competence_n[ai(g.action)] >= 8) end_goal(p, now, g, true);
                else if (age_days >= 10.0f || unpredictable(p.progress[ai(g.action)])) end_goal(p, now, g, false);
                break;
            case GoalKind::Investigate: {
                bool settled = false;
                for (const auto& h : p.hypotheses)
                    if (h.action == g.action && (h.status == HypothesisStatus::Supported || h.status == HypothesisStatus::Refuted)) settled = true;
                if (settled) end_goal(p, now, g, true);
                else if (age_days >= 8.0f) end_goal(p, now, g, false);
                break;
            }
            case GoalKind::Bond: {
                const auto* rel = s.social.find(a, g.other);
                if (!alive(s, g.other)) end_goal(p, now, g, false);
                else if (rel && rel->trust > 0.6f) end_goal(p, now, g, true);
                else if (age_days >= 10.0f) end_goal(p, now, g, false);
                break;
            }
            case GoalKind::Explore:
                g.progress = std::min(1.0f, static_cast<float>(s.memory.of(a).places.size()) / 12.0f);
                if (g.progress >= 1.0f) end_goal(p, now, g, true);
                else if (age_days >= 6.0f) end_goal(p, now, g, false);
                break;
            case GoalKind::Provide: case GoalKind::Count:
                if (age_days >= 6.0f) end_goal(p, now, g, false);
                break;
        }
    }
    if (active_goals(p) >= kActiveGoals) return;

    // Learning progress the agent can feel, on something it is not yet good at: practise it.
    int best = -1;
    float best_lp = 0.05f;
    for (std::size_t k = 0; k < kActionCount; ++k)
        if (!unpredictable(p.progress[k]) && p.progress[k].learning_progress > best_lp && p.self.competence[k] < 0.7f) {
            best_lp = p.progress[k].learning_progress;
            best = static_cast<int>(k);
        }
    if (best >= 0) {
        Goal g;
        g.kind = GoalKind::Master;
        g.action = static_cast<ActionType>(best);
        set_goal(p, now, g);
    }
    for (const auto& q : p.questions) {
        if (!q.open || q.topic != QuestionTopic::Outcome || q.hypotheses.empty()) continue;
        Goal g;
        g.kind = GoalKind::Investigate;
        g.action = q.action;
        g.question = q.id;
        set_goal(p, now, g);
        break;
    }
    if (p.self.curiosity > 0.6f && s.memory.of(a).places.size() < 6 && s.pop.needs[a].max() < 60.0f) {
        Goal g;
        g.kind = GoalKind::Explore;
        set_goal(p, now, g);
    }
    if (s.pop.needs[a].loneliness > 60.0f && s.pop.partner[a] == kNoAgent) {
        const OtherModel* best_other = nullptr;
        for (const auto& m : p.others)
            if (alive(s, m.other) && (!best_other || m.coop_yes / (m.coop_yes + m.coop_no) > best_other->coop_yes / (best_other->coop_yes + best_other->coop_no)))
                best_other = &m;
        if (best_other) {
            Goal g;
            g.kind = GoalKind::Bond;
            g.other = best_other->other;
            set_goal(p, now, g);
        }
    }
}

}  // namespace

void forget_settled(Psyche& p) {
    auto drop = [](auto& items, std::size_t cap, auto first, auto then) {
        while (items.size() > cap) {
            auto it = std::find_if(items.begin(), items.end(), first);
            if (it == items.end()) it = std::find_if(items.begin(), items.end(), then);
            if (it == items.end()) return;
            items.erase(it);
        }
    };
    const auto never = [](const auto&) { return false; };
    drop(p.questions, kQuestionCap, [](const Question& q) { return !q.open && q.origin != Provenance::Reflected; },
         [](const Question& q) { return q.origin != Provenance::Reflected; });
    drop(p.hypotheses, kHypothesisCap, [](const Hypothesis& h) {
        return h.origin != Provenance::Reflected && (h.status == HypothesisStatus::Refuted || h.status == HypothesisStatus::Abandoned);
    }, never);
    drop(p.goals, kGoalCap, [](const Goal& g) { return !g.active; }, never);
}

void psyche_init(WorldState& s) {
    s.psyche.clear();
    if (!s.cfg.psyche.enabled) return;
    s.psyche.resize(s.pop.size());
    for (AgentId a = 0; a < s.pop.size(); ++a) init_agent(s, a);
}

void psyche_birth(WorldState& s, AgentId child) {
    if (!on(s)) return;
    if (s.psyche.size() < s.pop.size()) s.psyche.resize(s.pop.size());
    if (child < s.pop.size()) init_agent(s, child);
}

void psyche_before_decision(WorldState& s, AgentId a, const AgentObservation& o, std::vector<Option>* options) {
    if (!on(s) || a >= s.psyche.size()) return;
    const Busy busy{s.psyche, Entry::Decide};
    auto& p = s.psyche.of(a);
    const auto& cfg = s.cfg.psyche;
    const Tick now = s.now();
    p.last_context = base_context(s, a);

    if (cfg.theory_of_mind) {
        for (const auto& seen : o.agents) {
            if (!alive(s, seen.id)) continue;
            auto& m = other_model(p, seen.id, now);
            const ActionType doing = s.pop.action[seen.id].type;
            if (m.predicted_next != ActionType::Count) {
                ++m.action_predictions;
                if (m.predicted_next == doing) ++m.action_hits;
            }
            if (m.seen[ai(doing)] < 0xFFFF) ++m.seen[ai(doing)];
            // Only the count for "doing" grew, so the most seen action is the old one or "doing" (lowest index on ties).
            const auto prev = m.predicted_next;
            if (prev == ActionType::Count) {
                m.predicted_next = static_cast<ActionType>(std::max_element(m.seen.begin(), m.seen.end()) - m.seen.begin());
            } else if (m.seen[ai(doing)] > m.seen[ai(prev)] || (m.seen[ai(doing)] == m.seen[ai(prev)] && ai(doing) < ai(prev))) {
                m.predicted_next = doing;
            }
            m.last_seen = now;
        }
    }

    if (!options) return;
    thread_local std::vector<std::pair<float, ActionType>> ranked;
    ranked.clear();
    for (const auto& opt : *options) ranked.emplace_back(opt.instinct, opt.decision.action);
    std::sort(ranked.begin(), ranked.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
    p.last_alternatives.clear();
    for (const auto& [score, act] : ranked) {
        if (std::find(p.last_alternatives.begin(), p.last_alternatives.end(), act) == p.last_alternatives.end()) p.last_alternatives.push_back(act);
        if (p.last_alternatives.size() >= 4) break;
    }

    const float gate = comfort_gate(s, a);
    const float st = stakes(s, a);
    const float curiosity = p.self.curiosity * gate;
    float max_lp = 0.0f;
    for (const auto& d : p.progress) max_lp = std::max(max_lp, unpredictable(d) ? 0.0f : d.learning_progress);

    // Workspace: the most salient content wins attention; the other contents' biases are damped.
    WorkspaceContent winner = WorkspaceContent::Count;
    if (cfg.workspace) {
        std::array<float, static_cast<std::size_t>(WorkspaceContent::Count)> sal{};
        sal[static_cast<std::size_t>(WorkspaceContent::Need)] = st;
        sal[static_cast<std::size_t>(WorkspaceContent::Surprise)] = p.surprise;
        bool stranger = false;
        for (const auto& seen : o.agents) stranger |= !seen.known;
        sal[static_cast<std::size_t>(WorkspaceContent::Social)] = stranger ? 0.4f : 0.0f;
        sal[static_cast<std::size_t>(WorkspaceContent::Goal)] = active_goals(p) ? 0.35f : 0.0f;
        sal[static_cast<std::size_t>(WorkspaceContent::Curiosity)] = curiosity * std::min(1.0f, max_lp * 4.0f);
        winner = static_cast<WorkspaceContent>(std::max_element(sal.begin(), sal.end()) - sal.begin());
        if (p.attention_predicted != WorkspaceContent::Count) {
            ++p.attention_predictions;
            if (p.attention_predicted == winner) ++p.attention_hits;
        }
        p.attention = winner;
        p.attention_predicted = winner;  // the agent's model of its own attention: it expects to stay on the same thing
        ++p.workspace_wins[static_cast<std::size_t>(winner)];
    }
    auto gain = [&](WorkspaceContent c) { return !cfg.workspace || winner == c ? 1.0f : 0.3f; };

    const float general = overall_success_rate(p.world);
    for (auto& opt : *options) {
        const auto& d = opt.decision;
        const ActionType act = d.action;
        const ContextVector x = with_option(p.last_context, s, a, d.target, decision_resource(d));
        const bool unknown = p.world.experiences[ai(act)] < static_cast<std::uint32_t>(cfg.min_experiences);
        const float p_success = unknown || !(cfg.world_model || cfg.metacognition) ? 0.5f : predict_success(p.world, act, x, general);
        float bias = 0.0f;
        if (cfg.curiosity && !unpredictable(p.progress[ai(act)])) {
            const float novelty = 1.0f / std::sqrt(static_cast<float>(p.world.experiences[ai(act)]) + 1.0f);
            bias += gain(WorkspaceContent::Curiosity) * curiosity * (std::max(0.0f, p.progress[ai(act)].learning_progress) * 4.0f + 0.5f * novelty);
        }
        if (cfg.world_model && !unknown) bias += (p_success - 0.5f) * 0.5f;
        if (cfg.metacognition) {
            const float conf = unknown ? 0.5f : calibrated_confidence(p.calibration, p_success);
            // Uncertain options are worth trying when little is at stake and avoided when much is.
            bias += gain(WorkspaceContent::Surprise) * (1.0f - conf) * (0.5f - st);
        }
        if (cfg.goals)
            for (const auto& g : p.goals)
                if (g.active && goal_matches(g, d)) bias += gain(WorkspaceContent::Goal) * 0.5f;
        if (cfg.imagination) bias += p.regret_bias[ai(act)];
        opt.instinct += cfg.bias_scale * std::clamp(bias, -1.0f, 1.0f);
        if (cfg.hypotheses && cfg.belief_weight > 0.0f) opt.instinct += cfg.belief_weight * belief_shift(p, act, x);
    }
}

void psyche_decision_applied(WorldState& s, AgentId a, const Decision& d) {
    if (!on(s) || a >= s.psyche.size()) return;
    const Busy busy{s.psyche, Entry::Applied};
    auto& p = s.psyche.of(a);
    const auto& cfg = s.cfg.psyche;
    if (cfg.self_model) conduct(p.self, d.action);
    PendingPrediction pp;
    pp.open = true;
    pp.tick = s.now();
    pp.action = d.action;
    pp.target = d.target;
    pp.resource = decision_resource(d);
    pp.x = with_option(base_context(s, a), s, a, d.target, decision_resource(d));
    pp.unknown = p.world.experiences[ai(d.action)] < static_cast<std::uint32_t>(cfg.min_experiences);
    pp.p = predict_success(p.world, d.action, pp.x);
    pp.amount = predict_amount(p.world, d.action, pp.x);
    pp.confidence = cfg.metacognition ? calibrated_confidence(p.calibration, pp.p) : std::max(pp.p, 1.0f - pp.p);
    p.pending = pp;
    for (auto& r : p.regret_bias) r *= 0.95f;
}

void psyche_decision_rejected(WorldState& s, AgentId a, const Decision& d) {
    if (!on(s) || a >= s.psyche.size()) return;
    psyche_decision_applied(s, a, d);
    const Busy busy{s.psyche, Entry::Applied};
    resolve(s, a, false, 0.0f);
}

void psyche_on_event(WorldState& s, const SimEvent& e) {
    if (!on(s)) return;
    const Busy busy{s.psyche, Entry::Event};
    if (e.kind == EventKind::Birth) psyche_birth(s, e.b);
    const Tick now = e.tick;
    auto valid = [&](AgentId x) { return x < s.psyche.size() && alive(s, x); };
    switch (e.kind) {
        case EventKind::ActionCompleted: case EventKind::ActionFailed: {
            if (!valid(e.a)) break;
            const auto type = static_cast<ActionType>(e.extra);
            const bool ok = e.kind == EventKind::ActionCompleted;
            if (type == ActionType::Gather) note_received_check(s, e.a, e.where, e.resource, ok);
            auto& p = s.psyche.of(e.a);
            if (p.pending.open && p.pending.action == type) resolve(s, e.a, ok, ok ? static_cast<float>(e.amount) / 10.0f : 0.0f);
            break;
        }
        case EventKind::TradeProposed: case EventKind::HelpRequested: {
            if (!valid(e.a) || e.b >= s.pop.size() || !s.cfg.psyche.theory_of_mind) break;
            auto& m = other_model(s.psyche.of(e.a), e.b, now);
            m.pending_coop = m.coop_yes / (m.coop_yes + m.coop_no);
            break;
        }
        case EventKind::TradeAccepted: case EventKind::HelpGiven:
            if (valid(e.b) && s.cfg.psyche.theory_of_mind) coop_outcome(s, e.b, e.a, 1.0f);
            if (valid(e.b) && e.kind == EventKind::HelpGiven && !has_life(s.psyche.of(e.b), LifeEventKind::HelpReceived, e.a))
                add_life(s.psyche.of(e.b), now, LifeEventKind::HelpReceived, Provenance::Lived, 0.55f, 0.6f, e.a, ActionType::AskHelp, e.resource);
            break;
        case EventKind::TradeRejected: case EventKind::HelpRefused:
            if (valid(e.b) && s.cfg.psyche.theory_of_mind) coop_outcome(s, e.b, e.a, 0.0f);
            if (valid(e.b) && e.kind == EventKind::HelpRefused)
                add_life(s.psyche.of(e.b), now, LifeEventKind::HelpRefused, Provenance::Lived, 0.5f, -0.5f, e.a, ActionType::AskHelp, e.resource);
            break;
        case EventKind::TradeExpired:
            if (valid(e.a) && s.cfg.psyche.theory_of_mind && e.b < s.pop.size()) coop_outcome(s, e.a, e.b, 0.25f);
            break;
        case EventKind::Gift:
            if (!valid(e.b)) break;
            if (s.cfg.psyche.theory_of_mind) other_model(s.psyche.of(e.b), e.a, now).coop_yes += 0.5f;
            if (!has_life(s.psyche.of(e.b), LifeEventKind::GiftReceived, e.a))
                add_life(s.psyche.of(e.b), now, LifeEventKind::GiftReceived, Provenance::Lived, 0.5f, 0.7f, e.a, ActionType::Give, e.resource);
            break;
        case EventKind::InfoShared: {
            if (!valid(e.a) || !valid(e.b)) break;
            // What was said is reconstructed from the teller's knowledge, exactly as ShareInfo selects it.
            std::vector<KnownPlace> share;
            for (const auto& pl : s.memory.of(e.a).places)
                if (pl.kind == PlaceKind::Resource && (e.resource == Resource::Count || pl.resource == e.resource)) share.push_back(pl);
            std::sort(share.begin(), share.end(), [](const KnownPlace& x, const KnownPlace& y) { return x.last_amount > y.last_amount; });
            if (share.size() > 3) share.resize(3);
            auto& teller = s.psyche.of(e.a);
            auto& listener = s.psyche.of(e.b);
            if (s.cfg.psyche.theory_of_mind) {
                auto& m = other_model(teller, e.b, now);
                for (const auto& pl : share) {
                    m.told.push_back(OtherModel::ToldPlace{pl.pos, pl.resource, pl.last_amount, now});
                    if (m.told.size() > kToldCap) m.told.erase(m.told.begin());
                }
            }
            for (const auto& pl : share) {
                listener.received.push_back(ReceivedPlace{pl.pos, pl.resource, e.a, now});
                if (listener.received.size() > kReceivedCap) listener.received.erase(listener.received.begin());
            }
            if (e.amount > 0 && !has_life(listener, LifeEventKind::LearnedFromOther, e.a))
                add_life(listener, now, LifeEventKind::LearnedFromOther, Provenance::Told, 0.4f, 0.4f, e.a, ActionType::ShareInfo, e.resource);
            if (!has_life(teller, LifeEventKind::TaughtOther, e.b))
                add_life(teller, now, LifeEventKind::TaughtOther, Provenance::Lived, 0.3f, 0.3f, e.b, ActionType::ShareInfo, e.resource);
            break;
        }
        case EventKind::PairBond:
            for (auto [x, y] : {std::pair{e.a, e.b}, std::pair{e.b, e.a}})
                if (valid(x)) add_life(s.psyche.of(x), now, LifeEventKind::Bonded, Provenance::Lived, 0.95f, 0.9f, y, ActionType::PairUp);
            break;
        case EventKind::Birth:
            for (AgentId parent : {e.a, static_cast<AgentId>(e.extra)})
                if (valid(parent)) add_life(s.psyche.of(parent), now, LifeEventKind::ChildBorn, Provenance::Lived, 1.0f, 0.9f, e.b);
            break;
        case EventKind::GroupFormed:
            if (valid(e.a)) add_life(s.psyche.of(e.a), now, LifeEventKind::FoundedGroup, Provenance::Lived, 0.7f, 0.5f, kNoAgent, ActionType::FormGroup);
            break;
        case EventKind::GroupJoined:
            if (valid(e.a)) add_life(s.psyche.of(e.a), now, LifeEventKind::JoinedGroup, Provenance::Lived, 0.6f, 0.5f, e.b, ActionType::JoinGroup);
            break;
        case EventKind::BuildingBuilt:
            if (valid(e.a)) add_life(s.psyche.of(e.a), now, LifeEventKind::Built, Provenance::Lived, 0.6f, 0.7f, kNoAgent, ActionType::Build);
            break;
        case EventKind::Death: {
            const auto kin = e.a < s.pop.size() ? kin_of(s, e.a) : std::vector<AgentId>{};
            for (AgentId k : kin)
                if (valid(k)) {
                    auto& p = s.psyche.of(k);
                    const auto id = add_life(p, now, LifeEventKind::KinDied, Provenance::Lived, 1.0f, -0.9f, e.a);
                    ask(p, now, QuestionTopic::Death, ActionType::Idle, e.a, {id});
                }
            for (AgentId w = 0; w < s.psyche.size(); ++w) {
                if (!valid(w) || w == e.a || std::find(kin.begin(), kin.end(), w) != kin.end()) continue;
                if (chebyshev(s.pop.pos[w], e.where) > kWitnessRadius) continue;
                auto& p = s.psyche.of(w);
                const auto id = add_life(p, now, LifeEventKind::SawDeath, Provenance::Lived, 0.8f, -0.7f, e.a);
                ask(p, now, QuestionTopic::Death, ActionType::Idle, e.a, {id});
            }
            if (e.a < s.psyche.size()) s.psyche.of(e.a).pending.open = false;
            break;
        }
        default:
            break;
    }
}

void psyche_daily(WorldState& s) {
    if (!on(s)) return;
    const Busy busy{s.psyche, Entry::Daily};
    const auto& cfg = s.cfg.psyche;
    const Tick now = s.now();
    for (AgentId a = 0; a < s.psyche.size(); ++a) {
        if (!alive(s, a)) continue;
        auto& p = s.psyche.of(a);

        const auto stage = static_cast<std::uint8_t>(s.pop.stage(a));
        if (stage != p.last_stage) {
            if (s.pop.stage(a) == LifeStage::Adult) add_life(p, now, LifeEventKind::CameOfAge, Provenance::Lived, 0.7f, 0.3f);
            p.last_stage = stage;
        }

        if (cfg.hypotheses)
            for (auto& h : p.hypotheses) {
                if (h.origin == Provenance::Reflected) continue;
                const bool enough = h.succ[0] + h.fail[0] >= 4.0f && h.succ[1] + h.fail[1] >= 4.0f;
                if (h.status == HypothesisStatus::Proposed && enough && h.confidence > 0.9f) {
                    h.status = HypothesisStatus::Supported;
                    add_life(p, now, LifeEventKind::HypothesisSupported, Provenance::Inferred, 0.5f, 0.4f, kNoAgent, h.action, Resource::Count, h.id);
                    for (auto& q : p.questions)
                        if (std::find(q.hypotheses.begin(), q.hypotheses.end(), h.id) != q.hypotheses.end()) q.open = false;
                } else if ((h.status == HypothesisStatus::Proposed || h.status == HypothesisStatus::Supported) && enough && h.confidence < 0.15f) {
                    if (h.status == HypothesisStatus::Supported)
                        p.contradictions.push_back(Contradiction{now, std::format("H{}", h.id), 1.0f, h.confidence, true});
                    h.status = HypothesisStatus::Refuted;
                    ++p.belief_revisions;
                    add_life(p, now, LifeEventKind::HypothesisRefuted, Provenance::Inferred, 0.45f, -0.1f, kNoAgent, h.action, Resource::Count, h.id);
                } else if (h.status == HypothesisStatus::Supported && h.confidence < 0.5f) {
                    p.contradictions.push_back(Contradiction{now, std::format("H{}", h.id), 0.9f, h.confidence, true});
                    h.status = HypothesisStatus::Proposed;
                    ++p.belief_revisions;
                } else if (h.status == HypothesisStatus::Proposed && now - h.last_evidence > 5 * static_cast<Tick>(kTicksPerDay)) {
                    h.status = HypothesisStatus::Abandoned;
                }
            }

        if (cfg.self_model && cfg.metacognition)
            for (std::size_t k = 0; k < kActionCount; ++k) {
                if (p.self.competence_n[k] < 8) continue;
                int n = 0, ok = 0;
                for (auto it = p.predictions.rbegin(); it != p.predictions.rend() && n < 10; ++it)
                    if (ai(it->action) == k) {
                        ++n;
                        ok += it->success ? 1 : 0;
                    }
                if (n < 6) continue;
                const float observed = static_cast<float>(ok) / static_cast<float>(n);
                const float believed = p.self.competence[k];
                if (std::abs(observed - believed) > 0.3f) {
                    p.contradictions.push_back(Contradiction{now, std::format("competence {}", action_name(static_cast<ActionType>(k))), believed, observed, true});
                    p.self.competence[k] = observed;
                    ++p.belief_revisions;
                    add_life(p, now, LifeEventKind::Contradiction, Provenance::Inferred, 0.4f, -0.1f, kNoAgent, static_cast<ActionType>(k));
                    ask(p, now, QuestionTopic::Self, static_cast<ActionType>(k), kNoAgent, {p.life.back().id});
                }
            }
        while (p.contradictions.size() > kContradictionCap) p.contradictions.pop_front();

        for (std::size_t k = 0; k < kActionCount; ++k) {
            auto& d = p.progress[k];
            if (d.count < 8) continue;
            float mean = 0.0f;
            for (std::size_t i = 0; i < d.count; ++i) mean += d.errors[i];
            mean /= static_cast<float>(d.count);
            d.stagnant_days = (mean > 0.35f && d.learning_progress <= 0.01f) ? static_cast<std::uint16_t>(d.stagnant_days + 1) : std::uint16_t{0};
        }
        for (auto& i : p.self.interest) i *= 0.97f;

        if (cfg.goals) daily_goals(s, a, p);

        const auto& n = s.pop.needs[a];
        const auto& em = s.pop.emotions[a];
        const bool aversive = n.max() > 85.0f || (em.stress > 0.8f && em.frustration > 0.8f);
        p.aversive_days = aversive ? static_cast<std::uint16_t>(p.aversive_days + 1) : std::uint16_t{0};
        if (p.aversive_days == static_cast<std::uint16_t>(cfg.aversive_days))
            add_life(p, now, LifeEventKind::Hardship, Provenance::Lived, 0.7f, -0.8f);

        p.reflection_pressure *= 0.8f;
    }
}

bool psyche_aversive_alarm(const WorldState& s) {
    if (!on(s) || s.cfg.psyche.aversive_stop_fraction <= 0.0f) return false;
    std::size_t living = 0, flagged = 0;
    for (AgentId a = 0; a < s.psyche.size(); ++a) {
        if (!alive(s, a)) continue;
        ++living;
        if (s.psyche.of(a).aversive_days >= s.cfg.psyche.aversive_days) ++flagged;
    }
    return living > 0 && static_cast<float>(flagged) / static_cast<float>(living) >= s.cfg.psyche.aversive_stop_fraction;
}

}  // namespace ase
