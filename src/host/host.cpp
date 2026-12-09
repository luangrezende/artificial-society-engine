#include "ase/host.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <format>
#include <fstream>
#include <mutex>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <thread>

#include <nlohmann/json.hpp>

#include "host/mind_detail.hpp"
#include "inference/backend.hpp"
#include "persistence/event_log.hpp"
#include "simulation/simulation.hpp"
#include "world/buildings.hpp"

namespace ase {

namespace {

constexpr const char* kHelp = R"(commands:
  start | resume            run the clock          pause               stop the clock
  step [n]                  advance n ticks (10 min each)
  speed <ticks/s>           0 = as fast as possible
  stats                     dashboard              world | population | economy
  inspect agent <id>        identity, needs, decisions, reasons, outcomes
  inspect memory <id>       episodic memory, known places, learned strategy values
  inspect relationships <id>
  inspect inventory <id>
  inspect group <id>
  inspect prompt <id>       the exact prompt and allowed actions the model would get now
  inspect mind <id>         genome, temperament vs personality, motive weights and history, own network
  events [n]                recent notable events  timeline            milestones
  society                   ties, affinity histogram, daily population sample
  settings                  every setting, its staged value and when it applies
  set <key> <value>         change a setting (live ones apply at the next tick)
  restart                   build a new world from the staged settings
  config                    staged configuration as JSON
  frame <path>              write the current view frame as JSON
  save [path] | load [path] snapshot (default <output_dir>/society.snap)
  export                    JSONL/CSV of the history log
  benchmark                 tick timing per subsystem
  help | exit
)";

enum class Kind : std::uint8_t { Bool, Int, Real, Text, Choice };

struct Spec {
    std::string key, label, group;
    SettingApply apply;
    Kind kind;
    double min = 0, max = 0;
    std::vector<std::string> options;
};

const std::vector<Spec>& specs() {
    using enum SettingApply;
    static const std::vector<Spec> v = {
        {"population", "Population", "World", Restart, Kind::Int, 1, 1'000'000, {}},
        {"seed", "Seed", "World", Restart, Kind::Int, 0, 0, {}},
        {"world.scenario", "Scenario", "World", Restart, Kind::Choice, 0, 0, {"established_village", "genesis", "modern_village"}},
        {"world.width", "Width (tiles)", "World", Restart, Kind::Int, 16, 4096, {}},
        {"world.height", "Height (tiles)", "World", Restart, Kind::Int, 16, 4096, {}},
        {"world.initial_resources", "Initial resources", "World", Restart, Kind::Choice, 0, 0, {"scarce", "normal", "abundant"}},
        {"world.unequal_distribution", "Unequal distribution", "World", Restart, Kind::Bool, 0, 0, {}},
        {"world.houses_per_agent", "Houses per agent", "World", Restart, Kind::Real, 0, 2, {}},
        {"personality", "Personalities", "World", Restart, Kind::Choice, 0, 0, {"diverse", "similar"}},
        {"communication.mode", "Communication", "Communication", Live, Kind::Choice, 0, 0, {"free", "limited"}},
        {"communication.max_messages_per_day", "Messages per day (limited)", "Communication", Live, Kind::Int, 0, 1000, {}},
        {"cognition.mode", "Cognition mode", "Cognition", Restart, Kind::Choice, 0, 0, {"baseline", "hybrid", "pure_llm"}},
        {"cognition.saturation", "Saturation policy", "Cognition", Live, Kind::Choice, 0, 0, {"barrier", "slow_time", "fallback"}},
        {"cognition.max_decision_lag_ticks", "Max decision lag (ticks)", "Cognition", Live, Kind::Int, 0, 144, {}},
        {"cognition.memory_items", "Memories in prompt", "Cognition", Live, Kind::Int, 0, 64, {}},
        {"cognition.persistent_memory", "Persistent memory", "Cognition", Live, Kind::Bool, 0, 0, {}},
        {"cognition.max_queue", "Max decision queue", "Cognition", Restart, Kind::Int, 1, 1'000'000, {}},
        {"cognition.inference.backend", "Backend", "Inference", Restart, Kind::Choice, 0, 0, {"ollama", "llama-server"}},
        {"cognition.inference.url", "URL", "Inference", Restart, Kind::Text, 0, 0, {}},
        {"cognition.inference.model", "Model", "Inference", Restart, Kind::Text, 0, 0, {}},
        {"cognition.inference.keep_alive", "Keep alive", "Inference", Restart, Kind::Text, 0, 0, {}},
        {"cognition.inference.slots", "Parallel slots", "Inference", Restart, Kind::Int, 1, 256, {}},
        {"cognition.inference.max_output_tokens", "Max output tokens", "Inference", Restart, Kind::Int, 16, 4096, {}},
        {"cognition.inference.context_tokens", "Context tokens", "Inference", Restart, Kind::Int, 256, 131072, {}},
        {"cognition.inference.temperature", "Temperature", "Inference", Restart, Kind::Real, 0, 2, {}},
        {"cognition.inference.timeout_ms", "Timeout (ms)", "Inference", Restart, Kind::Int, 1000, 600000, {}},
        {"cognition.inference.max_retries", "Retries", "Inference", Restart, Kind::Int, 0, 10, {}},
        {"life.days_per_year", "Days per year of life", "Life", Live, Kind::Real, 0.05, 365, {}},
        {"life.fertility", "Yearly fertility", "Life", Live, Kind::Real, 0, 1, {}},
        {"life.household_cap", "Residents per house", "Life", Live, Kind::Int, 2, 64, {}},
        {"simulation.autosave_every_days", "Autosave every (days, 0 = off)", "Simulation", Live, Kind::Int, 0, 365, {}},
    };
    return v;
}

const Spec* find_spec(std::string_view key) {
    auto it = std::ranges::find(specs(), key, &Spec::key);
    return it == specs().end() ? nullptr : &*it;
}

nlohmann::json::json_pointer pointer(std::string_view key) {
    std::string p = "/";
    for (char c : key) p += c == '.' ? '/' : c;
    return nlohmann::json::json_pointer(p);
}

SettingValue read_value(const nlohmann::json& cfg, const Spec& s) {
    const auto& j = cfg.at(pointer(s.key));
    switch (s.kind) {
        case Kind::Bool: return j.get<bool>();
        case Kind::Int: return j.is_number_unsigned() ? static_cast<std::int64_t>(j.get<std::uint64_t>()) : j.get<std::int64_t>();
        case Kind::Real: return j.get<double>();
        case Kind::Text:
        case Kind::Choice: return j.get<std::string>();
    }
    return {};
}

// Coerces and validates `v` for `s`; returns the JSON value or throws with the reason.
nlohmann::json to_json_value(const Spec& s, const SettingValue& v) {
    auto in_range = [&](double x) {
        if (s.min != s.max && (x < s.min || x > s.max))
            throw std::invalid_argument(std::format("{} must be within [{}, {}]", s.key, s.min, s.max));
    };
    switch (s.kind) {
        case Kind::Bool:
            if (auto b = std::get_if<bool>(&v)) return *b;
            break;
        case Kind::Int: {
            std::int64_t x = 0;
            if (auto i = std::get_if<std::int64_t>(&v)) x = *i;
            else if (auto d = std::get_if<double>(&v); d && std::trunc(*d) == *d) x = static_cast<std::int64_t>(*d);
            else break;
            if (x < 0) throw std::invalid_argument(s.key + " must not be negative");
            in_range(static_cast<double>(x));
            return x;
        }
        case Kind::Real: {
            double x = 0;
            if (auto d = std::get_if<double>(&v)) x = *d;
            else if (auto i = std::get_if<std::int64_t>(&v)) x = static_cast<double>(*i);
            else break;
            if (!std::isfinite(x)) throw std::invalid_argument(s.key + " must be finite");
            in_range(x);
            return x;
        }
        case Kind::Text:
        case Kind::Choice:
            if (auto str = std::get_if<std::string>(&v)) {
                if (s.kind == Kind::Choice && std::ranges::find(s.options, *str) == s.options.end())
                    throw std::invalid_argument(std::format("{} must be one of: {}", s.key, s.options | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>()));
                return *str;
            }
            break;
    }
    throw std::invalid_argument(s.key + " has the wrong value type");
}

SettingValue parse_text_value(const Spec& s, std::string_view text) {
    std::string t(text);
    switch (s.kind) {
        case Kind::Bool:
            if (t == "true" || t == "on" || t == "1") return true;
            if (t == "false" || t == "off" || t == "0") return false;
            throw std::invalid_argument(s.key + " expects true or false");
        case Kind::Int: {
            std::size_t used = 0;
            long long x = std::stoll(t, &used);
            if (used != t.size()) throw std::invalid_argument(s.key + " expects an integer");
            return static_cast<std::int64_t>(x);
        }
        case Kind::Real: {
            std::size_t used = 0;
            double x = std::stod(t, &used);
            if (used != t.size()) throw std::invalid_argument(s.key + " expects a number");
            return x;
        }
        case Kind::Text:
        case Kind::Choice: return t;
    }
    return t;
}

std::string format_value(const SettingValue& v) {
    return std::visit([](const auto& x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, bool>) return x ? "true" : "false";
        else if constexpr (std::is_same_v<T, std::string>) return x;
        else return std::format("{}", x);
    }, v);
}

