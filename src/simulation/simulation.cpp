#include "simulation/simulation.hpp"

#include <algorithm>
#include <optional>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>

#include "actions/actions.hpp"
#include "brain/mind.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "modern/housing.hpp"
#include "simulation/demography.hpp"
#include "persistence/snapshot.hpp"
#include "psyche/psyche.hpp"
#include "world/buildings.hpp"

namespace ase {

namespace {
constexpr std::size_t kRecentEvents = 400;
constexpr const char* kDiedBeforeDecision = "agent died before the decision arrived";
constexpr int kMorningTick = 6 * kTicksPerHour;

std::string now_stamp() {
    return std::format("{:%Y%m%d-%H%M%S}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

// A fresh run must not append to another run's history (replay would mix both); the old file is kept, renamed.
// False when another running process still holds the file open.
bool set_aside_previous_history(const std::filesystem::path& db) {
    if (!std::filesystem::exists(db)) return true;
    const auto stamp = now_stamp();
    auto target = db.parent_path() / ("history-" + stamp + ".db");
    for (int n = 1; std::filesystem::exists(target); ++n) target = db.parent_path() / std::format("history-{}-{}.db", stamp, n);
    std::error_code busy;
    std::filesystem::rename(db, target, busy);
    if (busy) return false;
    for (const char* suffix : {"-wal", "-shm"}) {
        auto side = db;
        side += suffix;
        if (std::filesystem::exists(side)) {
            auto moved = target;
            moved += suffix;
            std::filesystem::rename(side, moved);
        }
    }
    return true;
}

// Where this run's history goes: its own folder, or a sibling folder while another run is still writing there.
std::filesystem::path claim_history(std::filesystem::path& output_dir) {
    if (set_aside_previous_history(output_dir / "history.db")) return output_dir / "history.db";
    const auto busy = output_dir;
    const auto stamp = now_stamp();
    output_dir = busy.string() + "-" + stamp;
    for (int n = 2; std::filesystem::exists(output_dir); ++n) output_dir = busy.string() + std::format("-{}-{}", stamp, n);
    std::fprintf(stderr, "%s is in use by another run; this run writes to %s\n", busy.string().c_str(), output_dir.string().c_str());
    return output_dir / "history.db";
}

bool timeline_worthy(EventKind k) {
    switch (k) {
        case EventKind::GroupFormed: case EventKind::BuildingBuilt: case EventKind::Death: case EventKind::Departure:
        case EventKind::PairBond: case EventKind::Birth:
            return true;
        default:
            return false;
    }
}
}  // namespace

std::string format_tick(Tick t) {
    int day = static_cast<int>(t / kTicksPerDay);
    int m = static_cast<int>(t % kTicksPerDay) * kMinutesPerTick;
    return std::format("D{} {:02}:{:02}", day, m / 60, m % 60);
}

Simulation::Simulation(EngineConfig cfg, SimulationOptions opts) : opts_(std::move(opts)) {
    state_.cfg = std::move(cfg);
    state_.on_event = [this](const SimEvent& e) { on_event(e); };
}

Simulation::~Simulation() { shutdown(); }

void Simulation::shutdown() {
    if (cognition_) cognition_->shutdown();
    log_.close();
}

void Simulation::build_reflection() {
    const auto& pc = state_.cfg.psyche;
    reflection_backend_.reset();
    if (!pc.enabled || !pc.reflection) return;
    if (opts_.backend) {
        reflection_backend_ = opts_.backend;
        reflection_label_ = reflection_backend_->describe();
        return;
    }
    auto ic = state_.cfg.cognition.inference;
    if (!pc.reflection_model.empty()) ic.model = pc.reflection_model;
    reflection_backend_ = std::shared_ptr<IInferenceBackend>(make_backend(ic));
    reflection_label_ = ic.backend + ":" + ic.model;
}

void Simulation::build_cognition() {
    build_reflection();
    if (opts_.cognition) {
        cognition_ = std::move(opts_.cognition);
        return;
    }
    std::shared_ptr<IInferenceBackend> backend = opts_.backend;
    if (!backend && state_.cfg.cognition.mode != CognitionMode::Baseline)
        backend = std::shared_ptr<IInferenceBackend>(make_backend(state_.cfg.cognition.inference));
    if (state_.cfg.cognition.mode == CognitionMode::Replay)
        throw std::invalid_argument("replay mode needs a ReplayCognition passed in SimulationOptions");
    cognition_ = std::make_unique<StandardCognition>(state_.cfg.cognition, backend, state_.cfg.simulation.seed, im_, cm_);
}

void Simulation::initialize() {
    auto& s = state_;
    s.rng = Rng(s.cfg.simulation.seed, 0xA5E);
    HomeAssignment homes = generate_world(s.world, s.cfg, s.rng);
    if (modern_scenario(s.cfg)) modern_populate(s);
    else populate();
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        s.pop.home[a] = homes.homes[a];
        if (s.pop.home[a] != kNoBuilding) s.pop.pos[a] = s.world.building(s.pop.home[a])->pos;
    }

    // Housemates start acquainted; nothing else about social structure is preset.
    std::vector<std::vector<AgentId>> residents(s.world.buildings().size());
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.home[a] != kNoBuilding) residents[s.pop.home[a]].push_back(a);
    for (const auto& house : residents)
        for (std::size_t i = 0; i < house.size(); ++i)
            for (std::size_t j = i + 1; j < house.size(); ++j) {
                s.social.interact(house[i], house[j], {0.5f, 0.3f, 0.2f, false, false}, 0);
                s.social.interact(house[j], house[i], {0.5f, 0.3f, 0.2f, false, false}, 0);
            }
    if (modern_scenario(s.cfg)) modern_init(s);

