#include <array>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "psyche/psyche.hpp"

namespace ase {

namespace {

constexpr std::uint64_t kMaxItems = 1u << 24;

class Out {
public:
    static constexpr bool kReading = false;
    template <typename T>
    void raw(const T& v) {
        out.append(reinterpret_cast<const char*>(&v), sizeof v);
    }
    void bytes(std::string& s) { out.append(s); }
    std::uint64_t count(std::uint64_t n) {
        raw(n);
        return n;
    }
    std::string out;
};

class In {
public:
    static constexpr bool kReading = true;
    explicit In(std::string_view in) : in_(in) {}
    template <typename T>
    void raw(T& v) {
        need(sizeof v);
        std::memcpy(&v, in_.data() + pos_, sizeof v);
        pos_ += sizeof v;
    }
    void bytes(std::string& s) {
        need(s.size());
        std::memcpy(s.data(), in_.data() + pos_, s.size());
        pos_ += s.size();
    }
    std::uint64_t count(std::uint64_t) {
        std::uint64_t n = 0;
        raw(n);
        if (n > kMaxItems) throw std::runtime_error("psyche blob: implausible list size");
        return n;
    }
    bool done() const { return pos_ == in_.size(); }

private:
    void need(std::size_t n) const {
        if (in_.size() - pos_ < n) throw std::runtime_error("psyche blob: truncated");
    }
    std::string_view in_;
    std::size_t pos_ = 0;
};

// Scalars, enums and arrays of them have no padding, so their bytes are exactly their value; every struct is
// written field by field, never whole, so padding never reaches the file.
template <typename T>
struct Flat : std::bool_constant<std::is_arithmetic_v<T> || std::is_enum_v<T> || std::is_same_v<T, Vec2i>> {};
template <typename T, std::size_t N>
struct Flat<std::array<T, N>> : Flat<T> {};

template <class Ar> void io(Ar& ar, std::string& s);
template <class Ar, typename T> void io(Ar& ar, std::vector<T>& v);
template <class Ar, typename T> void io(Ar& ar, std::deque<T>& v);
template <class Ar, typename T, std::size_t N> void io(Ar& ar, std::array<T, N>& v);
template <class Ar> void io(Ar& ar, WorldModel& m);
template <class Ar> void io(Ar& ar, Calibration& c);
template <class Ar> void io(Ar& ar, SelfModel& m);
template <class Ar> void io(Ar& ar, DomainProgress& d);
template <class Ar> void io(Ar& ar, PredictionRecord& r);
template <class Ar> void io(Ar& ar, PendingPrediction& p);
template <class Ar> void io(Ar& ar, Hypothesis& h);
template <class Ar> void io(Ar& ar, Question& q);
template <class Ar> void io(Ar& ar, LifeEvent& e);
template <class Ar> void io(Ar& ar, Chapter& c);
template <class Ar> void io(Ar& ar, OtherModel::ToldPlace& t);
template <class Ar> void io(Ar& ar, OtherModel& m);
template <class Ar> void io(Ar& ar, ReceivedPlace& r);
template <class Ar> void io(Ar& ar, Goal& g);
template <class Ar> void io(Ar& ar, Imagined& m);
template <class Ar> void io(Ar& ar, Reflection& r);
template <class Ar> void io(Ar& ar, Contradiction& c);
template <class Ar> void io(Ar& ar, Psyche& p);

template <class Ar, typename T>
void item(Ar& ar, T& v) {
    if constexpr (Flat<T>::value) ar.raw(v);
    else io(ar, v);
}

template <class Ar, typename... T>
void fields(Ar& ar, T&... v) {
    (item(ar, v), ...);
}

template <class Ar>
void io(Ar& ar, std::string& s) {
    const auto n = ar.count(s.size());
    if constexpr (Ar::kReading) s.resize(static_cast<std::size_t>(n));
    ar.bytes(s);
}

template <class Ar, typename T>
void io(Ar& ar, std::vector<T>& v) {
    const auto n = ar.count(v.size());
    if constexpr (Ar::kReading) v.resize(static_cast<std::size_t>(n));
    for (auto& x : v) item(ar, x);
}

template <class Ar, typename T>
void io(Ar& ar, std::deque<T>& v) {
    const auto n = ar.count(v.size());
    if constexpr (Ar::kReading) v.resize(static_cast<std::size_t>(n));
    for (auto& x : v) item(ar, x);
}

template <class Ar, typename T, std::size_t N>
void io(Ar& ar, std::array<T, N>& v) {
    for (auto& x : v) item(ar, x);
}

template <class Ar> void io(Ar& ar, WorldModel& m) { fields(ar, m.succ, m.fail, m.w_success, m.w_amount, m.experiences, m.updates); }
template <class Ar> void io(Ar& ar, Calibration& c) { fields(ar, c.gain, c.offset); }
template <class Ar>
void io(Ar& ar, SelfModel& m) {
    fields(ar, m.competence, m.competence_n, m.sociability, m.generosity, m.exploration, m.industry, m.own_actions, m.curiosity, m.interest);
}
template <class Ar>
void io(Ar& ar, DomainProgress& d) {
    fields(ar, d.errors, d.head, d.count, d.learning_progress, d.intrinsic_total, d.stagnant_days);
}
template <class Ar>
void io(Ar& ar, PredictionRecord& r) {
    fields(ar, r.tick, r.action, r.p_success, r.confidence, r.unknown, r.success, r.amount_error, r.context_bits, r.base_rate);
}
template <class Ar>
void io(Ar& ar, PendingPrediction& p) {
    fields(ar, p.open, p.tick, p.action, p.target, p.resource, p.x, p.p, p.amount, p.confidence, p.unknown);
}
template <class Ar>
void io(Ar& ar, Hypothesis& h) {
    fields(ar, h.id, h.created, h.last_evidence, h.origin, h.action, h.feature, h.predicts_lower_when_present, h.succ, h.fail, h.confidence,
           h.log_loss_pooled, h.log_loss_conditional, h.tested, h.status, h.text, h.sources);
}
template <class Ar>
void io(Ar& ar, Question& q) {
    fields(ar, q.id, q.asked, q.topic, q.origin, q.action, q.other, q.text, q.categories, q.open, q.hypotheses, q.sources);
}
template <class Ar>
void io(Ar& ar, LifeEvent& e) {
    fields(ar, e.id, e.tick, e.kind, e.provenance, e.other, e.action, e.resource, e.importance, e.valence, e.chapter, e.ref);
}
template <class Ar> void io(Ar& ar, Chapter& c) { fields(ar, c.index, c.began, c.opened_by); }
template <class Ar> void io(Ar& ar, OtherModel::ToldPlace& t) { fields(ar, t.pos, t.resource, t.amount, t.when); }
template <class Ar>
void io(Ar& ar, OtherModel& m) {
    fields(ar, m.other, m.coop_yes, m.coop_no, m.info_good, m.info_bad, m.seen, m.predicted_next, m.action_predictions, m.action_hits,
           m.coop_predictions, m.coop_hits, m.told, m.pending_coop, m.last_seen);
}
template <class Ar> void io(Ar& ar, ReceivedPlace& r) { fields(ar, r.pos, r.resource, r.from, r.when); }
template <class Ar>
void io(Ar& ar, Goal& g) {
    fields(ar, g.id, g.kind, g.origin, g.action, g.other, g.resource, g.question, g.set, g.progress, g.active, g.reached);
}
template <class Ar>
void io(Ar& ar, Imagined& m) {
    fields(ar, m.tick, m.chosen, m.alternative, m.p_chosen, m.p_alternative, m.regret, m.resolved, m.came_true);
}
template <class Ar>
void io(Ar& ar, Reflection& r) {
    fields(ar, r.id, r.tick, r.trigger, r.context, r.cites, r.thought, r.question, r.hypothesis, r.goal, r.model, r.effects, r.contamination,
           r.grounded, r.accepted, r.rejected_because, r.latency_ms, r.question_novelty, r.hypothesis_novelty);
}
template <class Ar> void io(Ar& ar, Contradiction& c) { fields(ar, c.tick, c.belief, c.believed, c.observed, c.revised); }
template <class Ar>
void io(Ar& ar, Psyche& p) {
    fields(ar, p.world, p.calibration, p.self, p.progress, p.predictions, p.pending, p.last_context, p.last_alternatives, p.hypotheses,
           p.questions, p.life, p.chapters, p.others, p.received, p.goals, p.imagined, p.reflections, p.contradictions, p.workspace_wins,
           p.attention, p.attention_predicted, p.attention_predictions, p.attention_hits, p.surprise, p.reflection_pressure, p.regret_bias,
           p.aversive_days, p.last_stage, p.intrinsic_rewards, p.intrinsic_total, p.next_id, p.belief_revisions, p.strategy_reviews,
           p.fail_streak, p.seen_first, p.truth_window, p.truth_head, p.truth_count);
}

}  // namespace

std::string psyche_to_blob(const PsycheSystem& p) {
    if (!p.active()) return {};
    Out out;
    auto& people = const_cast<std::vector<Psyche>&>(p.all());  // io is shared with reading; Out only reads its argument
    io(out, people);
    return std::move(out.out);
}

void psyche_from_blob(std::string_view blob, PsycheSystem& p) {
    p.clear();
    if (blob.empty()) return;
    In in(blob);
    io(in, p.all());
    if (!in.done()) throw std::runtime_error("psyche blob: trailing bytes");
}

}  // namespace ase