// Fails before any world is touched when the inference backend is unreachable.
SimulationOptions checked_options(const EngineConfig& cfg) {
    SimulationOptions opts;
    if (cfg.cognition.mode != CognitionMode::Baseline) {
        auto backend = std::shared_ptr<IInferenceBackend>(make_backend(cfg.cognition.inference));
        std::string err;
        if (!backend->health_check(err)) throw std::runtime_error("inference backend unavailable: " + err);
        opts.backend = backend;
    }
    return opts;
}

std::unique_ptr<Simulation> make_simulation(const EngineConfig& cfg, SimulationOptions opts,
                                            const std::optional<std::filesystem::path>& snapshot) {
    auto sim = std::make_unique<Simulation>(cfg, std::move(opts));
    if (snapshot) sim->load(*snapshot);
    else sim->initialize();
    return sim;
}

view::Summary to_summary(const Stats& st) {
    view::Summary s;
    s.tick = st.tick;
    s.day = st.day;
    s.hour = st.hour;
    s.minute = st.minute;
    s.alive = st.alive;
    s.total = st.total;
    s.births = st.births;
    s.deaths = st.deaths;
    s.old_age_deaths = st.old_age_deaths;
    s.couples = st.couples;
    s.buildings = st.buildings;
    s.houses = st.houses;
    s.groups = st.groups;
    s.relationships = st.relationships;
    s.friendships = st.friendships;
    s.hostilities = st.hostilities;
    for (std::size_t r = 0; r < kResourceCount; ++r)
        s.resources.push_back({std::string(kResourceNames[r]), st.on_land[r], st.carried[r], st.stored[r]});
    s.cognition = st.cognition;
    s.awaiting = st.awaiting;
    s.queued = st.queued;
    s.in_flight = st.in_flight;
    s.llm_decisions = st.llm_decisions;
    s.utility_decisions = st.utility_decisions;
    s.fallback_decisions = st.fallback_decisions;
    s.applied = st.applied;
    s.invalid = st.invalid;
    s.valid_rate = st.valid_rate;
    s.latency_p50_ms = st.latency.p50;
    s.latency_p95_ms = st.latency.p95;
    s.gen_tok_s = st.gen_tok_s;
    s.ticks_per_s = st.ticks_per_s;
    s.sim_days_per_hour = st.sim_days_per_hour;
    s.tick_ms_mean = st.tick_ms_mean;
    s.gpu_used_mb = st.gpu.used_mb;
    s.gpu_total_mb = st.gpu.total_mb;
    return s;
}

