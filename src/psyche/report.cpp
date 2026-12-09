#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <map>

#include "psyche/psyche.hpp"
#include "simulation/state.hpp"

namespace ase {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Vec2i, x, y)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(WorldModel, succ, fail, w_success, w_amount, experiences, updates)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Calibration, gain, offset)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PredictionRecord, tick, action, p_success, confidence, unknown, success, amount_error, context_bits, base_rate)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(DomainProgress, errors, head, count, learning_progress, intrinsic_total, stagnant_days)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SelfModel, competence, competence_n, sociability, generosity, exploration, industry, own_actions, curiosity, interest)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Hypothesis, id, created, last_evidence, origin, action, feature, predicts_lower_when_present, succ, fail,
                                   confidence, log_loss_pooled, log_loss_conditional, tested, status, text, sources)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Question, id, asked, topic, origin, action, other, text, categories, open, hypotheses, sources)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(LifeEvent, id, tick, kind, provenance, other, action, resource, importance, valence, chapter, ref)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Chapter, index, began, opened_by)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(OtherModel::ToldPlace, pos, resource, amount, when)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(OtherModel, other, coop_yes, coop_no, info_good, info_bad, seen, predicted_next, action_predictions,
                                   action_hits, coop_predictions, coop_hits, told, pending_coop, last_seen)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ReceivedPlace, pos, resource, from, when)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Goal, id, kind, origin, action, other, resource, question, set, progress, active, reached)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Imagined, tick, chosen, alternative, p_chosen, p_alternative, regret, resolved, came_true)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Reflection, id, tick, trigger, context, cites, thought, question, hypothesis, goal, model, effects,
                                   contamination, grounded, accepted, rejected_because, latency_ms, question_novelty, hypothesis_novelty)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PendingPrediction, open, tick, action, target, resource, x, p, amount, confidence, unknown)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Contradiction, tick, belief, believed, observed, revised)
// Without the bulky numeric parts (world model, progress, predictions, life, imagined), which psyche_to_json adds.
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Psyche, calibration, self, pending, last_context, last_alternatives,
                                   hypotheses, questions, chapters, others, received, goals, reflections, contradictions,
                                   workspace_wins, attention, attention_predicted, attention_predictions, attention_hits, surprise,
                                   reflection_pressure, regret_bias, aversive_days, last_stage, intrinsic_rewards, intrinsic_total,
                                   next_id, belief_revisions, strategy_reviews, fail_streak, seen_first, truth_window, truth_head, truth_count)

namespace {

bool alive(const WorldState& s, AgentId a) { return a < s.pop.size() && s.pop.alive[a]; }

float truth_rate(const Psyche& p, std::size_t k) {
    const auto n = p.truth_count[k];
    if (n == 0) return -1.0f;
    int ok = 0;
    for (std::size_t i = 0; i < n; ++i) ok += p.truth_window[k][i];
    return static_cast<float>(ok) / static_cast<float>(n);
}

float weight_norm(const WorldModel& m) {
    double s2 = 0.0;
    for (const auto& row : m.w_success)
        for (float w : row) s2 += static_cast<double>(w) * w;
    for (const auto& row : m.w_amount)
        for (float w : row) s2 += static_cast<double>(w) * w;
    return static_cast<float>(std::sqrt(s2));
}

float entropy(const std::map<std::string, int>& counts) {
    int total = 0;
    for (const auto& [k, v] : counts) total += v;
    if (total == 0) return 0.0f;
    double h = 0.0;
    for (const auto& [k, v] : counts)
        if (v > 0) {
            const double q = static_cast<double>(v) / total;
            h -= q * std::log2(q);
        }
    return static_cast<float>(h);
}

std::string action_str(ActionType a) { return std::string(action_name(a)); }

float base_brier(const std::deque<PredictionRecord>& r) {
    if (r.empty()) return 0.0f;
    float sum = 0.0f;
    for (const auto& p : r) {
        const float y = p.success ? 1.0f : 0.0f;
        sum += (p.base_rate - y) * (p.base_rate - y);
    }
    return sum / static_cast<float>(r.size());
}

}  // namespace