    s.grid.reset(s.world.width(), s.world.height(), 8);
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    std::vector<std::optional<std::vector<std::pair<Resource, Vec2i>>>> home_sources(s.world.buildings().size());
    std::vector<KnownPlace> civic;
    std::vector<std::uint32_t> landmarks;
    struct Pool {
        std::vector<std::uint32_t> civic;
        std::vector<Vec2i> pos;
        SpatialGrid grid;
        std::size_t keep = 0;
    } wells, stores;
    for (const auto& b : s.world.buildings()) {
        const auto i = static_cast<std::uint32_t>(civic.size());
        Pool* pool = b.kind == BuildingKind::Well ? &wells : b.kind == BuildingKind::Storehouse ? &stores : nullptr;
        if (b.kind == BuildingKind::Storehouse) civic.push_back(KnownPlace{b.pos, PlaceKind::Storehouse, Resource::Count, 0, 0, kNoAgent, 1.0f});
        if (b.kind == BuildingKind::Well) civic.push_back(KnownPlace{b.pos, PlaceKind::Well, Resource::Count, 0, 0, kNoAgent, 1.0f});
        if (b.kind == BuildingKind::Plaza) {
            civic.push_back(KnownPlace{b.pos, PlaceKind::Plaza, Resource::Count, 0, 0, kNoAgent, 1.0f});
            landmarks.push_back(i);
        }
        if (pool) {
            pool->civic.push_back(i);
            pool->pos.push_back(b.pos);
        }
    }
    // Everyone knows the plaza; of the storehouses and wells, only those nearest home fit beside it in the fixed half
    // of the memory.
    const std::size_t fixed_room = MemorySystem::kFixedPlaceCap - 1 - std::min(landmarks.size(), MemorySystem::kFixedPlaceCap - 1);
    stores.keep = std::min({stores.pos.size(), std::size_t{2}, fixed_room});
    wells.keep = fixed_room - stores.keep;
    const int world_size = std::max(s.world.width(), s.world.height());
    for (Pool* pool : {&wells, &stores})
        if (pool->pos.size() > pool->keep) {
            pool->grid.reset(s.world.width(), s.world.height(), 16);
            pool->grid.rebuild(pool->pos, std::vector<std::uint8_t>(pool->pos.size(), 1));
        }
    auto add_nearest = [&](const Pool& pool, Vec2i home, std::vector<std::uint32_t>& pick) {
        if (pool.pos.size() <= pool.keep) {
            pick.insert(pick.end(), pool.civic.begin(), pool.civic.end());
            return;
        }
        std::vector<std::pair<int, std::uint32_t>> near;
        for (int r = 16;; r *= 2) {
            near.clear();
            pool.grid.for_each_in_radius(home, r, [&](AgentId w) { near.emplace_back(chebyshev(pool.pos[w], home), w); });
            if (near.size() >= pool.keep || r >= world_size) break;
        }
        const auto k = std::min(pool.keep, near.size());
        std::partial_sort(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(k), near.end());
        for (std::size_t i = 0; i < k; ++i) pick.push_back(pool.civic[near[i].second]);
    };
    auto civic_known_from = [&](Vec2i home) {
        std::vector<std::uint32_t> pick = landmarks;
        add_nearest(stores, home, pick);
        add_nearest(wells, home, pick);
        std::sort(pick.begin(), pick.end());
        return pick;
    };
    std::vector<std::optional<std::vector<std::uint32_t>>> home_civic(s.world.buildings().size());
    const std::vector<std::uint32_t> homeless_civic = civic_known_from(s.world.plaza());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const BuildingId h = s.pop.home[a];
        if (h != kNoBuilding)
            s.memory.observe_place(a, KnownPlace{s.world.building(h)->pos, PlaceKind::Home, Resource::Count, 0, 0, kNoAgent, 1.0f});
        if (h != kNoBuilding && !home_civic[h]) home_civic[h] = civic_known_from(s.world.building(h)->pos);
        for (std::uint32_t i : h != kNoBuilding ? *home_civic[h] : homeless_civic) s.memory.observe_place(a, civic[i]);
        // Residents of an established village know where its food, wood and stone come from; Genesis starts blank.
        if (s.pop.home[a] != kNoBuilding) {
            auto& sources = home_sources[s.pop.home[a]];
            if (!sources) {
                sources.emplace();
                const Vec2i home = s.world.building(s.pop.home[a])->pos;
                for (Resource r : {Resource::Food, Resource::Wood, Resource::Stone})
                    if (auto t = nearest_tile(s, home, r, kVillageKnowledgeRadius)) sources->emplace_back(r, *t);
            }
            for (auto [r, t] : *sources)
                s.memory.observe_place(a, KnownPlace{t, PlaceKind::Resource, r, s.world.at(t).amount, 0, kNoAgent, 1.0f});
        }
        perceive(s, a);
    }
    s.counters.discoveries = 0;

    s.ledger = ResourceLedger{};
    auto land = s.world.tile_stock(), stored = s.world.storage_stock();
    for (std::size_t r = 0; r < kResourceCount; ++r) {
        std::int64_t carried = 0;
        for (const auto& inv : s.pop.inventory) carried += inv[r];
        s.ledger.initial[r] = land[r] + stored[r] + carried;
    }

    build_cognition();
    if (opts_.write_log) {
        const auto db = claim_history(s.cfg.output_dir);
        nlohmann::json manifest = {
            {"engine_version", ASE_VERSION},
            {"config", config_to_json(s.cfg)},
            {"cognition", cognition_->describe()},
        };
        log_.open(db, manifest.dump());
    }
    log_pending_ = false;
    initialized_ = true;
}