std::uint32_t arg_id(std::istringstream& in) {
    long long v = -1;
    if (!(in >> v) || v < 0) throw std::invalid_argument("expected a numeric id");
    return static_cast<std::uint32_t>(v);
}

// Read-only commands; nullopt when `cmd` is not one of them.
std::optional<std::string> query(const Simulation& s, const std::string& cmd, std::istringstream& in) {
    if (cmd == "stats") return s.stats_text();
    if (cmd == "inspect") {
        std::string what;
        in >> what;
        AgentId id = arg_id(in);
        if (what == "agent") return s.inspect_agent(id);
        if (what == "memory") return s.inspect_memory(id);
        if (what == "relationships") return s.inspect_relationships(id);
        if (what == "inventory") return s.inspect_inventory(id);
        if (what == "group") return s.inspect_group(id);
        if (what == "prompt") return s.inspect_prompt(id);
        if (what == "mind") return s.inspect_mind(id);
        return std::string("inspect agent|memory|relationships|inventory|group|prompt <id>\n");
    }
    if (cmd == "events") {
        std::size_t n = 30;
        in >> n;
        return s.events_text(n);
    }
    if (cmd == "timeline") return s.timeline_text();
    if (cmd == "society") {
        const auto o = s.society();
        std::string out = std::format("ties {} directed, {} pairs, {} mutual friendships, {} negative | affinity min {:+.3f} max {:+.3f} mean {:+.3f}\n",
                                      o.directed_ties, o.pairs, o.mutual_friends, o.negative_edges, o.min_affinity, o.max_affinity, o.affinity.mean);
        out += "affinity histogram (-1..1, 20 bins):";
        for (auto v : o.affinity.bins) out += std::format(" {}", v);
        out += std::format("\nage mean {:.1f} | alive {} | groups {} | wealth gini {:.3f} | brains {}\n", o.age.mean, o.alive, o.groups.size(),
                           o.wealth_gini, o.brains);
        for (const auto& d : o.history)
            out += std::format("  day {:>3}: alive {} births {} deaths {} couples {} ties {} friends {} hostile {}\n", d.day, d.alive, d.births,
                               d.deaths, d.couples, d.ties, d.friendships, d.hostilities);
        return out;
    }
    if (cmd == "population") return s.population_text();
    if (cmd == "economy") return s.economy_text();
    if (cmd == "world") return s.world_text();
    if (cmd == "benchmark") {
        const auto& p = s.profile();
        std::string o = std::format("{} ticks, mean {:.3f} ms/tick\n", p.ticks, p.ticks ? p.tick_total_ms / static_cast<double>(p.ticks) : 0.0);
        for (std::size_t i = 0; i < kSubsystemCount; ++i)
            o += std::format("  {:<12} {:.3f} ms/tick\n", to_string(static_cast<Subsystem>(i)),
                             p.ticks ? p.total_ms[i] / static_cast<double>(p.ticks) : 0.0);
        o += std::format("  blocked on cognition: {:.0f} ms over {} ticks\n", p.wait_ms, p.stalled_ticks);
        return o;
    }
    return std::nullopt;
}

using Clock = std::chrono::steady_clock;