nlohmann::json psyche_to_json(const PsycheSystem& p) {
    auto out = nlohmann::json::array();
    for (const auto& x : p.all()) {
        nlohmann::json j = x;
        j["world"] = x.world;
        j["progress"] = x.progress;
        j["predictions"] = x.predictions;
        j["life"] = x.life;
        j["imagined"] = x.imagined;
        out.push_back(std::move(j));
    }
    return out;
}

void psyche_from_json(const nlohmann::json& j, PsycheSystem& p) {
    p.clear();
    if (!j.is_array() || j.empty()) return;
    j.get_to(p.all());
    for (std::size_t i = 0; i < j.size(); ++i) {
        auto& x = p.all()[i];
        j[i].at("world").get_to(x.world);
        j[i].at("progress").get_to(x.progress);
        j[i].at("predictions").get_to(x.predictions);
        j[i].at("life").get_to(x.life);
        j[i].at("imagined").get_to(x.imagined);
    }
}

namespace {
std::size_t heap(const std::string& t) { return t.capacity() > 15 ? t.capacity() + 1 : 0; }
template <class T>
std::size_t heap(const std::vector<T>& v) {
    return v.capacity() * sizeof(T);
}
template <class T>
std::size_t heap(const std::deque<T>& d) {
    return d.size() * sizeof(T);
}
std::size_t heap(const std::vector<std::string>& v) {
    std::size_t b = v.capacity() * sizeof(std::string);
    for (const auto& t : v) b += heap(t);
    return b;
}
}  // namespace

std::size_t psyche_bytes(const Psyche& p) {
    std::size_t b = sizeof(Psyche) + heap(p.predictions) + heap(p.last_alternatives) + heap(p.life) + heap(p.chapters) +
                    heap(p.received) + heap(p.goals) + heap(p.imagined) + heap(p.hypotheses) + heap(p.questions) + heap(p.others) +
                    heap(p.reflections) + heap(p.contradictions);
    for (const auto& h : p.hypotheses) b += heap(h.text) + heap(h.sources);
    for (const auto& q : p.questions) b += heap(q.text) + heap(q.categories) + heap(q.hypotheses) + heap(q.sources);
    for (const auto& o : p.others) b += heap(o.told);
    for (const auto& r : p.reflections)
        b += heap(r.trigger) + heap(r.context) + heap(r.cites) + heap(r.thought) + heap(r.question) + heap(r.hypothesis) + heap(r.goal) +
             heap(r.model) + heap(r.effects) + heap(r.contamination) + heap(r.rejected_because);
    for (const auto& c : p.contradictions) b += heap(c.belief);
    return b;
}

std::uint64_t psyche_hash(const WorldState& s) {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) {
        h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    };
    auto mixf = [&](float f) {
        std::uint32_t u;
        std::memcpy(&u, &f, sizeof u);
        mix(u);
    };
    for (const auto& p : s.psyche.all()) {
        for (const auto& row : p.world.w_success)
            for (float w : row) mixf(w);
        for (const auto& row : p.world.w_amount)
            for (float w : row) mixf(w);
        for (float c : p.world.succ) mixf(c);
        for (float c : p.world.fail) mixf(c);
        mixf(p.calibration.gain);
        mixf(p.calibration.offset);
        for (float c : p.self.competence) mixf(c);
        mixf(p.self.curiosity);
        mix(p.next_id);
        mix(p.hypotheses.size());
        mix(p.questions.size());
        mix(p.life.size());
        mix(p.goals.size());
        mix(p.others.size());
    }
    return h;
}