void Simulation::populate() {
    auto& s = state_;
    const int n = s.cfg.population.size;
    Rng rng(mix_seed(s.cfg.simulation.seed, 0x909));
    s.pop = Population{};
    for (int i = 0; i < n; ++i) {
        Vec2i c = s.world.plaza();
        Vec2i p{static_cast<std::int16_t>(std::clamp(c.x + rng.range(-8, 8), 0, s.world.width() - 1)),
                static_cast<std::int16_t>(std::clamp(c.y + rng.range(-8, 8), 0, s.world.height() - 1))};
        const bool twin = s.cfg.population.twins && i % 2 == 1;
        // Separate statements: argument evaluation order is unspecified and each call draws from rng.
        const Sex sex = twin ? s.pop.sex[i - 1] : ((s.cfg.population.twins ? i / 2 : i) % 2 == 0 ? Sex::Female : Sex::Male);
        std::string name = twin ? random_name(rng, sex, surname_of(s.pop.names[i - 1])) : random_name(rng, sex);
        // Settlers are mostly young adults: the smaller of two draws skews ages toward 16.
        int age_a = rng.range(0, 44);
        int age_b = rng.range(0, 44);
        float age = twin ? s.pop.age_years[i - 1] : static_cast<float>(16 + std::min(age_a, age_b));
        Personality pers = twin ? s.pop.personality[i - 1] : random_personality(rng, s.cfg.population.similar_personalities);
        AgentId a = s.pop.add(std::move(name), p, age, pers, sex, kNever);
        auto& inv = s.pop.inventory[a];
        if (s.cfg.world.unequal_distribution) {
            bool rich = rng.chance(0.2f);
            inv[idx(Resource::Food)] = static_cast<std::uint16_t>(rich ? rng.range(8, 14) : rng.range(0, 1));
            inv[idx(Resource::Water)] = static_cast<std::uint16_t>(rich ? rng.range(4, 8) : rng.range(0, 1));
            inv[idx(Resource::Wood)] = static_cast<std::uint16_t>(rich ? rng.range(6, 12) : 0);
        } else {
            inv[idx(Resource::Food)] = static_cast<std::uint16_t>(rng.range(1, 3));
            inv[idx(Resource::Water)] = static_cast<std::uint16_t>(rng.range(1, 2));
        }
        auto& needs = s.pop.needs[a];
        needs.hunger = static_cast<float>(rng.range(10, 40));
        needs.thirst = static_cast<float>(rng.range(10, 40));
        needs.fatigue = static_cast<float>(rng.range(10, 40));
        needs.loneliness = static_cast<float>(rng.range(20, 50));
    }
    s.memory.resize(s.pop.size());
    s.social.resize(s.pop.size());
    s.groups.resize(s.pop.size());
    s.commons_balance.assign(s.pop.size(), 0);
    s.brain = BrainSystem{};
    Rng mind_rng(mix_seed(s.cfg.simulation.seed, 0x6E0F));
    for (AgentId a = 0; a < s.pop.size(); ++a) mind_init_founder(s, a, mind_rng);
    if (s.cfg.population.twins)
        for (AgentId a = 1; a < s.pop.size(); a += 2) {
            s.pop.genome[a] = s.pop.genome[a - 1];
            s.pop.motives[a] = s.pop.motives[a - 1];
        }
    psyche_init(s);
}

void Simulation::on_event(const SimEvent& e) {
    remember(e);
    psyche_on_event(state_, e);
    if (log_.is_open()) log_.log(e);
}

void Simulation::remember(const SimEvent& e) {
    obs_.chronicle.record(e);
    recent_.push_back(e);
    while (recent_.size() > kRecentEvents) recent_.pop_front();
    if (timeline_worthy(e.kind)) {
        std::string who = e.a < state_.pop.size() ? std::format("{} (#{})", state_.pop.names[e.a], e.a) : "?";
        std::string what;
        switch (e.kind) {
            case EventKind::GroupFormed: what = std::format("{} founded {}", who, e.note); break;
            case EventKind::BuildingBuilt: {
                const Building* b = state_.world.building(e.extra);
                what = std::format("{} finished a {} at ({},{})", who, b ? to_string(b->kind) : "building", e.where.x, e.where.y);
                break;
            }
            case EventKind::Death: what = std::format("{} died ({})", who, e.note); break;
            case EventKind::Departure: what = std::format("{} left the village ({})", who, e.note); break;
            case EventKind::PairBond:
                what = std::format("{} and {} (#{}) became a couple", who, e.b < state_.pop.size() ? state_.pop.names[e.b] : "?", e.b);
                break;
            case EventKind::Birth: what = std::format("{} gave birth to {} (#{})", who, e.note, e.b); break;
            default: break;
        }
        timeline_.emplace_back(e.tick, what);
        while (timeline_.size() > 500) timeline_.pop_front();
    }
}

// The observatory is not in the snapshot; the history of the run it came from holds what happened before.
void Simulation::restore_observatory(const std::filesystem::path& history) {
    obs_.births_seen = state_.counters.births;
    obs_.deaths_seen = state_.counters.deaths;
    if (history.empty() || !std::filesystem::exists(history)) return;
    try {
        for (const auto& e : EventLog::load_events(history, state_.now())) remember(e);
        for (const auto& row : EventLog::load_metrics(history, state_.now(), std::string(kDaySamplePrefix)))
            obs_.days.push_back(day_sample_from_json(row));
        auto& tally = obs_.decisions;
        const auto past = EventLog::count_decisions(history, state_.now(), kDiedBeforeDecision);
        for (const auto& c : past.counts) {
            if (c.agent >= tally.by_source.size()) {
                tally.by_source.resize(c.agent + 1, {});
                tally.invalid.resize(c.agent + 1, 0);
                tally.last_source.resize(c.agent + 1, kNoSource);
            }
            tally.by_source[c.agent][static_cast<std::size_t>(c.source)] += c.total;
            tally.invalid[c.agent] += c.invalid;
            if (c.last) tally.last_source[c.agent] = static_cast<std::uint8_t>(c.source);
        }
        for (AgentId a = 0; a < past.llm.size(); ++a)
            if (past.llm[a].calls) tally.llm_of(a).merge(past.llm[a]);
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "observatory history not restored from %s: %s\n", history.string().c_str(), ex.what());
    }
}

void Simulation::daily() {
    auto& s = state_;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        s.pop.messages_today[a] = 0;
        if (!s.pop.alive[a]) continue;
        s.memory.consolidate(a, s.now(), s.cfg.cognition.persistent_memory);
    }
    s.proposals.prune_closed();
    s.world.settle_wear();
    mind_daily(s);
    psyche_daily(s);
    if (reflection_backend_) {
        ReflectionReplyHook record;
        if (log_.is_open())
            record = [&](AgentId a, const CompletionRequest& req, const CompletionResult& res) {
                log_.log(RecordedCompletion{s.now(), a, request_hash(req), reflection_label_, res});
            };
        psyche_reflect(s, *reflection_backend_, reflection_label_, record);
    }
    if (psyche_aversive_alarm(s)) halt_reason_ = std::format("aversive-state monitor: day {}", s.world.clock.day());
    modern_daily(s);
    tick_demography_daily(s, &conception_gate_days_);
    sample_day();
}