view::RunRecord run_record(const nlohmann::json& j) {
    view::RunRecord r;
    const auto at = [&](const char* pointer) -> const nlohmann::json* {
        const nlohmann::json::json_pointer p(pointer);
        return j.contains(p) ? &j.at(p) : nullptr;
    };
    const auto text = [&](const char* pointer, std::string& out) {
        if (const auto* v = at(pointer); v && v->is_string()) out = v->get<std::string>();
    };
    const auto count = [&](const char* pointer, std::int64_t& out) {
        if (const auto* v = at(pointer); v && v->is_number()) out = v->get<std::int64_t>();
    };
    const auto real = [&](const char* pointer, double& out) {
        if (const auto* v = at(pointer); v && v->is_number()) out = v->get<double>();
    };
    text("/name", r.name);
    text("/config/world/scenario", r.scenario);
    text("/config/cognition/mode", r.mode);
    text("/config/cognition/inference/model", r.model);
    text("/state_hash", r.state_hash);
    count("/config/seed", r.seed);
    if (const auto* pop = at("/config/population")) {
        if (pop->is_number()) r.population = pop->get<std::int64_t>();
        else count("/config/population/size", r.population);
    }
    count("/metrics/day", r.day);
    count("/metrics/alive", r.alive);
    count("/metrics/counters/births", r.births);
    count("/metrics/counters/deaths", r.deaths);
    count("/metrics/cognition/llm", r.llm_decisions);
    count("/metrics/cognition/prompt_tokens", r.prompt_tokens);
    count("/metrics/cognition/gen_tokens", r.gen_tokens);
    real("/metrics/cognition/valid_rate", r.valid_rate);
    real("/metrics/cognition/latency_ms/p50", r.latency_p50_ms);
    real("/wall_seconds", r.wall_seconds);
    if (const auto* ok = at("/conservation_ok"); ok && ok->is_boolean()) r.conservation_ok = ok->get<bool>() ? 1 : 0;
    if (const auto* on = at("/config/brain/enabled"); on && on->is_boolean()) {
        const auto* learning = at("/config/brain/learning");
        r.brain = !on->get<bool>() ? "off" : learning && learning->is_boolean() && !learning->get<bool>() ? "frozen" : "learning";
    }
    return r;
}

}  // namespace

std::vector<view::RunRecord> Host::read_runs(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::vector<view::RunRecord> out;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return out;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_directory(ec) && it.depth() >= 3) it.disable_recursion_pending();
        if (it->path().filename() != "summary.json") continue;
        std::ifstream in(it->path());
        auto j = nlohmann::json::parse(in, nullptr, false);
        if (j.is_discarded() || !j.is_object()) continue;
        auto r = run_record(j);
        r.path = it->path().parent_path().lexically_relative(root).generic_string();
        out.push_back(std::move(r));
    }
    std::ranges::sort(out, {}, &view::RunRecord::path);
    return out;
}

std::string frame_to_json(const view::Frame& f) {
    nlohmann::json agents = nlohmann::json::array(), buildings = nlohmann::json::array(), events = nlohmann::json::array();
    for (const auto& a : f.agents)
        agents.push_back({{"id", a.id}, {"name", f.name(a.id)}, {"x", a.x}, {"y", a.y}, {"alive", a.alive}, {"thinking", a.thinking},
                          {"action", std::string(a.action)}, {"dest_x", a.dest_x}, {"dest_y", a.dest_y}, {"health", a.health},
                          {"hunger", a.hunger}, {"thirst", a.thirst}, {"fatigue", a.fatigue}, {"loneliness", a.loneliness},
                          {"safety", a.safety}, {"happiness", a.happiness}, {"stress", a.stress}, {"home", a.home}});
    for (const auto& b : f.buildings) buildings.push_back({{"id", b.id}, {"kind", b.kind}, {"x", b.x}, {"y", b.y}, {"owner", b.owner}});
    for (const auto& e : f.events)
        events.push_back({{"tick", e.tick}, {"kind", e.kind}, {"a", e.a}, {"b", e.b}, {"x", e.x}, {"y", e.y}, {"note", e.note}});
    nlohmann::json names = nlohmann::json::array();
    for (auto n : view::kTerrainNames) names.push_back(std::string(n));
    return nlohmann::json{{"tick", f.tick}, {"day", f.day}, {"minute_of_day", f.minute_of_day}, {"width", f.width}, {"height", f.height},
                          {"terrain_names", names}, {"terrain", f.terrain.get()}, {"amount", f.amount}, {"capacity", f.capacity.get()},
                          {"agents", agents}, {"buildings", buildings}, {"events", events}}
        .dump();
}

struct Host::Impl {
    HostOptions opts;

    // Lock order: sim_mu before mu.
    mutable std::mutex sim_mu;
    std::unique_ptr<Simulation> sim;

    mutable std::mutex mu;
    std::condition_variable cv;
    bool quit = false;
    std::uint64_t pending_steps = 0;
    bool live_dirty = false;
    bool publish_requested = false;
    nlohmann::json staged;   // what the next restart builds; live keys also reach the running world
    nlohmann::json running;  // configuration of the world that exists now
    std::string watch_cmd;
    std::int32_t watch_id = -1;
    std::string error;
    bool watch_census_on = false, watch_society_on = false;
    std::optional<view::TimelineQuery> timeline_query;
    std::vector<std::int32_t> watch_ids;

    std::atomic<bool> is_running{false};
    std::atomic<double> tps{6.0};

