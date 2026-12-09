#include "cognition/cognition.hpp"

#include <algorithm>
#include <format>

#include "actions/actions.hpp"
#include "cognition/utility_policy.hpp"

namespace ase {

namespace {
constexpr int kReflectEveryTicks = 4 * kTicksPerHour;
}

float decision_priority(const AgentObservation& o) {
    float urgency = std::max(o.needs.hunger, o.needs.thirst) / 100.0f;
    float event = 0.0f;
    switch (o.trigger) {
        case Trigger::Critical: event = 1.0f; break;
        case Trigger::Proposal: event = 0.8f; break;
        case Trigger::Failure: event = 0.5f; break;
        case Trigger::NewInfo: event = 0.3f; break;
        case Trigger::Stranger: event = 0.3f; break;
        default: event = 0.1f; break;
    }
    return urgency + event;
}

StandardCognition::StandardCognition(const CognitionConfig& cfg, std::shared_ptr<IInferenceBackend> backend, std::uint64_t seed,
                                     InferenceMetrics& im, CognitionMetrics& cm)
    : cfg_(cfg), backend_(std::move(backend)), seed_(seed), im_(im), cm_(cm) {
    if (cfg_.mode != CognitionMode::Baseline && backend_)
        scheduler_ = std::make_unique<InferenceScheduler>(backend_, cfg_.inference.slots,
                                                          static_cast<std::size_t>(std::max(1, cfg_.max_queue)), im_);
}

StandardCognition::~StandardCognition() { shutdown(); }

void StandardCognition::shutdown() {
    if (scheduler_) scheduler_->stop();
}

std::string StandardCognition::describe() const {
    std::string s = to_string(cfg_.mode);
    if (backend_ && cfg_.mode != CognitionMode::Baseline) s += " via " + backend_->describe();
    return s;
}

bool StandardCognition::route_to_llm(const DecisionRequest& req) const {
    if (req.obs.stage == LifeStage::Child) return false;
    switch (cfg_.mode) {
        case CognitionMode::Baseline: return false;
        case CognitionMode::PureLlm: return true;
        case CognitionMode::Hybrid: {
            Tick last = req.agent < last_llm_.size() ? last_llm_[req.agent] : 0;
            bool never = req.agent >= last_llm_.size() || last_llm_[req.agent] == 0;
            return never || needs_deliberation(req.obs, last, kReflectEveryTicks);
        }
        case CognitionMode::Replay: return false;
    }
    return false;
}

DecisionResult StandardCognition::utility(const DecisionRequest& req, DecisionSource source, std::string error) {
    Rng rng(mix_seed(seed_, req.agent), req.tick + 1);
    DecisionResult r;
    r.agent = req.agent;
    r.requested = req.tick;
    r.trigger = req.trigger;
    const bool neural = req.obs.neural && source == DecisionSource::Utility;
    r.decision = neural ? *req.obs.neural : utility_decide(req.obs, rng, cfg_.utility);
    r.decision.source = neural ? DecisionSource::Neural : source;
    r.error = std::move(error);
    if (source == DecisionSource::Fallback) {
        ++cm_.fallback_decisions;
        im_.fallbacks.fetch_add(1);
    } else if (neural) {
        ++cm_.neural_decisions;
    } else {
        ++cm_.utility_decisions;
    }
    return r;
}

void StandardCognition::submit(DecisionRequest req) {
    if (!route_to_llm(req)) {
        ready_.push_back(utility(req, DecisionSource::Utility));
        return;
    }
    if (req.agent >= last_llm_.size()) last_llm_.resize(req.agent + 1, 0);
    last_llm_[req.agent] = std::max<Tick>(req.tick, 1);
    std::uint64_t id = next_id_++;
    waiting_.emplace(id, Waiting{std::move(req), 0});
    send(id);
}

void StandardCognition::send(std::uint64_t id) {
    auto& w = waiting_.at(id);
    ++w.attempts;
    InferenceJob job;
    job.id = id;
    job.priority = w.req.priority;
    job.request.id = id;
    job.request.system = std::string(system_prompt(cfg_.prompt_format_line));
    job.request.prompt = render_prompt(w.req.obs);
    job.request.schema = decision_schema(w.req.obs);
    job.request.max_tokens = cfg_.inference.max_output_tokens;
    job.request.temperature = cfg_.inference.temperature;
    if (scheduler_->submit(std::move(job))) return;
    --w.attempts;
    if (cfg_.saturation == SaturationPolicy::Fallback) {
        ready_.push_back(utility(w.req, DecisionSource::Fallback, "inference queue full"));
        waiting_.erase(id);
    } else {
        overflow_.push_back(id);
    }
}

std::optional<Tick> StandardCognition::oldest_pending() const {
    std::optional<Tick> oldest;
    for (const auto& [id, w] : waiting_)
        if (!oldest || w.req.tick < *oldest) oldest = w.req.tick;
    return oldest;
}

bool StandardCognition::saturated() const {
    if (!scheduler_) return false;
    return !overflow_.empty() || scheduler_->queued() * 5 >= scheduler_->capacity() * 4;
}

bool StandardCognition::wait(std::chrono::milliseconds timeout) {
    if (!ready_.empty() || !scheduler_) return true;
    return scheduler_->wait_any(timeout);
}

void StandardCognition::collect(Tick, std::vector<DecisionResult>& out) {
    if (scheduler_) {
        while (!overflow_.empty() && scheduler_->queued() < scheduler_->capacity()) {
            auto id = overflow_.front();
            overflow_.pop_front();
            send(id);
            if (!overflow_.empty() && overflow_.back() == id) break;
        }
        std::vector<InferenceOutcome> done;
        scheduler_->drain(done);
        for (auto& o : done) {
            auto it = waiting_.find(o.id);
            if (it == waiting_.end()) continue;
            auto& w = it->second;
            std::string error;
            if (o.result.ok) {
                auto parsed = parse_decision(o.result.text, w.req.obs);
                if (parsed) {
                    DecisionResult r;
                    r.agent = w.req.agent;
                    r.requested = w.req.tick;
                    r.trigger = w.req.trigger;
                    r.decision = std::move(*parsed);
                    r.raw = o.result.text;
                    r.latency_ms = o.result.latency_ms;
                    r.queue_ms = o.queue_ms;
                    r.prompt_tokens = o.result.prompt_tokens;
                    r.gen_tokens = o.result.gen_tokens;
                    r.attempts = w.attempts;
                    ++cm_.llm_decisions;
                    out.push_back(std::move(r));
                    waiting_.erase(it);
                    continue;
                }
                im_.parse_failures.fetch_add(1);
                error = "unparseable: " + parsed.error();
            } else {
                error = o.result.error;
            }
            if (w.attempts <= cfg_.inference.max_retries) {
                im_.retries.fetch_add(1);
                send(o.id);
                continue;
            }
            auto r = utility(w.req, DecisionSource::Fallback, error);
            r.raw = o.result.text;
            r.attempts = w.attempts;
            out.push_back(std::move(r));
            waiting_.erase(it);
        }
    }
    for (auto& r : ready_) out.push_back(std::move(r));
    ready_.clear();
}

ReplayCognition::ReplayCognition(std::vector<ReplayRecord> records, CognitionMetrics& cm) : cm_(cm) {
    for (auto& r : records) by_agent_[r.agent].push_back(std::move(r));
}

void ReplayCognition::submit(DecisionRequest req) {
    auto it = by_agent_.find(req.agent);
    if (it == by_agent_.end() || it->second.empty()) {
        ++unanswered_;
        return;
    }
    ReplayRecord r = std::move(it->second.front());
    it->second.pop_front();
    if (r.requested != req.tick) ++divergences_;
    armed_.push_back(std::move(r));
}

std::size_t ReplayCognition::pending() const {
    return static_cast<std::size_t>(std::count_if(armed_.begin(), armed_.end(), [&](const ReplayRecord& r) { return r.applied <= now_; }));
}

void ReplayCognition::collect(Tick now, std::vector<DecisionResult>& out) {
    if (now != now_) {
        now_ = now;
        batch_ = 0;
    } else {
        ++batch_;
    }
    auto due = [&](const ReplayRecord& r) { return r.applied < now || (r.applied == now && r.batch <= batch_); };
    auto keep = std::stable_partition(armed_.begin(), armed_.end(), [&](const ReplayRecord& r) { return !due(r); });
    for (auto it = keep; it != armed_.end(); ++it) {
        DecisionResult r;
        r.agent = it->agent;
        r.requested = it->requested;
        r.decision = it->decision;
        r.decision.source = DecisionSource::Replay;
        ++cm_.replay_decisions;
        out.push_back(std::move(r));
    }
    armed_.erase(keep, armed_.end());
}

nlohmann::json decision_to_json(const Decision& d) {
    nlohmann::json j = {{"action", std::string(action_name(d.action))}};
    if (d.target != kNoAgent) j["target"] = d.target;
    if (d.has_place) j["place"] = {d.place.x, d.place.y};
    if (d.resource != Resource::Count) j["resource"] = std::string(resource_name(d.resource));
    if (d.amount) j["amount"] = d.amount;
    if (d.offer_resource != Resource::Count) j["offer"] = {{std::string(resource_name(d.offer_resource)), d.offer_amount}};
    if (d.request_resource != Resource::Count) j["request"] = {{std::string(resource_name(d.request_resource)), d.request_amount}};
    if (d.group != kNoGroup) j["group"] = d.group;
    if (d.purpose != GroupPurpose::Count) j["purpose"] = std::string(purpose_name(d.purpose));
    if (d.action == ActionType::Build) j["kind"] = to_string(d.build_kind);
    if (!d.reason.empty()) j["reason"] = d.reason;
    j["source"] = to_string(d.source);
    return j;
}

Decision decision_from_json(const nlohmann::json& j) {
    Decision d;
    d.action = parse_action(j.value("action", "idle")).value_or(ActionType::Idle);
    if (j.contains("target")) d.target = j["target"].get<AgentId>();
    if (j.contains("place")) {
        d.has_place = true;
        d.place = Vec2i{j["place"][0].get<std::int16_t>(), j["place"][1].get<std::int16_t>()};
    }
    if (j.contains("kind")) d.build_kind = parse_building_kind(j["kind"].get<std::string>()).value_or(BuildingKind::House);
    if (j.contains("resource")) d.resource = parse_resource(j["resource"].get<std::string>()).value_or(Resource::Count);
    if (j.contains("amount")) d.amount = j["amount"].get<std::uint16_t>();
    if (j.contains("offer"))
        for (auto& [k, v] : j["offer"].items()) {
            d.offer_resource = parse_resource(k).value_or(Resource::Count);
            d.offer_amount = v.get<std::uint16_t>();
        }
    if (j.contains("request"))
        for (auto& [k, v] : j["request"].items()) {
            d.request_resource = parse_resource(k).value_or(Resource::Count);
            d.request_amount = v.get<std::uint16_t>();
        }
    if (j.contains("group")) d.group = j["group"].get<GroupId>();
    if (j.contains("purpose")) d.purpose = parse_purpose(j["purpose"].get<std::string>()).value_or(GroupPurpose::Count);
    d.reason = j.value("reason", "");
    return d;
}

}  // namespace ase
