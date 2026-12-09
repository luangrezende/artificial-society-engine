#include "host/mind_detail.hpp"

#include "psyche/psyche.hpp"
#include "simulation/state.hpp"

namespace ase {

namespace {
std::string name_or_empty(const WorldState& s, std::int64_t id) {
    return id >= 0 && static_cast<std::size_t>(id) < s.pop.size() ? s.pop.names[static_cast<std::size_t>(id)] : std::string();
}
}  // namespace

std::shared_ptr<const view::MindDetail> build_mind_detail(const WorldState& s, AgentId a) {
    const auto j = psyche_agent_json(s, a);
    if (j.is_null()) return nullptr;
    auto d = std::make_shared<view::MindDetail>();
    d->id = a;
    d->name = s.pop.names[a];
    d->curiosity = j["curiosity"];
    d->surprise = j["surprise"];
    d->reflection_pressure = j["reflection_pressure"];
    d->aversive_days = j["aversive_days"];
    const auto& self = j["self_model"];
    for (auto it = self["interests"].begin(); it != self["interests"].end(); ++it) d->interests.emplace_back(it.key(), it.value().get<float>());
    for (const char* k : {"sociability", "generosity", "exploration", "industry"}) d->conduct.emplace_back(k, self["conduct"][k].get<float>());
    for (const auto& x : self["actions"])
        d->actions.push_back({x["action"], x["believed"], x["actual_recent"], x["p_success_now"], x["learning_progress"], x["intrinsic_total"],
                              x["n"], x["experiences"], x["unpredictable"]});
    d->world_updates = j["world_model"]["updates"];
    d->world_parameters = j["world_model"]["parameters"];
    d->world_weight_norm = j["world_model"]["weight_norm"];
    const auto& m = j["metacognition"];
    d->calibration_gain = m["calibration_gain"];
    d->calibration_offset = m["calibration_offset"];
    d->brier = m["brier"];
    d->ece = m["ece"];
    d->predictions = m["predictions"];
    d->belief_revisions = m["belief_revisions"];
    d->strategy_reviews = m["strategy_reviews"];
    for (const auto& x : j["recent_predictions"]) d->recent_predictions.push_back({x["tick"], x["action"], x["p"], x["confidence"], x["unknown"], x["success"]});
    for (const auto& x : j["hypotheses"]) {
        view::MindHypothesis h;
        h.id = x["id"];
        h.origin = x["origin"];
        h.status = x["status"];
        h.action = x["action"];
        h.feature = x["feature"];
        h.text = x["text"];
        h.lower_when_present = x["lower_when_present"];
        h.confidence = x["confidence"];
        h.log_loss_gain = x["log_loss_gain"];
        h.tested = x["tested"];
        h.sources = x["sources"].get<std::vector<std::uint32_t>>();
        h.created = x["created"];
        d->hypotheses.push_back(std::move(h));
    }
    for (const auto& x : j["questions"]) {
        view::MindQuestion q;
        q.id = x["id"];
        q.topic = x["topic"];
        q.origin = x["origin"];
        q.action = x["action"];
        q.other = name_or_empty(s, x["other"].get<std::int64_t>());
        q.text = x["text"];
        q.categories = x["categories"].get<std::vector<std::string>>();
        q.open = x["open"];
        q.sources = x["sources"].get<std::vector<std::uint32_t>>();
        q.hypotheses = x["hypotheses"].get<std::vector<std::uint32_t>>();
        q.asked = x["asked"];
        d->questions.push_back(std::move(q));
    }
    for (const auto& x : j["life"])
        d->life.push_back({x["id"], x["tick"], x["kind"], x["provenance"], name_or_empty(s, x["other"].get<std::int64_t>()), x["action"],
                           x["importance"], x["valence"], x["chapter"], x["ref"]});
    for (const auto& x : j["theory_of_mind"]) {
        view::MindOther o;
        o.id = x["other"];
        o.name = name_or_empty(s, o.id);
        o.cooperation = x["cooperation"];
        o.reliability = x["information_reliability"];
        o.action_accuracy = x["action_accuracy"];
        o.cooperation_accuracy = x["cooperation_accuracy"];
        o.predicted_action = x["predicted_action"];
        o.places_told = x["places_told"];
        o.false_beliefs = x["attributed_false_beliefs"];
        d->others.push_back(std::move(o));
    }
    for (const auto& x : j["goals"])
        d->goals.push_back({x["id"], x["kind"], x["origin"], x["action"], name_or_empty(s, x["other"].get<std::int64_t>()), x["set"], x["progress"],
                            x["active"], x["reached"]});
    for (const auto& x : j["imagined"])
        d->imagined.push_back({x["tick"], x["chosen"], x["alternative"], x["p_alternative"], x["regret"], x["resolved"], x["came_true"]});
    for (const auto& x : j["reflections"]) {
        view::MindReflection r;
        r.id = x["id"];
        r.tick = x["tick"];
        r.trigger = x["trigger"];
        r.thought = x["thought"];
        r.question = x["question"];
        r.hypothesis = x["hypothesis"];
        r.goal = x["goal"];
        r.model = x["model"];
        r.rejected_because = x["rejected_because"];
        r.context = x["context"].get<std::vector<std::uint32_t>>();
        r.cites = x["cites"].get<std::vector<std::uint32_t>>();
        r.effects = x["effects"].get<std::vector<std::string>>();
        r.contamination = x["contamination"].get<std::vector<std::string>>();
        r.grounded = x["grounded"];
        r.accepted = x["accepted"];
        d->reflections.push_back(std::move(r));
    }
    for (const auto& x : j["contradictions"]) d->contradictions.push_back({x["tick"], x["belief"], x["believed"], x["observed"]});
    for (auto it = j["workspace"]["wins"].begin(); it != j["workspace"]["wins"].end(); ++it) d->workspace_wins.emplace_back(it.key(), it.value().get<int>());
    d->attention = j["workspace"]["attention"];
    d->attention_schema_accuracy = j["workspace"]["attention_schema_accuracy"];
    return d;
}

}  // namespace ase