    std::atomic<std::shared_ptr<const view::Frame>> frame;
    std::atomic<std::shared_ptr<const view::Summary>> summary;
    std::atomic<std::shared_ptr<const view::MindDetail>> mind;
    std::atomic<std::shared_ptr<const std::string>> watch_out;
    std::atomic<std::shared_ptr<const view::AgentDetail>> detail;
    std::atomic<std::shared_ptr<const view::Census>> census;
    std::atomic<std::shared_ptr<const view::TimelinePage>> timeline;
    std::atomic<std::shared_ptr<const view::Society>> society;
    std::atomic<std::shared_ptr<const std::vector<view::AgentDetail>>> details;
    std::atomic<std::uint64_t> serial{0};
    std::atomic<std::uint64_t> epoch{0};
    Clock::time_point last_frame{}, last_summary{}, next_census{}, next_society{};
    // Publish costs on the simulation thread; the next interval widens so a feed stays near 5% of the time.
    double frame_ms = 0, census_ms = 0, society_ms = 0, detail_ms = 0;
    std::optional<view::TimelineQuery> timeline_built_for;
    std::uint64_t timeline_built_seq = 0, timeline_built_epoch = UINT64_MAX;

    std::thread worker;

    void wake() { cv.notify_all(); }

    static double ms_between(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }

    double frame_interval_ms() const {
        const double cap = opts.max_frames_per_second > 0 ? 1000.0 / opts.max_frames_per_second : 0.0;
        return std::max(cap, frame_ms * 20.0);
    }

    view::Summary make_summary() const {
        view::Summary s = to_summary(sim->stats());
        const auto& st = sim->state();
        const auto& cm = sim->cognition_metrics();
        s.neural_decisions = cm.neural_decisions;
        s.replay_decisions = cm.replay_decisions;
        s.valid_rate_known = cm.applied + cm.invalid > 0;
        s.cognition_mode = to_string(st.cfg.cognition.mode);
        s.model = st.cfg.cognition.inference.model;
        s.brain_enabled = st.cfg.brain.enabled;
        s.brain_learning = st.cfg.brain.enabled && st.cfg.brain.learning;
        s.brain_params = st.cfg.brain.enabled ? st.brain.params_per_agent() : 0;
        s.days_per_year = st.cfg.life.days_per_year;
        std::size_t pairs = 0;
        const auto& adj = st.social.all();
        for (AgentId a = 0; a < adj.size(); ++a)
            for (const auto& r : adj[a]) pairs += r.other >= adj.size() || a < r.other || !st.social.find(r.other, a);
        s.relationship_pairs = pairs;
        s.frame_ms = frame_ms;
        s.census_ms = census_ms;
        s.society_ms = society_ms;
        s.detail_ms = detail_ms;
        s.frame_interval_ms = frame_interval_ms();
        return s;
    }