void Simulation::expire_proposals() {
    auto& s = state_;
    for (auto& p : s.proposals.all()) {
        if (p.state != ProposalState::Open || s.now() < p.expires) continue;
        p.state = ProposalState::Expired;
        ++s.counters.trades_expired;
        s.emit(SimEvent{s.now(), EventKind::TradeExpired, p.from, p.to, p.request_resource, p.request_amount, {}, p.id, "unanswered"});
    }
}

void Simulation::apply(std::vector<DecisionResult>& results) {
    auto& s = state_;
    std::sort(results.begin(), results.end(), [](const DecisionResult& x, const DecisionResult& y) { return x.agent < y.agent; });
    for (auto& r : results) {
        const AgentId a = r.agent;
        DecisionLogRow row;
        row.requested = r.requested;
        row.applied = s.now();
        row.batch = apply_batch_;
        row.agent = a;
        row.trigger = r.trigger;
        row.decision = r.decision;
        row.raw = std::move(r.raw);
        row.error = r.error;
        row.latency_ms = r.latency_ms;
        row.queue_ms = r.queue_ms;
        row.prompt_tokens = r.prompt_tokens;
        row.gen_tokens = r.gen_tokens;
        if (came_from_model(r.latency_ms, r.prompt_tokens, r.gen_tokens))
            obs_.decisions.llm_of(a).add(r.latency_ms, r.queue_ms, static_cast<std::uint64_t>(std::max(r.prompt_tokens, 0)),
                                         static_cast<std::uint64_t>(std::max(r.gen_tokens, 0)));

        if (a >= s.pop.size() || !s.pop.alive[a]) {
            row.valid = false;
            row.why = kDiedBeforeDecision;
            if (log_.is_open()) log_.log(std::move(row));
            continue;
        }
        s.pop.awaiting[a] = 0;
        s.pop.last_decision[a] = s.now();
        auto v = validate(s, a, r.decision);
        DecisionTrace trace{s.now(), r.decision.source, decision_to_json(r.decision).dump(), r.decision.reason, ""};
        if (v.ok) {
            s.pop.pending_trigger[a] = Trigger::None;
            s.pop.trace(a, std::move(trace));
            begin_action(s, a, r.decision);
            mind_applied(s, a, r.decision);
            psyche_decision_applied(s, a, r.decision);
            ++cm_.applied;
            obs_.decisions.note(a, r.decision.source, true);
        } else {
            row.valid = false;
            row.why = v.why;
            trace.outcome = "rejected by the world: " + v.why;
            s.pop.trace(a, std::move(trace));
            ++cm_.invalid;
            obs_.decisions.note(a, r.decision.source, false);
            psyche_decision_rejected(s, a, r.decision);
            ++s.counters.decisions_invalid;
            note_refusal(s, v.why);
            s.memory.record(a, MemoryItem{s.now(), MemoryKind::ActionFailed, r.decision.target, r.decision.resource, 0, s.pop.pos[a], 0.3f, -0.3f});
            s.emit(SimEvent{s.now(), EventKind::DecisionInvalid, a, r.decision.target, r.decision.resource, 0, s.pop.pos[a],
                            static_cast<std::uint32_t>(r.decision.action), v.why});
            // A short pause before the next attempt keeps a confused agent from flooding the scheduler.
            Decision wait;
            wait.source = r.decision.source;
            s.pop.pending_trigger[a] = Trigger::Failure;
            begin_action(s, a, wait);
        }
        if (log_.is_open()) log_.log(std::move(row));
    }
    results.clear();
}

void Simulation::collect_and_apply(Tick now) {
    cognition_->collect(now, results_);
    apply(results_);
    ++apply_batch_;
}

void Simulation::request_decisions(std::vector<std::pair<AgentId, Trigger>>& ready) {
    auto& s = state_;
    ObservationLimits lim;
    lim.memory_items = s.cfg.cognition.memory_items;
    const ObservationBatch batch = ready.empty() ? ObservationBatch{} : observation_batch(s);
    const ObserveScope scope(s.modern.observe);
    for (auto [a, trig] : ready) {
        if (!s.pop.can_decide(a) || s.pop.awaiting[a]) continue;
        DecisionRequest req;
        req.agent = a;
        req.tick = s.now();
        req.trigger = trig;
        req.obs = observe(s, a, trig, lim, &batch);
        if (s.cfg.brain.enabled) {
            auto options = instinct_options(req.obs);
            psyche_before_decision(s, a, req.obs, &options);
            req.obs.neural = mind_decide(s, a, req.obs, options);
        } else {
            psyche_before_decision(s, a, req.obs, nullptr);
        }
        req.priority = decision_priority(req.obs);
        s.pop.awaiting[a] = 1;
        cognition_->submit(std::move(req));
    }
    ready.clear();
}