nlohmann::json psyche_agent_json(const WorldState& s, AgentId a) {
    if (!s.psyche.active() || a >= s.psyche.size()) return nullptr;
    const auto& p = s.psyche.of(a);
    nlohmann::json j;
    j["curiosity"] = p.self.curiosity;
    j["surprise"] = p.surprise;
    j["reflection_pressure"] = p.reflection_pressure;
    j["aversive_days"] = p.aversive_days;

    nlohmann::json self;
    self["conduct"] = {{"sociability", p.self.sociability}, {"generosity", p.self.generosity}, {"exploration", p.self.exploration},
                       {"industry", p.self.industry}, {"own_actions", p.self.own_actions}};
    nlohmann::json interests;
    for (std::size_t d = 0; d < kDomainCount; ++d) interests[to_string(static_cast<Domain>(d))] = p.self.interest[d];
    self["interests"] = interests;
    nlohmann::json comp = nlohmann::json::array();
    for (std::size_t k = 0; k < kActionCount; ++k) {
        if (p.self.competence_n[k] == 0 && p.world.experiences[k] == 0) continue;
        comp.push_back({{"action", action_str(static_cast<ActionType>(k))},
                        {"believed", p.self.competence[k]},
                        {"n", p.self.competence_n[k]},
                        {"actual_recent", truth_rate(p, k)},  // engine-side, for evaluation; the agent never reads it
                        {"experiences", p.world.experiences[k]},
                        {"p_success_now", predict_success(p.world, static_cast<ActionType>(k), p.last_context)},
                        {"learning_progress", p.progress[k].learning_progress},
                        {"intrinsic_total", p.progress[k].intrinsic_total},
                        {"unpredictable", p.progress[k].stagnant_days >= 3}});
    }
    self["actions"] = comp;
    j["self_model"] = self;

    j["world_model"] = {{"updates", p.world.updates}, {"weight_norm", weight_norm(p.world)},
                        {"parameters", 2 * kActionCount * kContextFeatures + 2 * kActionCount}};
    j["metacognition"] = {{"calibration_gain", p.calibration.gain}, {"calibration_offset", p.calibration.offset},
                          {"brier", brier_score(p.predictions)}, {"ece", expected_calibration_error(p.predictions)},
                          {"predictions", p.predictions.size()}, {"belief_revisions", p.belief_revisions},
                          {"strategy_reviews", p.strategy_reviews}};
    nlohmann::json preds = nlohmann::json::array();
    for (auto it = p.predictions.rbegin(); it != p.predictions.rend() && preds.size() < 20; ++it)
        preds.push_back({{"tick", it->tick}, {"action", action_str(it->action)}, {"p", it->p_success}, {"confidence", it->confidence},
                         {"unknown", it->unknown}, {"success", it->success}});
    j["recent_predictions"] = preds;

    nlohmann::json hyps = nlohmann::json::array();
    for (const auto& h : p.hypotheses)
        hyps.push_back({{"id", h.id}, {"origin", to_string(h.origin)}, {"status", to_string(h.status)}, {"action", action_str(h.action)},
                        {"feature", context_feature_name(h.feature)}, {"lower_when_present", h.predicts_lower_when_present},
                        {"confidence", h.confidence}, {"tested", h.tested}, {"absent", {h.succ[0], h.fail[0]}},
                        {"present", {h.succ[1], h.fail[1]}}, {"log_loss_gain", h.log_loss_pooled - h.log_loss_conditional},
                        {"text", h.text}, {"sources", h.sources}, {"created", h.created}});
    j["hypotheses"] = hyps;
    nlohmann::json qs = nlohmann::json::array();
    for (const auto& q : p.questions)
        qs.push_back({{"id", q.id}, {"topic", to_string(q.topic)}, {"origin", to_string(q.origin)}, {"action", action_str(q.action)},
                      {"other", q.other == kNoAgent ? -1 : static_cast<std::int64_t>(q.other)}, {"text", q.text},
                      {"categories", q.categories}, {"open", q.open}, {"hypotheses", q.hypotheses}, {"sources", q.sources}, {"asked", q.asked}});
    j["questions"] = qs;
    nlohmann::json life = nlohmann::json::array();
    for (const auto& e : p.life)
        life.push_back({{"id", e.id}, {"tick", e.tick}, {"kind", to_string(e.kind)}, {"provenance", to_string(e.provenance)},
                        {"other", e.other == kNoAgent ? -1 : static_cast<std::int64_t>(e.other)}, {"action", action_str(e.action)},
                        {"importance", e.importance}, {"valence", e.valence}, {"chapter", e.chapter}, {"ref", e.ref}});
    j["life"] = life;
    nlohmann::json chapters = nlohmann::json::array();
    for (const auto& c : p.chapters) chapters.push_back({{"index", c.index}, {"began", c.began}, {"opened_by", to_string(c.opened_by)}});
    j["chapters"] = chapters;

    nlohmann::json others = nlohmann::json::array();
    for (const auto& m : p.others) {
        int false_beliefs = 0;
        for (const auto& t : m.told) {
            const auto& places = s.memory.of(a).places;
            const bool i_still_know = std::any_of(places.begin(), places.end(), [&](const KnownPlace& k) { return k.pos == t.pos && k.resource == t.resource; });
            false_beliefs += i_still_know ? 0 : 1;
        }
        others.push_back({{"other", m.other}, {"cooperation", m.coop_yes / (m.coop_yes + m.coop_no)},
                          {"information_reliability", m.info_good / (m.info_good + m.info_bad)},
                          {"predicted_action", m.predicted_next == ActionType::Count ? std::string() : action_str(m.predicted_next)},
                          {"action_accuracy", m.action_predictions ? static_cast<float>(m.action_hits) / m.action_predictions : -1.0f},
                          {"cooperation_accuracy", m.coop_predictions ? static_cast<float>(m.coop_hits) / m.coop_predictions : -1.0f},
                          {"places_told", m.told.size()}, {"attributed_false_beliefs", false_beliefs}, {"last_seen", m.last_seen}});
    }
    j["theory_of_mind"] = others;

    nlohmann::json goals = nlohmann::json::array();
    for (const auto& g : p.goals)
        goals.push_back({{"id", g.id}, {"kind", to_string(g.kind)}, {"origin", to_string(g.origin)}, {"action", action_str(g.action)},
                         {"other", g.other == kNoAgent ? -1 : static_cast<std::int64_t>(g.other)}, {"set", g.set},
                         {"progress", g.progress}, {"active", g.active}, {"reached", g.reached}});
    j["goals"] = goals;
    nlohmann::json imagined = nlohmann::json::array();
    for (const auto& im : p.imagined)
        imagined.push_back({{"tick", im.tick}, {"chosen", action_str(im.chosen)}, {"alternative", action_str(im.alternative)},
                            {"p_alternative", im.p_alternative}, {"regret", im.regret}, {"resolved", im.resolved}, {"came_true", im.came_true}});
    j["imagined"] = imagined;
    nlohmann::json refl = nlohmann::json::array();
    for (const auto& r : p.reflections)
        refl.push_back({{"id", r.id}, {"tick", r.tick}, {"trigger", r.trigger}, {"thought", r.thought}, {"question", r.question},
                        {"hypothesis", r.hypothesis}, {"goal", r.goal}, {"context", r.context}, {"cites", r.cites},
                        {"effects", r.effects}, {"contamination", r.contamination}, {"grounded", r.grounded},
                        {"accepted", r.accepted}, {"rejected_because", r.rejected_because}, {"model", r.model},
                        {"question_novelty", r.question_novelty}, {"hypothesis_novelty", r.hypothesis_novelty}});
    j["reflections"] = refl;
    nlohmann::json contra = nlohmann::json::array();
    for (const auto& c : p.contradictions)
        contra.push_back({{"tick", c.tick}, {"belief", c.belief}, {"believed", c.believed}, {"observed", c.observed}, {"revised", c.revised}});
    j["contradictions"] = contra;
    nlohmann::json ws;
    for (std::size_t c = 0; c < p.workspace_wins.size(); ++c) ws[to_string(static_cast<WorkspaceContent>(c))] = p.workspace_wins[c];
    j["workspace"] = {{"wins", ws}, {"attention", to_string(p.attention)},
                      {"attention_schema_accuracy", p.attention_predictions ? static_cast<float>(p.attention_hits) / p.attention_predictions : -1.0f}};
    return j;
}