    // Caller holds sim_mu.
    void publish(bool force) {
        if (!sim) return;
        const auto now = Clock::now();
        const bool frame_due = force || now - last_frame >= std::chrono::duration<double, std::milli>(frame_interval_ms());
        const bool summary_due = force || opts.summaries_per_second <= 0 ||
                                 now - last_summary >= std::chrono::duration<double>(1.0 / opts.summaries_per_second);
        if (frame_due) {
            frame.store(std::make_shared<const view::Frame>(sim->frame(0)));
            last_frame = now;
            frame_ms = ms_between(now, Clock::now());
        }
        if (summary_due) {
            summary.store(std::make_shared<const view::Summary>(make_summary()));
            std::string cmd;
            std::int32_t id = -1;
            bool want_census = false, want_society = false;
            std::optional<view::TimelineQuery> tq;
            std::vector<std::int32_t> ids;
            {
                std::lock_guard lk(mu);
                cmd = watch_cmd;
                id = watch_id;
                want_census = watch_census_on;
                want_society = watch_society_on;
                tq = timeline_query;
                ids = watch_ids;
            }
            const std::size_t n = sim->state().pop.size();
            if (!cmd.empty()) watch_out.store(std::make_shared<const std::string>(run_query(cmd)));
            const auto t_detail = Clock::now();
            if (id >= 0 && static_cast<std::size_t>(id) < n) {
                detail.store(std::make_shared<const view::AgentDetail>(sim->agent_detail(static_cast<AgentId>(id))));
                mind.store(build_mind_detail(sim->state(), static_cast<AgentId>(id)));
            }
            if (!ids.empty()) {
                auto list = std::make_shared<std::vector<view::AgentDetail>>();
                for (const auto a : ids)
                    if (a >= 0 && static_cast<std::size_t>(a) < n) list->push_back(sim->agent_detail(static_cast<AgentId>(a)));
                details.store(std::move(list));
            }
            if (id >= 0 || !ids.empty()) detail_ms = ms_between(t_detail, Clock::now());
            const std::uint64_t seq = sim->observatory().chronicle.last_seq();
            const std::uint64_t ep = epoch.load();
            if (tq && (tq != timeline_built_for || seq != timeline_built_seq || ep != timeline_built_epoch)) {
                timeline.store(std::make_shared<const view::TimelinePage>(sim->timeline(*tq)));
                timeline_built_for = tq;
                timeline_built_seq = seq;
                timeline_built_epoch = ep;
            }
            if (want_census && (force || now >= next_census)) {
                const auto prev = census.load();
                const auto t0 = Clock::now();
                census.store(std::make_shared<const view::Census>(sim->census(prev && prev->tick <= sim->state().now() ? prev.get() : nullptr)));
                census_ms = ms_between(t0, Clock::now());
                next_census = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(std::max(500.0, census_ms * 20.0)));
            }
            if (want_society && (force || now >= next_society)) {
                const auto t0 = Clock::now();
                society.store(std::make_shared<const view::Society>(sim->society()));
                society_ms = ms_between(t0, Clock::now());
                next_society = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(std::max(1000.0, society_ms * 20.0)));
            }
            last_summary = now;
        }
        if (frame_due || summary_due) serial.fetch_add(1);
    }

    // Caller holds sim_mu; the old world's ids and name chunks must not reach the new one.
    void world_replaced() {
        epoch.fetch_add(1);
        census.store(nullptr);
        society.store(nullptr);
        timeline.store(nullptr);
        details.store(nullptr);
        detail.store(nullptr);
        next_census = next_society = Clock::time_point{};
    }

    std::string run_query(const std::string& line) const {
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        try {
            if (auto r = query(*sim, cmd, in)) return *r;
            return "not a read-only command: " + cmd + "\n";
        } catch (const std::exception& e) {
            return std::string("error: ") + e.what() + "\n";
        }
    }

    // Caller holds sim_mu; re-reads the world's configuration after anything that may replace it.
    void sync_config() {
        auto j = config_to_json(sim->state().cfg);
        std::lock_guard lk(mu);
        running = j;
        staged = std::move(j);
    }

    void apply_live() {
        nlohmann::json staged_copy;
        {
            std::lock_guard lk(mu);
            if (!live_dirty) return;
            live_dirty = false;
            staged_copy = staged;
        }
        sim->apply_live_settings(config_from_json(staged_copy));
        auto now_json = config_to_json(sim->state().cfg);
        std::lock_guard lk(mu);
        for (const auto& s : specs())
            if (s.apply == SettingApply::Live) running[pointer(s.key)] = now_json.at(pointer(s.key));
    }

    void loop() {
        auto next = Clock::now();
        for (;;) {
            bool do_step = false, queued_step = false;
            {
                std::unique_lock lk(mu);
                auto urgent = [&] { return quit || live_dirty || publish_requested; };
                for (;;) {
                    if (quit) return;
                    if (urgent()) break;
                    if (is_running) {
                        if (tps.load() <= 0 || Clock::now() >= next) {
                            do_step = true;
                            break;
                        }
                        cv.wait_until(lk, next, [&] { return urgent() || !is_running; });
                        continue;
                    }
                    if (pending_steps > 0) {
                        --pending_steps;
                        do_step = queued_step = true;
                        break;
                    }
                    cv.wait(lk, [&] { return urgent() || is_running || pending_steps > 0; });
                    next = Clock::now();
                }
                publish_requested = false;
            }
            try {
                std::lock_guard lk(sim_mu);
                if (!sim) continue;
                apply_live();
                if (do_step) sim->step();
                bool idle = false;
                {
                    std::lock_guard l2(mu);
                    idle = !is_running && pending_steps == 0;
                }
                publish(!do_step || idle);
            } catch (const std::exception& e) {
                std::lock_guard lk(mu);
                error = e.what();
                is_running = false;
                pending_steps = 0;
                continue;
            }
            if (do_step && !queued_step) {
                const double rate = tps.load();
                const auto now = Clock::now();
                if (rate > 0) next += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / rate));
                if (next < now) next = now;
            }
        }
    }
};

Host::Host(HostOptions opts) : impl_(std::make_unique<Impl>()) {
    auto& m = *impl_;
    m.opts = std::move(opts);
    nlohmann::json j = nlohmann::json::object();
    if (!m.opts.config_json.empty()) j = nlohmann::json::parse(m.opts.config_json, nullptr, true, true);
    else if (!m.opts.config.empty()) {
        std::ifstream f(m.opts.config);
        if (!f) throw std::runtime_error("cannot open config: " + m.opts.config.string());
        j = nlohmann::json::parse(f, nullptr, true, true);
    }
    EngineConfig cfg = config_from_json(j);
    m.sim = make_simulation(cfg, checked_options(cfg), m.opts.snapshot);
    m.tps = cfg.simulation.ticks_per_second > 0 ? cfg.simulation.ticks_per_second : m.opts.ticks_per_second;
    m.sync_config();
    m.publish(true);
    m.worker = std::thread([&m] { m.loop(); });
}

Host::~Host() {
    {
        std::lock_guard lk(impl_->mu);
        impl_->quit = true;
        impl_->is_running = false;
    }
    impl_->wake();
    if (impl_->worker.joinable()) impl_->worker.join();
}

void Host::play() {
    {
        std::lock_guard lk(impl_->mu);
        impl_->is_running = true;
    }
    impl_->wake();
}