void Simulation::step() {
    if (!initialized_) throw std::logic_error("simulation not initialized");
    if (log_pending_) open_resumed_log();
    auto& s = state_;
    s.modern.spot_cache = ProductionSpotCache{};
    const auto t0 = std::chrono::steady_clock::now();
    const Tick now = s.now();
    const int tod = static_cast<int>(now % kTicksPerDay);
    apply_batch_ = 0;

    if (now > 0 && tod == 0) {
        ScopedTimer t(profile_, Subsystem::Memory);
        daily();
    }
    if (weather_on(s)) advance_weather(s.world.weather, s.cfg.weather, s.cfg.simulation.seed, now);
    if (tod == kMorningTick)
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.can_decide(a)) raise_trigger(s.pop, a, Trigger::Morning);

    s.grid.rebuild(s.pop.pos, s.pop.alive);
    {
        ScopedTimer t(profile_, Subsystem::Needs);
        tick_needs(s);
        tick_births_and_care(s);
    }
    {
        ScopedTimer t(profile_, Subsystem::Perception);
        for (AgentId a = static_cast<AgentId>(now % kTicksPerHour); a < s.pop.size(); a += kTicksPerHour)
            if (s.pop.alive[a]) perceive(s, a);
    }
    expire_proposals();
    {
        ScopedTimer t(profile_, Subsystem::Cognition);
        collect_and_apply(now);
    }
    {
        ScopedTimer t(profile_, Subsystem::Actions);
        tick_actions(s, ready_);
    }
    {
        ScopedTimer t(profile_, Subsystem::Cognition);
        request_decisions(ready_);
        collect_and_apply(now);

        const auto policy = s.cfg.cognition.saturation;
        const bool barrier = policy == SaturationPolicy::Barrier;
        const auto lag = static_cast<Tick>(std::max(0, s.cfg.cognition.max_decision_lag_ticks));
        auto must_wait = [&] {
            if (barrier) return cognition_->pending() > 0;
            if (cognition_->saturated()) return true;
            auto oldest = cognition_->oldest_pending();
            return oldest && *oldest + lag <= now;
        };
        if (must_wait()) {
            auto w0 = std::chrono::steady_clock::now();
            bool stalled = false;
            while (must_wait()) {
                stalled = true;
                cognition_->wait(std::chrono::milliseconds(50));
                collect_and_apply(now);
                // Invalid decisions inside a barrier send agents back into the ready set for this tick.
                if (barrier) {
                    std::vector<std::pair<AgentId, Trigger>> extra;
                    for (AgentId a = 0; a < s.pop.size(); ++a)
                        if (s.pop.can_decide(a) && !s.pop.awaiting[a] && s.pop.action[a].type == ActionType::Idle &&
                            s.pop.action[a].phase == ActionPhase::None)
                            extra.emplace_back(a, s.pop.pending_trigger[a]);
                    if (!extra.empty()) request_decisions(extra);
                }
            }
            if (stalled) {
                profile_.wait_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count();
                ++profile_.stalled_ticks;
            }
        }
    }
    if (tod % kTicksPerHour == 0) {
        ScopedTimer t(profile_, Subsystem::Economy);
        const float growth = weather_on(s) ? growth_factor(s.world.weather.sky, air_temperature(s)) : 1.0f;
        s.world.regenerate(s.rng, s.ledger, s.cfg.world.resources, growth);
    }
    if (log_.is_open() && tod % kTicksPerHour == 0) log_.log(MetricsRow{now, metrics_json().dump()});

    s.world.clock.tick = now + 1;
    if (opts_.autosave && s.cfg.simulation.autosave_every_days > 0 && s.now() % (static_cast<Tick>(kTicksPerDay) * s.cfg.simulation.autosave_every_days) == 0) {
        ScopedTimer t(profile_, Subsystem::Persistence);
        save(default_snapshot());
    }

    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    profile_.tick_total_ms += ms;
    ++profile_.ticks;
    wall_s_ += ms / 1000.0;
}

void Simulation::run_ticks(std::uint64_t n) {
    for (std::uint64_t i = 0; i < n && halt_reason_.empty(); ++i) step();
}

void Simulation::apply_live_settings(const EngineConfig& next) {
    if (log_pending_) open_resumed_log();
    auto& c = state_.cfg;
    const auto before = config_to_json(c);
    c.communication.limited = next.communication.limited;
    c.communication.max_messages_per_day = next.communication.max_messages_per_day;
    c.cognition.saturation = next.cognition.saturation;
    c.cognition.max_decision_lag_ticks = next.cognition.max_decision_lag_ticks;
    c.cognition.memory_items = next.cognition.memory_items;
    c.cognition.persistent_memory = next.cognition.persistent_memory;
    c.simulation.autosave_every_days = next.simulation.autosave_every_days;
    c.life = next.life;
    const auto patch = nlohmann::json::diff(before, config_to_json(c));
    if (!patch.empty()) log_.log(SettingChange{state_.now(), patch.dump()});
}

void Simulation::apply_setting_change(const SettingChange& change) {
    apply_live_settings(config_from_json(config_to_json(state_.cfg).patch(nlohmann::json::parse(change.patch))));
}

std::size_t run_with_setting_changes(Simulation& sim, Tick until, const std::vector<SettingChange>& changes) {
    std::size_t applied = 0;
    for (const auto& c : changes) {
        if (c.tick > until) break;
        if (c.tick > sim.state().now()) sim.run_ticks(c.tick - sim.state().now());
        if (sim.state().now() < c.tick) return applied;  // halted before reaching it
        sim.apply_setting_change(c);
        ++applied;
    }
    if (until > sim.state().now()) sim.run_ticks(until - sim.state().now());
    return applied;
}

SnapshotInfo Simulation::save(const std::filesystem::path& path) {
    if (log_pending_) open_resumed_log();
    if (log_.is_open()) log_.flush();
    auto info = save_snapshot(state_, path);
    if (log_.is_open()) log_.log(MetricsRow{state_.now(), nlohmann::json{{"snapshot_bytes", info.bytes}, {"snapshot_ms", info.ms}}.dump()});
    return info;
}

SnapshotInfo Simulation::load(const std::filesystem::path& path) {
    if (cognition_) cognition_->shutdown();
    const auto own_log = log_.is_open() ? log_.path() : std::filesystem::path{};
    log_.close();
    auto on_event_fn = state_.on_event;
    auto info = load_snapshot(state_, path);
    state_.on_event = on_event_fn;
    for (AgentId a = 0; a < state_.pop.size(); ++a) {
        auto& st = state_.pop.action[a];
        if (st.type == ActionType::Idle && st.phase == ActionPhase::None) raise_trigger(state_.pop, a, Trigger::Idle);
    }
    recent_.clear();
    timeline_.clear();
    frame_names_.clear();
    obs_ = Observatory{};
    cognition_.reset();
    build_cognition();
    auto history = path.parent_path() / "history.db";
    if (!std::filesystem::exists(history)) history = own_log;
    auto out = opts_.resume_dir;
    if (out.empty()) {
        const auto base = path.parent_path() / std::format("resumed-t{}", state_.now());
        out = base;
        for (int n = 2; std::filesystem::exists(out); ++n) out = base.string() + std::format("-{}", n);
    }
    std::error_code ec;
    if (!history.empty() && std::filesystem::equivalent(out / "history.db", history, ec))
        throw std::runtime_error("a loaded world writes to a new folder, not to the history it came from: " + out.string());
    state_.cfg.output_dir = out;
    resumed_snapshot_ = path;
    resumed_history_ = history;
    log_pending_ = opts_.write_log;
    restore_observatory(history);
    initialized_ = true;
    return info;
}