nlohmann::json psyche_json(const WorldState& s) {
    if (!s.cfg.psyche.enabled || !s.psyche.active()) return {{"enabled", false}};
    std::deque<PredictionRecord> pooled;
    std::size_t living = 0, flagged = 0;
    double self_err = 0.0;
    int self_n = 0;
    int unknown_n = 0, unknown_wrong = 0, known_n = 0, known_wrong = 0;
    double intrinsic = 0.0, wnorm = 0.0;
    std::uint64_t intrinsic_events = 0, revisions = 0, reviews = 0, contradictions = 0;
    std::map<std::string, int> hyp_status, q_topic, q_category, goal_kind, goal_reached, goal_abandoned, interest_mode, life_kinds;
    int ll_n = 0;
    double ll_gain = 0.0;
    int coop_pred = 0, coop_hit = 0, act_pred = 0, act_hit = 0, false_beliefs = 0, told = 0;
    int imag = 0, imag_resolved = 0, imag_true = 0;
    int refl = 0, refl_accepted = 0, refl_contaminated = 0, refl_ungrounded = 0;
    double novelty_q = 0.0, novelty_h = 0.0;
    int novelty_qn = 0, novelty_hn = 0;
    int attn_pred = 0, attn_hit = 0;
    nlohmann::json inquiry = nlohmann::json::array();
    std::vector<const Psyche*> sample;
    for (AgentId a = 0; a < s.psyche.size(); ++a) {
        const auto& p = s.psyche.of(a);
        for (const auto& r : p.predictions) {
            pooled.push_back(r);
            const bool wrong = (r.p_success >= 0.5f) != r.success;
            if (r.unknown) {
                ++unknown_n;
                unknown_wrong += wrong;
            } else {
                ++known_n;
                known_wrong += wrong;
            }
        }
        if (alive(s, a)) {
            ++living;
            flagged += p.aversive_days >= s.cfg.psyche.aversive_days ? 1 : 0;
            if (sample.size() < 64) sample.push_back(&p);
        }
        for (std::size_t k = 0; k < kActionCount; ++k) {
            const float t = truth_rate(p, k);
            if (t >= 0.0f && p.self.competence_n[k] >= 5 && p.truth_count[k] >= 5) {
                self_err += std::abs(p.self.competence[k] - t);
                ++self_n;
            }
        }
        intrinsic += p.intrinsic_total;
        intrinsic_events += p.intrinsic_rewards;
        wnorm += weight_norm(p.world);
        revisions += p.belief_revisions;
        reviews += p.strategy_reviews;
        contradictions += p.contradictions.size();
        if (p.self.own_actions > 0) {
            const auto top = std::max_element(p.self.interest.begin(), p.self.interest.end());
            interest_mode[*top > 0.01f ? to_string(static_cast<Domain>(top - p.self.interest.begin())) : "none"]++;
        }
        for (const auto& h : p.hypotheses) {
            hyp_status[std::string(to_string(h.origin)) + ":" + to_string(h.status)]++;
            if (h.status == HypothesisStatus::Supported && h.tested > 0) {
                ll_gain += (h.log_loss_pooled - h.log_loss_conditional) / h.tested;
                ++ll_n;
            }
        }
        for (const auto& q : p.questions) {
            q_topic[to_string(q.topic)]++;
            for (const auto& c : q.categories) q_category[c]++;
            const bool inquiry_like = std::any_of(q.categories.begin(), q.categories.end(), [](const std::string& c) {
                return c == "origin" || c == "nature_of_world" || c == "artificial_world" || c == "purpose" || c == "identity";
            });
            if (inquiry_like && inquiry.size() < 200)
                inquiry.push_back({{"agent", a}, {"tick", q.asked}, {"kind", "question"}, {"text", q.text}, {"categories", q.categories}, {"sources", q.sources}});
        }
        for (const auto& h : p.hypotheses) {
            if (h.text.empty()) continue;
            const auto cats = inquiry_categories(h.text);
            const bool inquiry_like = std::any_of(cats.begin(), cats.end(), [](const std::string& c) {
                return c == "origin" || c == "nature_of_world" || c == "artificial_world";
            });
            if (inquiry_like && inquiry.size() < 200)
                inquiry.push_back({{"agent", a}, {"tick", h.created}, {"kind", "hypothesis"}, {"text", h.text}, {"categories", cats}, {"sources", h.sources}});
        }
        for (const auto& g : p.goals) {
            goal_kind[to_string(g.kind)]++;
            if (g.reached) goal_reached[to_string(g.kind)]++;
            if (!g.active && !g.reached) goal_abandoned[to_string(g.kind)]++;
        }
        for (const auto& e : p.life) life_kinds[to_string(e.kind)]++;
        for (const auto& m : p.others) {
            coop_pred += m.coop_predictions;
            coop_hit += m.coop_hits;
            act_pred += m.action_predictions;
            act_hit += m.action_hits;
            told += static_cast<int>(m.told.size());
            for (const auto& t : m.told) {
                const auto& places = s.memory.of(a).places;
                false_beliefs += std::any_of(places.begin(), places.end(), [&](const KnownPlace& k) { return k.pos == t.pos && k.resource == t.resource; }) ? 0 : 1;
            }
        }
        for (const auto& im : p.imagined) {
            ++imag;
            imag_resolved += im.resolved;
            imag_true += im.resolved && im.came_true;
        }
        for (const auto& r : p.reflections) {
            ++refl;
            refl_accepted += r.accepted;
            refl_contaminated += !r.contamination.empty();
            refl_ungrounded += !r.grounded;
            if (r.accepted && r.question_novelty >= 0.0f) {
                novelty_q += r.question_novelty;
                ++novelty_qn;
            }
            if (r.accepted && r.hypothesis_novelty >= 0.0f) {
                novelty_h += r.hypothesis_novelty;
                ++novelty_hn;
            }
        }
        attn_pred += static_cast<int>(p.attention_predictions);
        attn_hit += static_cast<int>(p.attention_hits);
    }
    double divergence = 0.0;
    int pairs = 0;
    for (std::size_t i = 0; i < sample.size(); ++i)
        for (std::size_t k = i + 1; k < sample.size(); ++k) {
            double d2 = 0.0;
            for (std::size_t r = 0; r < kActionCount; ++r)
                for (std::size_t c = 0; c < kContextFeatures; ++c) {
                    const double d = sample[i]->world.w_success[r][c] - sample[k]->world.w_success[r][c];
                    d2 += d * d;
                }
            divergence += std::sqrt(d2);
            ++pairs;
        }
    const auto n = static_cast<double>(std::max<std::size_t>(1, s.psyche.size()));
    auto rate = [](int hit, int total) { return total > 0 ? static_cast<double>(hit) / total : -1.0; };
    const auto& c = s.cfg.psyche;
    nlohmann::json by_action = nlohmann::json::object(), by_knowledge = nlohmann::json::object();
    {
        std::map<std::string, std::deque<PredictionRecord>> groups, knowledge;
        for (const auto& r : pooled) {
            groups[action_str(r.action)].push_back(r);
            knowledge[r.unknown ? "unknown" : "known"].push_back(r);
        }
        auto summary = [](const std::deque<PredictionRecord>& g) {
            const auto ok = std::count_if(g.begin(), g.end(), [](const PredictionRecord& r) { return r.success; });
            return nlohmann::json{{"n", g.size()}, {"brier", brier_score(g)}, {"brier_base_rate", base_brier(g)},
                                  {"success_rate", g.empty() ? 0.0 : static_cast<double>(ok) / static_cast<double>(g.size())}};
        };
        for (const auto& [k, g] : groups) by_action[k] = summary(g);
        for (const auto& [k, g] : knowledge) by_knowledge[k] = summary(g);
    }
    return {
        {"enabled", true},
        {"busy_ms", {{"total", s.psyche.busy_ms}, {"before_decision", s.psyche.busy_by_entry_ms[0]},
                     {"decision_applied", s.psyche.busy_by_entry_ms[1]}, {"event", s.psyche.busy_by_entry_ms[2]},
                     {"daily", s.psyche.busy_by_entry_ms[3]}}},
        {"mechanisms", {{"world_model", c.world_model}, {"curiosity", c.curiosity}, {"metacognition", c.metacognition}, {"self_model", c.self_model},
                        {"theory_of_mind", c.theory_of_mind}, {"hypotheses", c.hypotheses}, {"imagination", c.imagination}, {"goals", c.goals},
                        {"workspace", c.workspace}, {"reflection", c.reflection}}},
        {"world_model", {{"predictions", pooled.size()}, {"brier", brier_score(pooled)}, {"brier_base_rate", base_brier(pooled)}, {"brier_chance", 0.25}, {"mean_weight_norm", wnorm / n},
                         {"mean_pairwise_divergence", pairs ? divergence / pairs : 0.0}, {"by_action", by_action}, {"by_knowledge", by_knowledge}}},
        {"metacognition", {{"ece", expected_calibration_error(pooled)}, {"error_rate_when_unknown", rate(unknown_wrong, unknown_n)},
                           {"error_rate_when_known", rate(known_wrong, known_n)}, {"unknown_predictions", unknown_n},
                           {"belief_revisions", revisions}, {"strategy_reviews", reviews}, {"contradictions", contradictions}}},
        {"self_model", {{"mean_abs_competence_error", self_n ? self_err / self_n : -1.0}, {"pairs", self_n}}},
        {"curiosity", {{"intrinsic_total", intrinsic}, {"intrinsic_events", intrinsic_events}, {"dominant_interest", interest_mode},
                       {"interest_entropy_bits", entropy(interest_mode)}}},
        {"hypotheses", {{"by_status", hyp_status}, {"supported_mean_log_loss_gain_per_test", ll_n ? ll_gain / ll_n : 0.0}, {"supported_n", ll_n}}},
        {"questions", {{"by_topic", q_topic}, {"language_categories", q_category}}},
        {"theory_of_mind", {{"cooperation_accuracy", rate(coop_hit, coop_pred)}, {"cooperation_predictions", coop_pred},
                            {"action_accuracy", rate(act_hit, act_pred)}, {"action_predictions", act_pred},
                            {"places_told_tracked", told}, {"attributed_false_beliefs", false_beliefs}}},
        {"imagination", {{"imagined", imag}, {"resolved", imag_resolved}, {"came_true_rate", rate(imag_true, imag_resolved)}}},
        {"goals", {{"set", goal_kind}, {"reached", goal_reached}, {"abandoned", goal_abandoned}}},
        {"autobiography", life_kinds},
        {"workspace", {{"attention_schema_accuracy", rate(attn_hit, attn_pred)}}},
        {"reflection", {{"attempted", refl}, {"accepted", refl_accepted}, {"ungrounded", refl_ungrounded}, {"contaminated", refl_contaminated},
                        {"mean_question_novelty", novelty_qn ? novelty_q / novelty_qn : -1.0}, {"mean_hypothesis_novelty", novelty_hn ? novelty_h / novelty_hn : -1.0}}},
        {"reality_inquiry", inquiry},
        {"aversive", {{"living", living}, {"flagged", flagged}}},
    };
}

}  // namespace ase