void Host::pause() {
    {
        std::lock_guard lk(impl_->mu);
        impl_->is_running = false;
        impl_->pending_steps = 0;
    }
    impl_->wake();
}

bool Host::running() const { return impl_->is_running; }

void Host::step(std::uint64_t ticks) {
    {
        std::lock_guard lk(impl_->mu);
        impl_->pending_steps += ticks;
    }
    impl_->wake();
}

void Host::set_speed(double ticks_per_second) {
    if (!(ticks_per_second >= 0) || !std::isfinite(ticks_per_second)) throw std::invalid_argument("speed must be >= 0");
    impl_->tps = ticks_per_second;
    impl_->wake();
}

double Host::speed() const { return impl_->tps; }

std::shared_ptr<const view::Frame> Host::frame() const { return impl_->frame.load(); }
std::shared_ptr<const view::Summary> Host::summary() const { return impl_->summary.load(); }
std::uint64_t Host::frame_serial() const { return impl_->serial.load(); }

void Host::watch(std::string command_line) {
    if (command_line.empty()) impl_->watch_out.store(nullptr);
    {
        std::lock_guard lk(impl_->mu);
        impl_->watch_cmd = std::move(command_line);
        impl_->publish_requested = true;
    }
    impl_->wake();
}

std::shared_ptr<const std::string> Host::watch_output() const { return impl_->watch_out.load(); }

void Host::watch_agent(std::int32_t id) {
    impl_->detail.store(nullptr);
    impl_->mind.store(nullptr);
    {
        std::lock_guard lk(impl_->mu);
        impl_->watch_id = id;
        impl_->publish_requested = true;
    }
    impl_->wake();
}

std::shared_ptr<const view::AgentDetail> Host::agent_detail() const { return impl_->detail.load(); }

std::shared_ptr<const view::MindDetail> Host::mind_detail() const { return impl_->mind.load(); }

void Host::watch_census(bool on) {
    {
        std::lock_guard lk(impl_->mu);
        if (impl_->watch_census_on == on) return;
        impl_->watch_census_on = on;
        impl_->publish_requested = on;
    }
    if (!on) impl_->census.store(nullptr);
    impl_->wake();
}

std::shared_ptr<const view::Census> Host::census() const { return impl_->census.load(); }

void Host::watch_timeline(std::optional<view::TimelineQuery> query) {
    {
        std::lock_guard lk(impl_->mu);
        if (impl_->timeline_query == query) return;
        impl_->timeline_query = std::move(query);
        impl_->publish_requested = true;
    }
    impl_->wake();
}

std::shared_ptr<const view::TimelinePage> Host::timeline() const { return impl_->timeline.load(); }

void Host::watch_society(bool on) {
    {
        std::lock_guard lk(impl_->mu);
        if (impl_->watch_society_on == on) return;
        impl_->watch_society_on = on;
        impl_->publish_requested = on;
    }
    if (!on) impl_->society.store(nullptr);
    impl_->wake();
}

std::shared_ptr<const view::Society> Host::society() const { return impl_->society.load(); }

void Host::watch_agents(std::vector<std::int32_t> ids) {
    {
        std::lock_guard lk(impl_->mu);
        if (impl_->watch_ids == ids) return;
        impl_->watch_ids = std::move(ids);
        impl_->publish_requested = true;
        if (impl_->watch_ids.empty()) impl_->details.store(nullptr);
    }
    impl_->wake();
}

std::shared_ptr<const std::vector<view::AgentDetail>> Host::agent_details() const { return impl_->details.load(); }

std::uint64_t Host::world_epoch() const { return impl_->epoch.load(); }

std::string Host::take_error() {
    std::lock_guard lk(impl_->mu);
    return std::exchange(impl_->error, {});
}

std::vector<view::BuildingMaterials> Host::building_materials() {
    std::vector<view::BuildingMaterials> out;
    for (const BuildingRow& r : building_table())
        out.push_back({std::string(r.name), r.cost.wood, r.cost.stone, r.cost.brick, r.flats});
    return out;
}

std::vector<Setting> Host::settings() const {
    nlohmann::json staged, running;
    {
        std::lock_guard lk(impl_->mu);
        staged = impl_->staged;
        running = impl_->running;
    }
    std::vector<Setting> out;
    for (const auto& s : specs())
        out.push_back(Setting{s.key, s.label, s.group, s.apply, read_value(staged, s), read_value(running, s), s.min, s.max, s.options});
    return out;
}