void Simulation::open_resumed_log() {
    log_pending_ = false;
    const auto db = claim_history(state_.cfg.output_dir);
    nlohmann::json manifest = {{"engine_version", ASE_VERSION}, {"config", config_to_json(state_.cfg)},
                               {"cognition", cognition_->describe()}, {"restored_from", resumed_snapshot_.string()}};
    log_.open(db, manifest.dump());
    if (resumed_history_.empty() || !std::filesystem::exists(resumed_history_)) return;
    try {
        log_.copy_history(resumed_history_, state_.now());
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "history before the snapshot not copied from %s: %s\n", resumed_history_.string().c_str(), ex.what());
    }
}

bool Simulation::conservation_ok() const {
    const auto& s = state_;
    auto expected = s.ledger.expected();
    auto land = s.world.tile_stock(), stored = s.world.storage_stock();
    for (std::size_t r = 0; r < kResourceCount; ++r) {
        std::int64_t carried = 0;
        for (const auto& inv : s.pop.inventory) carried += inv[r];
        if (land[r] + stored[r] + carried != expected[r]) return false;
    }
    return modern_money_ok(s) && modern_materials_ok(s) && modern_goods_ok(s);
}

std::string Simulation::conservation_report() const {
    const auto& s = state_;
    auto expected = s.ledger.expected();
    auto land = s.world.tile_stock(), stored = s.world.storage_stock();
    std::string out = "resource    on_land  stored  carried   actual  expected  regen  consumed  built\n";
    for (std::size_t r = 0; r < kResourceCount; ++r) {
        std::int64_t carried = 0;
        for (const auto& inv : s.pop.inventory) carried += inv[r];
        std::int64_t actual = land[r] + stored[r] + carried;
        out += std::format("{:<10} {:>8} {:>7} {:>8} {:>8} {:>9} {:>6} {:>9} {:>6}{}\n", resource_name(static_cast<Resource>(r)), land[r],
                           stored[r], carried, actual, expected[r], s.ledger.regenerated[r], s.ledger.consumed[r],
                           s.ledger.transformed[r], actual == expected[r] ? "" : "  MISMATCH");
    }
    if (s.modern.active())
        out += std::format("money      actual {} expected {} (initial {} in {} out {}){}\n", modern_money_total(s), s.modern.ledger.expected(),
                           s.modern.ledger.initial, s.modern.ledger.inflow, s.modern.ledger.outflow, modern_money_ok(s) ? "" : "  MISMATCH");
    if (s.modern.active()) {
        const auto& l = s.modern.materials;
        const std::int64_t brick = l.brick_made + l.brick_imported - l.brick_used, clay = l.clay_dug - l.clay_used;
        out += std::format("brick      actual {} expected {}{}\n", modern_brick_total(s), brick, modern_brick_total(s) == brick ? "" : "  MISMATCH");
        out += std::format("clay       actual {} expected {}{}\n", modern_clay_total(s), clay, modern_clay_total(s) == clay ? "" : "  MISMATCH");
        const GoodsLedger& g = s.modern.commerce.ledger;
        for (std::size_t i = 0; i < kGoodCount; ++i) {
            const auto good = static_cast<Good>(i);
            const std::int64_t actual = goods_on_shelves(s, good) + goods_carried(s, good);
            const std::int64_t due = g.made[i] + g.imported[i] - g.consumed[i] - g.written_off[i];
            out += std::format("{:<10} actual {} expected {}{}\n", good_name(good), actual, due, actual == due ? "" : "  MISMATCH");
        }
    }
    return out;
}

Stats Simulation::stats() const {
    const auto& s = state_;
    Stats st;
    st.tick = s.now();
    st.day = s.world.clock.day();
    st.hour = s.world.clock.hour();
    st.minute = s.world.clock.minute_of_day() % 60;
    st.total = s.pop.size();
    st.alive = s.pop.alive_count();
    st.births = s.counters.births;
    st.deaths = s.counters.deaths;
    st.old_age_deaths = s.counters.old_age_deaths;
    for (AgentId a = 0; a < s.pop.size(); ++a) st.couples += s.pop.alive[a] && s.pop.partner[a] != kNoAgent && s.pop.partner[a] > a;
    st.buildings = s.world.buildings().size();
    st.houses = static_cast<std::size_t>(std::count_if(s.world.buildings().begin(), s.world.buildings().end(),
                                                       [](const Building& b) { return row_of(b.kind).family == Family::Housing; }));
    st.on_land = s.world.tile_stock();
    st.stored = s.world.storage_stock();
    for (const auto& inv : s.pop.inventory)
        for (std::size_t r = 0; r < kResourceCount; ++r) st.carried[r] += inv[r];
    st.groups = s.groups.active_count();
    st.relationships = s.social.edge_count();
    st.friendships = s.social.count_if_affinity(0.35f, 1.0f);
    st.hostilities = s.social.count_if_affinity(-1.0f, -0.25f);
    st.awaiting = static_cast<std::size_t>(std::count(s.pop.awaiting.begin(), s.pop.awaiting.end(), std::uint8_t{1}));
    if (cognition_) {
        st.queued = cognition_->queued();
        st.in_flight = cognition_->in_flight();
        st.cognition = cognition_->describe();
    }
    st.llm_decisions = cm_.llm_decisions;
    st.utility_decisions = cm_.utility_decisions;
    st.neural_decisions = cm_.neural_decisions;
    st.fallback_decisions = cm_.fallback_decisions;
    st.applied = cm_.applied;
    st.invalid = cm_.invalid;
    st.valid_rate = (cm_.applied + cm_.invalid) ? static_cast<double>(cm_.applied) / static_cast<double>(cm_.applied + cm_.invalid) : 1.0;
    st.latency = im_.latency.summary();
    st.queue_wait = im_.queue_wait.summary();
    st.prompt_tokens = im_.prompt_tokens.load();
    st.gen_tokens = im_.gen_tokens.load();
    st.wall_s = wall_s_;
    if (wall_s_ > 0) {
        st.gen_tok_s = static_cast<double>(st.gen_tokens) / wall_s_;
        st.prompt_tok_s = static_cast<double>(st.prompt_tokens) / wall_s_;
        st.ticks_per_s = static_cast<double>(profile_.ticks) / wall_s_;
        st.sim_days_per_hour = st.ticks_per_s * 3600.0 / kTicksPerDay;
    }
    st.tick_ms_mean = profile_.ticks ? profile_.tick_total_ms / static_cast<double>(profile_.ticks) : 0;
    st.wait_ms = profile_.wait_ms;
    st.stalled_ticks = profile_.stalled_ticks;
    st.gpu = gpu_stats();
    st.proc = process_stats();
    st.db_bytes = log_.is_open() ? log_.size_bytes() : 0;
    st.db_rows = log_.rows_written();
    st.db_rows_dropped = log_.rows_dropped();
    return st;
}

namespace {

double gini(std::vector<double> v) {
    if (v.size() < 2) return 0.0;
    std::sort(v.begin(), v.end());
    double sum = 0, weighted = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        sum += v[i];
        weighted += static_cast<double>(i + 1) * v[i];
    }
    if (sum <= 0) return 0.0;
    const double n = static_cast<double>(v.size());
    return (2.0 * weighted) / (n * sum) - (n + 1.0) / n;
}

nlohmann::json wellbeing_json(const WorldState& s) {
    const auto& p = s.pop;
    double hunger = 0, thirst = 0, fatigue = 0, health = 0, happy = 0, n = 0;
    std::vector<double> wealth;
    for (AgentId a = 0; a < p.size(); ++a) {
        if (!p.alive[a]) continue;
        hunger += p.needs[a].hunger;
        thirst += p.needs[a].thirst;
        fatigue += p.needs[a].fatigue;
        health += p.health[a];
        happy += p.emotions[a].happiness;
        wealth.push_back(static_cast<double>(inventory_total(p.inventory[a])));
        n += 1;
    }
    const double k = n > 0 ? 1.0 / n : 0.0;
    std::vector<std::uint8_t> lived_in(s.world.buildings().size(), 0);
    int homeless = 0, empty_houses = 0, sites = 0, roads = 0, tracks = 0;
    for (AgentId a = 0; a < p.size(); ++a)
        if (p.alive[a]) {
            if (p.home[a] == kNoBuilding) ++homeless;
            else lived_in[p.home[a]] = 1;
        }
    for (const auto& b : s.world.buildings()) {
        if (!b.complete) ++sites;
        else if (row_of(b.kind).family == Family::Housing && row_of(b.kind).flats < 2 && !lived_in[b.id]) ++empty_houses;
    }
    for (const auto& t : s.world.tiles()) {
        roads += t.road == kPaved;
        tracks += t.road == kTrack;
    }
    return {{"homeless", homeless}, {"empty_houses", empty_houses}, {"sites", sites}, {"paved_tiles", roads}, {"track_tiles", tracks},
            {"mean_hunger", hunger * k}, {"mean_thirst", thirst * k}, {"mean_fatigue", fatigue * k},
            {"mean_health", health * k}, {"mean_happiness", happy * k}, {"gini_carried", gini(std::move(wealth))}};
}

}  // namespace

nlohmann::json Simulation::conception_gate_json() const {
    nlohmann::json out = nlohmann::json::object();
    for (std::size_t i = 0; i < conception_gate_days_.size(); ++i)
        if (static_cast<ConceptionGate>(i) != ConceptionGate::NotFertile) out[std::string(kConceptionGateNames[i])] = conception_gate_days_[i];
    return out;
}

nlohmann::json Simulation::metrics_json() const {
    const auto& s = state_;
    Stats st = stats();
    nlohmann::json subs = nlohmann::json::object();
    for (std::size_t i = 0; i < kSubsystemCount; ++i)
        subs[to_string(static_cast<Subsystem>(i))] = profile_.ticks ? profile_.total_ms[i] / static_cast<double>(profile_.ticks) : 0.0;
    nlohmann::json res = nlohmann::json::object();
    for (std::size_t r = 0; r < kResourceCount; ++r)
        res[std::string(resource_name(static_cast<Resource>(r)))] = {{"land", st.on_land[r]}, {"stored", st.stored[r]}, {"carried", st.carried[r]}};
    const auto& c = s.counters;
    nlohmann::json out = {
        {"tick", st.tick},
        {"day", st.day},
        {"alive", st.alive},
        {"houses", st.houses},
        {"groups", st.groups},
        {"relationships", st.relationships},
        {"friendships", st.friendships},
        {"hostilities", st.hostilities},
        {"resources", res},
        {"wellbeing", wellbeing_json(s)},
        {"mind", mind_json(s)},
        {"psyche", psyche_json(s)},
        {"halted", halt_reason_},
        {"conception_gate", conception_gate_json()},
        {"counters",
         {{"talks", c.talks}, {"info_shared", c.info_shared}, {"places_learned_from_others", c.places_learned_from_others},
          {"trades_proposed", c.trades_proposed}, {"trades_accepted", c.trades_accepted}, {"trades_rejected", c.trades_rejected},
          {"trades_expired", c.trades_expired}, {"gifts", c.gifts}, {"help_requested", c.help_requested},
          {"help_given", c.help_given}, {"help_refused", c.help_refused}, {"groups_formed", c.groups_formed},
          {"group_joins", c.group_joins}, {"group_leaves", c.group_leaves}, {"buildings_built", c.buildings_built},
          {"deaths", c.deaths}, {"discoveries", c.discoveries}, {"pair_bonds", c.pair_bonds}, {"births", c.births},
          {"old_age_deaths", c.old_age_deaths}, {"infant_deaths", c.infant_deaths}, {"actions_completed", c.actions_completed},
          {"actions_failed", c.actions_failed}, {"decisions_invalid", c.decisions_invalid}}},
        {"cognition",
         {{"llm", st.llm_decisions}, {"utility", st.utility_decisions}, {"neural", st.neural_decisions}, {"fallback", st.fallback_decisions},
          {"applied", st.applied}, {"invalid", st.invalid}, {"valid_rate", st.valid_rate}, {"queued", st.queued},
          {"in_flight", st.in_flight}, {"awaiting", st.awaiting},
          {"latency_ms", {{"p50", st.latency.p50}, {"p95", st.latency.p95}, {"p99", st.latency.p99}, {"count", st.latency.count}}},
          {"queue_ms", {{"p50", st.queue_wait.p50}, {"p95", st.queue_wait.p95}}},
          {"prompt_tokens", st.prompt_tokens}, {"gen_tokens", st.gen_tokens},
          {"retries", im_.retries.load()}, {"failures", im_.failures.load()}, {"parse_failures", im_.parse_failures.load()},
          {"max_concurrent", im_.max_concurrent.load()}}},
        {"perf",
         {{"tick_ms_mean", st.tick_ms_mean}, {"ticks_per_s", st.ticks_per_s}, {"sim_days_per_hour", st.sim_days_per_hour},
          {"wall_s", st.wall_s}, {"wait_ms", st.wait_ms}, {"stalled_ticks", st.stalled_ticks}, {"subsystem_ms", subs},
          {"rss_mb", st.proc.rss_mb}, {"cpu_s", st.proc.cpu_seconds}, {"vram_used_mb", st.gpu.used_mb},
          {"gpu_util", st.gpu.utilization}, {"db_bytes", st.db_bytes}, {"db_rows_dropped", st.db_rows_dropped}}},
    };
    if (s.modern.active()) out["modern"] = modern_json(s);
    if (weather_on(s)) {
        const auto& w = s.world.weather;
        nlohmann::json spells = nlohmann::json::object();
        for (std::size_t i = 0; i < kSkyCount; ++i) spells[to_string(static_cast<Sky>(i))] = w.spells[i];
        out["weather"] = {{"sky", to_string(w.sky)}, {"season", to_string(season_at(s.cfg.weather, s.now()))},
                          {"temperature_c", air_temperature(s)}, {"spells", spells}, {"chills", w.chills}};
    }
    return out;
}