std::string Host::set(std::string_view key, const SettingValue& value) {
    const Spec* spec = find_spec(key);
    if (!spec) return "unknown setting: " + std::string(key);
    try {
        auto v = to_json_value(*spec, value);
        std::lock_guard lk(impl_->mu);
        auto candidate = impl_->staged;
        candidate[pointer(spec->key)] = v;
        config_from_json(candidate);
        impl_->staged = std::move(candidate);
        if (spec->apply == SettingApply::Live) {
            impl_->live_dirty = true;
            impl_->cv.notify_all();
        }
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

bool Host::restart_pending() const {
    std::lock_guard lk(impl_->mu);
    for (const auto& s : specs())
        if (s.apply == SettingApply::Restart && impl_->staged.at(pointer(s.key)) != impl_->running.at(pointer(s.key))) return true;
    return false;
}

void Host::discard_staged() {
    std::lock_guard lk(impl_->mu);
    for (const auto& s : specs())
        if (s.apply == SettingApply::Restart) impl_->staged[pointer(s.key)] = impl_->running.at(pointer(s.key));
}

void Host::restart() {
    auto& m = *impl_;
    pause();
    nlohmann::json staged;
    {
        std::lock_guard lk(m.mu);
        staged = m.staged;
    }
    EngineConfig cfg = config_from_json(staged);
    auto sim_opts = checked_options(cfg);
    std::lock_guard lk(m.sim_mu);
    // The old world releases its history log and inference threads before the new one opens them.
    m.sim.reset();
    m.sim = make_simulation(cfg, std::move(sim_opts), std::nullopt);
    m.world_replaced();
    m.sync_config();
    {
        std::lock_guard l2(m.mu);
        m.live_dirty = false;
    }
    m.publish(true);
}

std::string Host::config_json(bool running) const {
    std::lock_guard lk(impl_->mu);
    return (running ? impl_->running : impl_->staged).dump(2);
}

std::string Host::execute(std::string_view command_line) {
    auto& m = *impl_;
    std::istringstream in{std::string(command_line)};
    std::string cmd;
    in >> cmd;
    if (cmd.empty()) return {};
    try {
        if (cmd == "help") return kHelp;
        if (cmd == "start" || cmd == "resume" || cmd == "play") {
            play();
            return std::format("running at {} ticks/s\n", speed());
        }
        if (cmd == "pause") {
            pause();
            return "paused\n";
        }
        if (cmd == "speed") {
            double v = 0;
            if (!(in >> v) || v < 0) throw std::invalid_argument("speed needs ticks per second >= 0");
            set_speed(v);
            return std::format("speed {} ticks/s ({}x real time)\n", v, v * kMinutesPerTick);
        }
        if (cmd == "settings") {
            std::string o;
            std::string group;
            for (const auto& s : settings()) {
                if (s.group != group) o += (group = s.group) + ":\n";
                o += std::format("  {:<40} {:<22} {}\n", s.key, format_value(s.value), s.apply == SettingApply::Live ? "live" : "restart");
            }
            if (restart_pending()) o += "restart pending: 'restart' builds a new world with the staged values\n";
            return o;
        }
        if (cmd == "set") {
            std::string key, rest;
            in >> key;
            std::getline(in >> std::ws, rest);
            const Spec* spec = find_spec(key);
            if (!spec) throw std::invalid_argument("unknown setting: " + key + " (see 'settings')");
            if (auto err = set(key, parse_text_value(*spec, rest)); !err.empty()) throw std::invalid_argument(err);
            return spec->apply == SettingApply::Live ? std::format("{} = {} (applies at the next tick)\n", key, rest)
                                                     : std::format("{} = {} (staged; 'restart' to apply)\n", key, rest);
        }
        if (cmd == "restart") {
            restart();
            return "new world built; paused\n";
        }
        if (cmd == "config") return config_json() + "\n";
        if (cmd == "frame") {
            std::string p;
            in >> p;
            if (p.empty()) throw std::invalid_argument("frame needs an output path");
            auto f = frame();
            std::ofstream out(p, std::ios::binary);
            if (!out) throw std::runtime_error("cannot write " + p);
            out << frame_to_json(*f);
            return std::format("frame of tick {} written to {}\n", f->tick, p);
        }

        std::lock_guard lk(m.sim_mu);
        if (!m.sim) throw std::runtime_error("no world: restart failed earlier");
        auto& s = *m.sim;
        if (cmd == "stats") return s.stats_text() + "Status: " + (running() ? "RUNNING" : "PAUSED") + "\n";
        if (cmd == "step") {
            std::uint64_t n = 1;
            in >> n;
            m.apply_live();
            s.run_ticks(n);
            m.publish(true);
            return format_tick(s.state().now()) + "\n";
        }
        if (cmd == "save") {
            std::string p;
            in >> p;
            auto info = s.save(p.empty() ? s.default_snapshot() : std::filesystem::path(p));
            return std::format("saved tick {} ({} bytes, {:.1f} ms)\n", info.tick, info.bytes, info.ms);
        }
        if (cmd == "load") {
            std::string p;
            in >> p;
            pause();
            auto info = s.load(p.empty() ? s.default_snapshot() : std::filesystem::path(p));
            m.world_replaced();
            m.sync_config();
            m.publish(true);
            return std::format("restored tick {} ({:.1f} ms); paused\n", info.tick, info.ms);
        }
        if (cmd == "export") {
            s.log().flush();
            auto db = s.log().path();
            if (db.empty()) throw std::runtime_error("no history log in this session");
            std::string o;
            for (const auto& f : EventLog::export_all(db, db.parent_path() / "export")) o += f.generic_string() + "\n";
            return o;
        }
        if (auto r = query(s, cmd, in)) return *r;
        return "unknown command; type 'help'\n";
    } catch (const std::exception& e) {
        return std::string("error: ") + e.what() + "\n";
    }
}

}  // namespace ase