static_assert(view::kTerrainNames.size() == static_cast<std::size_t>(Terrain::Bush) + 1);
static_assert(view::kSkyNames.size() == kSkyCount);

view::Frame Simulation::frame(Tick events_after) const {
    const auto& s = state_;
    view::Frame f;
    f.tick = s.now();
    f.day = s.world.clock.day();
    f.minute_of_day = s.world.clock.minute_of_day();
    f.temperature_c = air_temperature(s);
    if (weather_on(s)) {
        f.sky = static_cast<int>(s.world.weather.sky);
        f.season = static_cast<int>(season_at(s.cfg.weather, s.now()));
    }
    f.width = s.world.width();
    f.height = s.world.height();
    const auto& tiles = s.world.tiles();
    const std::size_t nt = tiles.size();
    const std::uint8_t* old_terrain = frame_terrain_.size() == nt ? frame_terrain_.get().data() : nullptr;
    const std::uint16_t* old_capacity = frame_capacity_.size() == nt ? frame_capacity_.get().data() : nullptr;
    const std::uint8_t* old_road = frame_road_.size() == nt ? frame_road_.get().data() : nullptr;
    f.amount.resize(nt);
    for (std::size_t i = 0; i < nt; ++i) {
        const Tile& t = tiles[i];
        f.amount[i] = t.amount;
        if (old_terrain && old_terrain[i] != static_cast<std::uint8_t>(t.terrain)) old_terrain = nullptr;
        if (old_capacity && old_capacity[i] != t.capacity) old_capacity = nullptr;
        if (old_road && old_road[i] != t.road) old_road = nullptr;
    }
    const auto layer = [&]<class T>(view::Layer<T>& cache, bool unchanged, auto field) {
        if (unchanged) return;
        auto v = std::make_shared<std::vector<T>>(nt);
        for (std::size_t i = 0; i < nt; ++i) (*v)[i] = field(tiles[i]);
        cache = view::Layer<T>(std::move(v));
    };
    layer(frame_terrain_, old_terrain != nullptr, [](const Tile& t) { return static_cast<std::uint8_t>(t.terrain); });
    layer(frame_capacity_, old_capacity != nullptr, [](const Tile& t) { return t.capacity; });
    layer(frame_road_, old_road != nullptr, [](const Tile& t) { return t.road; });
    f.terrain = frame_terrain_;
    f.capacity = frame_capacity_;
    f.road = frame_road_;
    f.agents.resize(s.pop.size());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto& st = s.pop.action[a];
        const auto& n = s.pop.needs[a];
        const auto& e = s.pop.emotions[a];
        view::Agent& v = f.agents[a];
        v.id = a;
        v.x = s.pop.pos[a].x;
        v.y = s.pop.pos[a].y;
        v.alive = s.pop.alive[a] != 0;
        v.thinking = s.pop.awaiting[a] != 0;
        v.action = action_name(st.type);
        v.dest_x = st.dest.x;
        v.dest_y = st.dest.y;
        v.approaching = st.phase == ActionPhase::Approach;
        v.health = s.pop.health[a];
        v.hunger = n.hunger;
        v.thirst = n.thirst;
        v.fatigue = n.fatigue;
        v.loneliness = n.loneliness;
        v.safety = n.safety;
        v.happiness = e.happiness;
        v.stress = e.stress;
        v.home = s.pop.home[a] == kNoBuilding ? -1 : static_cast<std::int32_t>(s.pop.home[a]);
        v.age = s.pop.age_years[a];
        v.female = s.pop.sex[a] == Sex::Female;
        v.pregnant = s.pop.pregnant_since[a] != kNever;
        v.partner = s.pop.partner[a] == kNoAgent ? -1 : static_cast<std::int32_t>(s.pop.partner[a]);
    }
    frame_names_ = share_names(s.pop.names, &frame_names_);
    f.names = frame_names_;
    for (const auto& b : s.world.buildings()) {
        const auto labour = spec_of(b.kind).labour;
        f.buildings.push_back(view::Building{b.id, to_string(b.kind), b.pos.x, b.pos.y, b.owner == kNoAgent ? -1 : static_cast<std::int32_t>(b.owner),
                                             b.complete, b.complete || labour == 0 ? 1.0f : static_cast<float>(b.labour) / labour});
    }
    for (const auto& e : recent_)
        if (e.tick > events_after)
            f.events.push_back(view::Event{e.tick, to_string(e.kind), e.a == kNoAgent ? -1 : static_cast<std::int32_t>(e.a),
                                           e.b == kNoAgent ? -1 : static_cast<std::int32_t>(e.b), e.where.x, e.where.y, e.note});
    return f;
}

}  // namespace ase
