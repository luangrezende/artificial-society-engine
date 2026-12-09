#include "commands.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string_view>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "ase/population_query.hpp"
#include "brain/policy.hpp"
#include "cognition/cognition.hpp"
#include "cognition/observation.hpp"
#include "inference/scheduler.hpp"
#include "persistence/event_log.hpp"
#include "persistence/snapshot.hpp"
#include "psyche/psyche.hpp"
#include "simulation/simulation.hpp"
#include "telemetry/metrics.hpp"
#include "world/settlements.hpp"

namespace ase::app {

namespace {

nlohmann::json system_json() {
    auto si = system_info();
    auto g = gpu_stats();
    return {{"cpu", si.cpu}, {"logical_cores", si.logical_cores}, {"ram_gb", si.ram_gb}, {"os", si.os},
            {"gpu", g.available ? g.name : "unavailable"}, {"vram_total_mb", g.total_mb}};
}

void write_json(const std::filesystem::path& p, const nlohmann::json& j) {
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::trunc);
    f << j.dump(2) << "\n";
}

int world_size_for(int population) {
    return std::clamp(static_cast<int>(std::sqrt(static_cast<double>(population)) * 7.0), 64, 4096);
}

// A loaded world keeps its people, places and buildings, so only rates of behaviour may change on it.
constexpr std::string_view kBranchable[] = {"life.", "modern.", "motivation.", "communication."};

void apply_sets(nlohmann::json& j, const std::vector<std::string>& sets, bool loaded) {
    for (const auto& kv : sets) {
        const auto eq = kv.find('=');
        if (eq == std::string::npos || eq == 0) throw std::invalid_argument("--set needs key.path=value: " + kv);
        const std::string key = kv.substr(0, eq), text = kv.substr(eq + 1);
        if (loaded && std::ranges::none_of(kBranchable, [&](std::string_view p) { return key.starts_with(p); }))
            throw std::invalid_argument("--set on a loaded world only changes life.*, modern.*, motivation.* or communication.*: " + key);
        nlohmann::json value = nlohmann::json::parse(text, nullptr, false);
        if (value.is_discarded()) value = text;
        nlohmann::json* node = &j;
        std::size_t from = 0;
        for (std::size_t dot; (dot = key.find('.', from)) != std::string::npos; from = dot + 1) node = &(*node)[key.substr(from, dot - from)];
        (*node)[key.substr(from)] = value;
    }
}

}  // namespace

Args parse_args(int argc, char** argv) {
    Args a;
    int i = 1;
    if (i < argc && argv[i][0] != '-') a.command = argv[i++];
    auto need = [&](const std::string& flag) -> std::string {
        if (i + 1 >= argc) throw std::invalid_argument(flag + " needs a value");
        return argv[++i];
    };
    for (; i < argc; ++i) {
        std::string f = argv[i];
        if (f == "--config") a.config = need(f);
        else if (f == "--days") a.days = std::stoi(need(f));
        else if (f == "--population") a.population = std::stoi(need(f));
        else if (f == "--mode") a.mode = need(f);
        else if (f == "--seed") a.seed = std::stoull(need(f));
        else if (f == "--log") a.log = need(f);
        else if (f == "--load") a.load = need(f);
        else if (f == "--set") a.sets.push_back(need(f));
        else if (f == "--out") a.out = need(f);
        else if (f == "--sizes") a.sizes = need(f);
        else if (f == "--requests") a.requests = std::stoi(need(f));
        else if (f == "--quiet") a.quiet = true;
        else if (f == "--no-log") a.no_log = true;
        else if (f == "--help" || f == "-h") a.command = "help";
        else throw std::invalid_argument("unknown flag " + f);
    }
    return a;
}

EngineConfig resolve_config(const Args& a) {
    nlohmann::json j = nlohmann::json::object();
    if (a.config) {
        std::ifstream f(*a.config);
        if (!f) throw std::runtime_error("cannot open " + a.config->string());
        j = nlohmann::json::parse(f, nullptr, true, true);
    }
    if (a.population) j["population"] = *a.population;
    if (a.seed) j["seed"] = *a.seed;
    if (a.mode) j["cognition"]["mode"] = *a.mode;
    if (a.days) j["simulation"]["duration_days"] = *a.days;
    if (a.out) j["output_dir"] = a.out->generic_string();
    if (!a.config && !j.contains("world")) j["world"]["size"] = world_size_for(j.value("population", 10));
    if (!a.load) apply_sets(j, a.sets, false);
    return config_from_json(j);
}

// A helper pays a cost when its own need for the resource it gives up is already high.
constexpr float kCostlyNeed = 60.0f;

struct PersonTally {
    std::array<std::uint32_t, kActionCount> completed{}, failed{};
    std::uint32_t help_given = 0, help_refused = 0, help_given_costly = 0, help_refused_costly = 0;
    std::uint32_t gifts = 0, gifts_costly = 0;
    double stress_sum = 0.0;
    std::uint32_t stress_samples = 0;
};

bool costly_for(const WorldState& s, AgentId a, Resource r) {
    const auto& n = s.pop.needs[a];
    return (r == Resource::Food && n.hunger >= kCostlyNeed) || (r == Resource::Water && n.thirst >= kCostlyNeed);
}

void tally_event(const WorldState& s, std::vector<PersonTally>& t, const SimEvent& e) {
    if (e.a == kNoAgent) return;
    if (t.size() <= e.a) t.resize(e.a + 1);
    auto& p = t[e.a];
    switch (e.kind) {
        case EventKind::ActionCompleted: if (e.extra < kActionCount) ++p.completed[e.extra]; break;
        case EventKind::ActionFailed: if (e.extra < kActionCount) ++p.failed[e.extra]; break;
        case EventKind::HelpGiven: ++p.help_given; if (costly_for(s, e.a, e.resource)) ++p.help_given_costly; break;
        case EventKind::HelpRefused: ++p.help_refused; if (costly_for(s, e.a, e.resource)) ++p.help_refused_costly; break;
        case EventKind::Gift: ++p.gifts; if (costly_for(s, e.a, e.resource)) ++p.gifts_costly; break;
        default: break;
    }
}

nlohmann::json agent_or_null(AgentId a) { return a == kNoAgent ? nlohmann::json() : nlohmann::json(a); }

nlohmann::json people_json(const WorldState& s, const std::vector<PersonTally>& tallies) {
    nlohmann::json out = nlohmann::json::array();
    const auto& pop = s.pop;
    for (AgentId id = 0; id < pop.size(); ++id) {
        nlohmann::json personality, motives, set_point, completed, failed;
        for (std::size_t t = 0; t < kTraitCount; ++t) personality[trait_name(static_cast<Trait>(t))] = pop.personality[id].v[t];
        for (std::size_t d = 0; d < kDriveCount; ++d) {
            motives[std::string(drive_name(static_cast<Drive>(d)))] = pop.motives[id].weight[d];
            set_point[std::string(drive_name(static_cast<Drive>(d)))] = pop.motives[id].set_point[d];
        }
        const PersonTally tally = id < tallies.size() ? tallies[id] : PersonTally{};
        for (std::size_t k = 0; k < kActionCount; ++k) {
            const auto name = std::string(action_name(static_cast<ActionType>(k)));
            if (tally.completed[k]) completed[name] = tally.completed[k];
            if (tally.failed[k]) failed[name] = tally.failed[k];
        }
        int own = 0, told = 0;
        for (const auto& kp : s.memory.of(id).places) (kp.source == kNoAgent ? own : told) += 1;
        const auto& g = pop.genome[id];
        const auto& em = pop.emotions[id];
        out.push_back({
            {"id", id}, {"name", pop.names[id]}, {"alive", pop.alive[id] != 0},
            {"sex", pop.sex[id] == Sex::Female ? "female" : "male"}, {"age_years", pop.age_years[id]},
            {"born_at", pop.born_at[id] == kNever ? nlohmann::json() : nlohmann::json(pop.born_at[id])},
            {"died_at", pop.alive[id] || pop.left_at[id] != kNever ? nlohmann::json() : nlohmann::json(pop.died_at[id])},
            {"left_at", pop.left_at[id] == kNever ? nlohmann::json() : nlohmann::json(pop.left_at[id])},
            {"mother", agent_or_null(pop.mother[id])}, {"father", agent_or_null(pop.father[id])}, {"partner", agent_or_null(pop.partner[id])},
            {"personality", personality},
            {"genome", {{"plasticity", g.plasticity}, {"learning_rate", g.learning_rate}, {"exploration", g.exploration},
                        {"reward_sensitivity", g.reward_sensitivity}, {"learning_trust", g.learning_trust}}},
            {"motives", motives}, {"set_point", set_point},
            {"emotions", {{"happiness", em.happiness}, {"fear", em.fear}, {"stress", em.stress}, {"anger", em.anger},
                          {"frustration", em.frustration}, {"satisfaction", em.satisfaction}}},
            {"stress_mean", tally.stress_samples ? tally.stress_sum / tally.stress_samples : 0.0},
            {"places_own", own}, {"places_told", told},
            {"completed", completed}, {"failed", failed},
            {"help_given", tally.help_given}, {"help_refused", tally.help_refused},
            {"help_given_costly", tally.help_given_costly}, {"help_refused_costly", tally.help_refused_costly},
            {"gifts", tally.gifts}, {"gifts_costly", tally.gifts_costly},
        });
    }
    return out;
}

int cmd_run(const Args& a) {
    EngineConfig cfg = resolve_config(a);
    std::shared_ptr<IInferenceBackend> backend;
    if (cfg.cognition.mode != CognitionMode::Baseline) {
        backend = make_backend(cfg.cognition.inference);
        std::string err;
        if (!backend->health_check(err)) throw std::runtime_error("inference backend unavailable: " + err);
    }
    SimulationOptions opts;
    opts.backend = backend;
    opts.write_log = !a.no_log;
    if (a.load && a.out) opts.resume_dir = *a.out;
    Simulation sim(cfg, std::move(opts));
    if (a.load) {
        sim.load(*a.load);
        // The snapshot brings its own config; a branch may change its length, seed and rates of behaviour.
        auto j = config_to_json(sim.state().cfg);
        if (a.days) j["simulation"]["duration_days"] = *a.days;
        if (a.seed) j["seed"] = *a.seed;
        apply_sets(j, a.sets, true);
        const auto out = sim.state().cfg.output_dir;
        sim.state().cfg = config_from_json(j);
        sim.state().cfg.output_dir = out;
    } else {
        sim.initialize();
    }
    std::vector<PersonTally> tallies(sim.state().pop.size());
    {
        auto prev = sim.state().on_event;
        sim.state().on_event = [prev, &sim, &tallies](const SimEvent& e) {
            if (prev) prev(e);
            tally_event(sim.state(), tallies, e);
        };
    }
    const auto& c = sim.state().cfg;
    std::cout << std::format("run '{}' | seed {} | population {} | world {}x{} | cognition {} | out {}\n", c.name, c.simulation.seed,
                             c.population.size, c.world.width, c.world.height, to_string(c.cognition.mode), c.output_dir.generic_string());

    auto t0 = std::chrono::steady_clock::now();
    const Tick end = sim.state().now() + static_cast<Tick>(c.simulation.duration_days) * kTicksPerDay;
    while (sim.state().now() < end && sim.halt_reason().empty()) {
        sim.step();
        if (sim.state().now() % kTicksPerHour == 0) {
            const auto& pop = sim.state().pop;
            if (tallies.size() < pop.size()) tallies.resize(pop.size());
            for (AgentId id = 0; id < pop.size(); ++id)
                if (pop.alive[id]) {
                    tallies[id].stress_sum += pop.emotions[id].stress;
                    ++tallies[id].stress_samples;
                }
        }
        if (!a.quiet && sim.state().now() % (kTicksPerHour * 6) == 0) {
            auto st = sim.stats();
            std::cout << std::format("[{}] alive {} | llm {} util {} fb {} | valid {:.1f}% | q {} | tick {:.1f} ms | lat p50 {:.0f} ms\n",
                                     format_tick(st.tick), st.alive, st.llm_decisions, st.utility_decisions, st.fallback_decisions,
                                     st.valid_rate * 100.0, st.queued, st.tick_ms_mean, st.latency.p50)
                      << std::flush;
        }
    }
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    auto snap = sim.save(sim.default_snapshot());
    sim.log().flush();

    nlohmann::json summary = {
        {"name", c.name},
        {"engine_version", ASE_VERSION},
        {"git", ASE_GIT_HASH},
        {"config", config_to_json(c)},
        {"system", system_json()},
        {"model", backend ? nlohmann::json(backend->model_info()) : nlohmann::json("none (baseline)")},
        {"wall_seconds", wall},
        {"final_tick", sim.state().now()},
        {"state_hash", std::format("{:016x}", state_hash(sim.state()))},
        {"conservation_ok", sim.conservation_ok()},
        {"snapshot", {{"bytes", snap.bytes}, {"ms", snap.ms}}},
        {"metrics", sim.metrics_json()},
        {"settlements", settlements_json(find_settlements(sim.state().world))},
    };
    write_json(c.output_dir / "summary.json", summary);
    write_json(c.output_dir / "people.json", people_json(sim.state(), tallies));
    if (sim.state().psyche.active()) {
        nlohmann::json minds = nlohmann::json::array();
        for (AgentId id = 0; id < sim.state().pop.size(); ++id) minds.push_back({{"id", id}, {"name", sim.state().pop.names[id]}, {"alive", sim.state().pop.alive[id] != 0}, {"mind", psyche_agent_json(sim.state(), id)}});
        write_json(c.output_dir / "minds.json", minds);
    }
    if (!sim.halt_reason().empty()) std::cout << std::format("halted: {}\n", sim.halt_reason());
    sim.shutdown();
    if (!a.no_log) EventLog::export_all(c.output_dir / "history.db", c.output_dir / "export");
    std::cout << sim.stats_text();
    std::cout << std::format("wall {:.1f}s | conservation {} | state {:016x}\nsummary: {}\n", wall, sim.conservation_ok() ? "OK" : "MISMATCH",
                             state_hash(sim.state()), (c.output_dir / "summary.json").generic_string());
    return sim.conservation_ok() ? 0 : 3;
}

int cmd_replay(const Args& a) {
    if (!a.log) throw std::invalid_argument("replay needs --log path/to/history.db");
    EngineConfig cfg = resolve_config(a);
    auto records = EventLog::load_replay(*a.log);
    CognitionMetrics cm;
    auto replay = std::make_unique<ReplayCognition>(std::move(records), cm);
    auto* rp = replay.get();
    auto reflections = std::make_shared<RecordedBackend>(EventLog::load_reflections(*a.log));
    const auto recorded_reflections = reflections->remaining();
    const auto setting_changes = EventLog::load_setting_changes(*a.log);
    SimulationOptions opts;
    opts.write_log = false;
    opts.autosave = false;
    opts.cognition = std::move(replay);
    opts.backend = reflections;
    Simulation sim(cfg, std::move(opts));
    sim.initialize();
    const auto applied =
        run_with_setting_changes(sim, static_cast<Tick>(cfg.simulation.duration_days) * kTicksPerDay, setting_changes);
    std::cout << std::format("replayed {} ticks | live setting changes {} of {} | divergences {} | unanswered at log end {} | "
                             "reflections {} recorded, {} diverged, {} unanswered, {} unused | state {:016x} | conservation {}\n",
                             sim.state().now(), applied, setting_changes.size(), rp->divergences(), rp->unanswered(),
                             recorded_reflections, reflections->divergences(),
                             reflections->unanswered(), reflections->remaining(), state_hash(sim.state()),
                             sim.conservation_ok() ? "OK" : "MISMATCH");
    return rp->divergences() == 0 && reflections->divergences() == 0 && reflections->unanswered() == 0 ? 0 : 4;
}

int cmd_bench_scale(const Args& a) {
    std::vector<int> sizes;
    std::stringstream ss(a.sizes.value_or("10,100,1000,10000,100000,1000000"));
    for (std::string tok; std::getline(ss, tok, ',');) sizes.push_back(std::stoi(tok));
    nlohmann::json rows = nlohmann::json::array();
    std::cout << "Scale benchmark: Baseline utility cognition for every agent, no LLM, no history log, no autosave.\n"
                 "     agents   world   init_ms   rss_mb   ticks   tick_ms   agent_us   decisions/tick   sim_days/h\n";
    for (int n : sizes) {
        Args b = a;
        b.population = n;
        b.mode = "baseline";
        EngineConfig cfg = resolve_config(b);
        cfg.world.width = cfg.world.height = world_size_for(n);
        cfg.output_dir = std::filesystem::temp_directory_path() / "ase-bench";
        SimulationOptions opts;
        opts.write_log = false;
        opts.autosave = false;
        auto rss0 = process_stats().rss_mb;
        auto t0 = std::chrono::steady_clock::now();
        Simulation sim(cfg, std::move(opts));
        sim.initialize();
        double init_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        int ticks = n >= 1000000 ? 6 : n >= 100000 ? 12 : n >= 10000 ? 36 : 144;
        auto t1 = std::chrono::steady_clock::now();
        sim.run_ticks(static_cast<std::uint64_t>(ticks));
        double run_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        double tick_ms = run_ms / ticks;
        auto st = sim.stats();
        double decisions_per_tick = static_cast<double>(st.utility_decisions) / ticks;
        double days_h = 3600.0 * 1000.0 / tick_ms / kTicksPerDay;
        double rss = process_stats().rss_mb - rss0;
        std::cout << std::format("{:>11} {:>7} {:>9.0f} {:>8.0f} {:>7} {:>9.2f} {:>10.3f} {:>16.0f} {:>12.1f}\n", n, cfg.world.width, init_ms,
                                 rss, ticks, tick_ms, tick_ms * 1000.0 / n, decisions_per_tick, days_h)
                  << std::flush;
        rows.push_back({{"agents", n}, {"world", cfg.world.width}, {"init_ms", init_ms}, {"rss_delta_mb", rss}, {"ticks", ticks},
                        {"tick_ms", tick_ms}, {"per_agent_us", tick_ms * 1000.0 / n}, {"decisions_per_tick", decisions_per_tick},
                        {"sim_days_per_hour", days_h}, {"subsystem_ms", sim.metrics_json()["perf"]["subsystem_ms"]},
                        {"conservation_ok", sim.conservation_ok()}});
        sim.shutdown();
    }
    auto out = a.out.value_or("benchmarks/results") / "bench-scale.json";
    write_json(out, {{"kind", "scale"}, {"features", "baseline cognition, needs, perception, actions, economy, memory; no LLM; no event log"},
                     {"git", ASE_GIT_HASH}, {"system", system_json()}, {"rows", rows}});
    std::cout << "saved " << out.generic_string() << "\n";
    return 0;
}

int cmd_bench_psyche(const Args& a) {
    if (!a.config) throw std::invalid_argument("bench-psyche needs --config with a psyche block (e.g. experiments/12e0-*.json)");
    std::vector<int> sizes;
    std::stringstream ss(a.sizes.value_or("10,100,1000"));
    for (std::string tok; std::getline(ss, tok, ',');) sizes.push_back(std::stoi(tok));
    const int days = a.days.value_or(15);
    constexpr int kReps = 3;
    struct Arm {
        const char* name;
        bool psyche;
        bool bias;
    };
    // "cost" keeps every psyche mechanism running but adds nothing to the scores, so its life stays close to "off"
    // (intrinsic reward still reaches the network) and the difference is mostly the psyche's own cost; "full" is the
    // configured psyche, behaviour included.
    constexpr Arm arms[] = {{"off", false, false}, {"cost", true, false}, {"full", true, true}};
    nlohmann::json rows = nlohmann::json::array();
    std::cout << std::format("Psyche benchmark: {} days, {} reps per arm (median), no LLM reflection, no history log, no autosave.\n"
                             "Time is per living agent per tick, so arms with different deaths stay comparable.\n", days, kReps)
              << "  agents  arm    agent_us  overhead  psyche%  tick_ms  p99_tick_ms  alive  decisions  kB/person  max_kB  max_q  max_h  max_goals  snap_kB  snap_ms\n";
    for (int n : sizes) {
        double off_us = 0;
        for (const auto& arm : arms) {
            Args b = a;
            b.population = n;
            b.days = days;
            EngineConfig cfg = resolve_config(b);
            cfg.world.width = cfg.world.height = world_size_for(n);
            cfg.output_dir = std::filesystem::temp_directory_path() / "ase-bench";
            cfg.psyche.enabled = arm.psyche;
            cfg.psyche.reflection = false;
            if (!arm.bias) cfg.psyche.bias_scale = 0.0f;
            std::vector<double> per_agent, means, p99s, shares;
            nlohmann::json row;
            for (int rep = 0; rep < kReps; ++rep) {
                SimulationOptions opts;
                opts.write_log = false;
                opts.autosave = false;
                Simulation sim(cfg, std::move(opts));
                sim.initialize();
                const int ticks = days * kTicksPerDay;
                std::vector<double> tick_ms;
                tick_ms.reserve(static_cast<std::size_t>(ticks));
                double agent_ticks = 0;
                for (int t = 0; t < ticks; ++t) {
                    std::size_t living = 0;
                    for (auto v : sim.state().pop.alive) living += v != 0;
                    agent_ticks += static_cast<double>(living);
                    auto t0 = std::chrono::steady_clock::now();
                    sim.run_ticks(1);
                    tick_ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                }
                double sum = 0;
                for (double v : tick_ms) sum += v;
                means.push_back(sum / ticks);
                per_agent.push_back(agent_ticks > 0 ? sum * 1000.0 / agent_ticks : 0.0);
                shares.push_back(sum > 0 ? sim.state().psyche.busy_ms / sum : 0.0);
                std::sort(tick_ms.begin(), tick_ms.end());
                p99s.push_back(tick_ms[static_cast<std::size_t>(0.99 * (ticks - 1))]);
                if (rep > 0) continue;
                const auto& s = sim.state();
                const auto st = sim.stats();
                std::size_t bytes = 0, max_bytes = 0, max_q = 0, max_h = 0, max_g = 0;
                for (const auto& p : s.psyche.all()) {
                    const auto pb = psyche_bytes(p);
                    bytes += pb;
                    max_bytes = std::max(max_bytes, pb);
                    max_q = std::max(max_q, p.questions.size());
                    max_h = std::max(max_h, p.hypotheses.size());
                    max_g = std::max(max_g, p.goals.size());
                }
                const auto people = std::max<std::size_t>(1, s.psyche.size());
                sim.save(cfg.output_dir / "bench-psyche.snap");  // the first write also pays for creating the file
                // Disk time is shared with everything else on the machine: the median of five saves.
                std::vector<double> saves;
                SnapshotInfo snap;
                for (int k = 0; k < 5; ++k) {
                    snap = sim.save(cfg.output_dir / "bench-psyche.snap");
                    saves.push_back(snap.ms);
                }
                std::sort(saves.begin(), saves.end());
                snap.ms = saves[saves.size() / 2];
                row = {{"agents", n},
                       {"arm", arm.name},
                       {"alive", st.alive},
                       {"total", st.total},
                       {"decisions", st.utility_decisions + st.neural_decisions},
                       {"psyche_bytes_per_person", static_cast<double>(bytes) / static_cast<double>(people)},
                       {"psyche_bytes_max", max_bytes},
                       {"psyche_mb", static_cast<double>(bytes) / 1048576.0},
                       {"max_questions", max_q},
                       {"max_hypotheses", max_h},
                       {"max_goals", max_g},
                       {"snapshot_bytes", snap.bytes},
                       {"snapshot_ms", snap.ms},
                       {"psyche_busy_ms", psyche_json(s)["busy_ms"]},
                       {"conservation_ok", sim.conservation_ok()}};
                {
                    // The psyche's part of the snapshot without the disk: building and reading its blob.
                    std::vector<double> build, read;
                    std::size_t blob_bytes = 0;
                    for (int k = 0; k < 3; ++k) {
                        auto t0 = std::chrono::steady_clock::now();
                        const auto blob = psyche_to_blob(s.psyche);
                        auto t1 = std::chrono::steady_clock::now();
                        PsycheSystem back;
                        psyche_from_blob(blob, back);
                        auto t2 = std::chrono::steady_clock::now();
                        blob_bytes = blob.size();
                        build.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
                        read.push_back(std::chrono::duration<double, std::milli>(t2 - t1).count());
                    }
                    std::sort(build.begin(), build.end());
                    std::sort(read.begin(), read.end());
                    row["psyche_blob_bytes"] = blob_bytes;
                    row["psyche_blob_save_ms"] = build[1];
                    row["psyche_blob_load_ms"] = read[1];
                }
                std::vector<double> loads;
                for (int k = 0; k < 3; ++k) loads.push_back(sim.load(cfg.output_dir / "bench-psyche.snap").ms);
                std::sort(loads.begin(), loads.end());
                row["snapshot_load_ms"] = loads[1];
                sim.shutdown();
            }
            row["agent_us_reps"] = per_agent;
            row["tick_ms_reps"] = means;
            row["psyche_share_reps"] = shares;
            std::sort(shares.begin(), shares.end());
            row["psyche_share"] = shares[kReps / 2];
            std::sort(per_agent.begin(), per_agent.end());
            std::sort(means.begin(), means.end());
            std::sort(p99s.begin(), p99s.end());
            const double us = per_agent[kReps / 2], tick = means[kReps / 2];
            if (!arm.psyche) off_us = us;
            const double overhead = off_us > 0 ? (us - off_us) / off_us : 0.0;
            row["agent_us"] = us;
            row["tick_ms"] = tick;
            row["p99_tick_ms"] = p99s[kReps / 2];
            row["overhead_vs_off"] = overhead;
            std::cout << std::format("{:>8}  {:<5} {:>9.3f} {:>8.1f}% {:>7.1f}% {:>8.3f} {:>12.3f} {:>6} {:>10} {:>10.1f} {:>7.1f} {:>6} {:>6} {:>10} {:>8.0f} {:>8.1f}\n", n,
                                     arm.name, us, 100.0 * overhead, 100.0 * shares[kReps / 2], tick, p99s[kReps / 2], row["alive"].get<std::size_t>(),
                                     row["decisions"].get<std::uint64_t>(), row["psyche_bytes_per_person"].get<double>() / 1024.0,
                                     static_cast<double>(row["psyche_bytes_max"].get<std::size_t>()) / 1024.0, row["max_questions"].get<std::size_t>(),
                                     row["max_hypotheses"].get<std::size_t>(), row["max_goals"].get<std::size_t>(),
                                     static_cast<double>(row["snapshot_bytes"].get<std::uint64_t>()) / 1024.0, row["snapshot_ms"].get<double>())
                      << std::flush;
            rows.push_back(row);
        }
    }
    auto out = a.out.value_or("benchmarks/results") / "bench-psyche.json";
    write_json(out, {{"kind", "psyche"},
                     {"config", a.config->generic_string()},
                     {"days", days},
                     {"reps", kReps},
                     {"arms", "off = psyche disabled; cost = psyche on, bias_scale 0 (no score shift, psyche cost only); full = configured psyche"},
                     {"overhead", "agent_us (tick time per living agent) relative to off; noisy across runs"},
                     {"psyche_share", "time inside the psyche (busy_ms) over the run's tick time, measured within the same run"},
                     {"git", ASE_GIT_HASH},
                     {"system", system_json()},
                     {"rows", rows}});
    std::cout << "saved " << out.generic_string() << "\n";
    return 0;
}

int cmd_bench_infer(const Args& a) {
    Args b = a;
    if (!b.population) b.population = 200;
    EngineConfig cfg = resolve_config(b);
    cfg.output_dir = std::filesystem::temp_directory_path() / "ase-bench";
    auto backend = std::shared_ptr<IInferenceBackend>(make_backend(cfg.cognition.inference));
    std::string err;
    if (!backend->health_check(err)) throw std::runtime_error("inference backend unavailable: " + err);

    SimulationOptions opts;
    opts.write_log = false;
    opts.autosave = false;
    cfg.cognition.mode = CognitionMode::Baseline;
    Simulation sim(cfg, std::move(opts));
    sim.initialize();
    sim.run_ticks(kTicksPerHour * 8);  // let agents accumulate memories and relationships

    std::vector<AgentObservation> obs;
    ObservationLimits lim;
    lim.memory_items = cfg.cognition.memory_items;
    for (int i = 0; i < a.requests; ++i) {
        AgentId ag = static_cast<AgentId>(i % static_cast<int>(sim.state().pop.size()));
        if (!sim.state().pop.alive[ag]) continue;
        obs.push_back(observe(sim.state(), ag, static_cast<Trigger>(1 + i % 6), lim));
    }

    InferenceMetrics im;
    auto vram0 = gpu_stats();
    InferenceScheduler sched(backend, cfg.cognition.inference.slots, obs.size() + 1, im);
    auto t0 = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < obs.size(); ++i) {
        InferenceJob j;
        j.id = i;
        j.priority = decision_priority(obs[i]);
        j.request.id = i;
        j.request.system = std::string(system_prompt(cfg.cognition.prompt_format_line));
        j.request.prompt = render_prompt(obs[i]);
        j.request.schema = decision_schema(obs[i]);
        j.request.max_tokens = cfg.cognition.inference.max_output_tokens;
        j.request.temperature = cfg.cognition.inference.temperature;
        sched.submit(std::move(j));
    }
    std::vector<InferenceOutcome> done;
    double peak_vram = vram0.used_mb;
    while (done.size() < obs.size()) {
        sched.wait_any(std::chrono::milliseconds(200));
        sched.drain(done);
        peak_vram = std::max(peak_vram, gpu_stats().used_mb);
    }
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    sched.stop();

    int parsed = 0, valid = 0;
    std::map<std::string, int> actions, errors;
    for (const auto& d : done) {
        if (!d.result.ok) { ++errors["transport: " + d.result.error.substr(0, 40)]; continue; }
        auto dec = parse_decision(d.result.text, obs[d.id]);
        if (!dec) { ++errors[dec.error()]; continue; }
        ++parsed;
        ++actions[std::string(action_name(dec->action))];
        auto v = validate(sim.state(), obs[d.id].self, *dec);
        if (v.ok) ++valid;
        else ++errors["world: " + v.why];
    }
    auto lat = im.latency.summary();
    auto q = im.queue_wait.summary();
    nlohmann::json j = {
        {"kind", "inference"},
        {"git", ASE_GIT_HASH},
        {"system", system_json()},
        {"model", backend->model_info()},
        {"slots", cfg.cognition.inference.slots},
        {"requests", obs.size()},
        {"wall_s", wall},
        {"decisions_per_s", static_cast<double>(done.size()) / wall},
        {"latency_ms", {{"p50", lat.p50}, {"p95", lat.p95}, {"p99", lat.p99}, {"mean", lat.mean}}},
        {"queue_ms", {{"p50", q.p50}, {"p95", q.p95}}},
        {"prompt_tokens_avg", static_cast<double>(im.prompt_tokens.load()) / std::max<std::size_t>(1, done.size())},
        {"gen_tokens_avg", static_cast<double>(im.gen_tokens.load()) / std::max<std::size_t>(1, done.size())},
        {"aggregate_gen_tok_s", static_cast<double>(im.gen_tokens.load()) / wall},
        {"aggregate_prompt_tok_s", static_cast<double>(im.prompt_tokens.load()) / wall},
        {"per_seq_gen_tok_s", im.gen_us.load() ? static_cast<double>(im.gen_tokens.load()) / (static_cast<double>(im.gen_us.load()) / 1e6) : 0.0},
        {"max_concurrent", im.max_concurrent.load()},
        {"parsed_rate", static_cast<double>(parsed) / static_cast<double>(std::max<std::size_t>(1, done.size()))},
        {"world_valid_rate", static_cast<double>(valid) / static_cast<double>(std::max<std::size_t>(1, done.size()))},
        {"actions", actions},
        {"errors", errors},
        {"vram_device_mb", {{"before", vram0.used_mb}, {"peak", peak_vram}}},
    };
    auto out = a.out.value_or("benchmarks/results") /
               std::format("bench-infer-{}-s{}.json", cfg.cognition.inference.backend, cfg.cognition.inference.slots);
    write_json(out, j);
    std::cout << j.dump(2) << "\nsaved " << out.generic_string() << "\n";
    return 0;
}

int cmd_sysinfo() {
    std::cout << system_json().dump(2) << "\n";
    return 0;
}

int cmd_export(const Args& a) {
    if (!a.log) throw std::invalid_argument("export needs --log path/to/history.db");
    auto out = a.out.value_or(a.log->parent_path() / "export");
    for (const auto& f : EventLog::export_all(*a.log, out)) std::cout << f.generic_string() << "\n";
    return 0;
}

int cmd_bench_brain(const Args& a) {
    const int agents = a.population.value_or(1000);
    std::vector<int> hiddens;
    std::stringstream ss(a.sizes.value_or("12,123,1234"));
    for (std::string tok; std::getline(ss, tok, ',');) hiddens.push_back(std::stoi(tok));
    constexpr int kOptions = 12;
    constexpr int kRounds = 4;
    nlohmann::json rows = nlohmann::json::array();
    std::cout << std::format("Brain benchmark: {} agents, each with its own network; {} options per decision; one thread.\n", agents, kOptions)
              << "   hidden    params   kB/agent   init_ms   decide_us   learn_us   decisions/s   arena_mb\n";
    for (int hidden : hiddens) {
        BrainConfig cfg;
        cfg.hidden = hidden;
        BrainSystem brains;
        brains.configure(cfg.hidden, cfg.replay, cfg.action_heads);
        auto t0 = std::chrono::steady_clock::now();
        brains.resize(static_cast<std::size_t>(agents));
        for (AgentId id = 0; id < static_cast<AgentId>(agents); ++id) brains.init_agent(id, brain_seed(1, id), cfg.init_scale);
        const double init_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        AgentObservation o;
        o.needs.hunger = 60;
        o.agents.resize(3);
        DriveArray motives{};
        motives.fill(kMeanWeight);
        Genome g;
        std::vector<Option> options(kOptions);
        for (int i = 0; i < kOptions; ++i) {
            options[static_cast<std::size_t>(i)].decision.action = static_cast<ActionType>(i % static_cast<int>(kActionCount));
            options[static_cast<std::size_t>(i)].instinct = 0.1f * static_cast<float>(i % 5);
        }
        Rng rng(3);
        float sink = 0.0f;
        auto t1 = std::chrono::steady_clock::now();
        for (int r = 0; r < kRounds; ++r)
            for (AgentId id = 0; id < static_cast<AgentId>(agents); ++id) sink += choose(brains, id, o, motives, g, options, cfg, rng).best_q;
        const double decide_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t1).count() / (kRounds * agents);
        BrainInput x{};
        x[0] = 0.6f;
        x[kStateFeatures + 3] = 1.0f;
        for (AgentId id = 0; id < static_cast<AgentId>(agents); ++id) brains.remember(id, x, 0.5f);
        auto t2 = std::chrono::steady_clock::now();
        for (int r = 0; r < kRounds; ++r)
            for (AgentId id = 0; id < static_cast<AgentId>(agents); ++id) {
                open_transition(brains, id, x, 0);
                add_reward(brains, id, 0.3f);
                close_transition(brains, id, 0.1f, false, g.learning_rate, cfg, kTicksPerHour);
            }
        const double learn_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t2).count() / (kRounds * agents);
        const double kb = static_cast<double>(brains.bytes()) / 1024.0 / agents;
        const double arena_mb = static_cast<double>(brains.bytes()) / (1024.0 * 1024.0);
        std::cout << std::format("{:>9} {:>9} {:>10.1f} {:>9.0f} {:>11.2f} {:>10.2f} {:>13.0f} {:>10.1f}\n", hidden, brains.params_per_agent(), kb,
                                 init_ms, decide_us, learn_us, 1e6 / (decide_us + learn_us), arena_mb)
                  << std::flush;
        rows.push_back({{"hidden", hidden}, {"params_per_agent", brains.params_per_agent()}, {"agents", agents}, {"kb_per_agent", kb},
                        {"init_ms", init_ms}, {"decide_us", decide_us}, {"learn_us", learn_us},
                        {"decisions_per_s", 1e6 / (decide_us + learn_us)}, {"arena_mb", arena_mb}, {"checksum", sink}});
    }
    auto out = a.out.value_or("benchmarks/results") / "bench-brain.json";
    write_json(out, {{"kind", "brain"}, {"options_per_decision", kOptions},
                     {"what", "decide = encode + batched forward over every option + softmax sample; learn = one TD step plus one replayed step"},
                     {"git", ASE_GIT_HASH}, {"system", system_json()}, {"rows", rows}});
    std::cout << "saved " << out.generic_string() << "\n";
    return 0;
}

int cmd_bench_observatory(const Args& a) {
    std::vector<int> sizes;
    std::stringstream ss(a.sizes.value_or("1000,10000,100000,1000000"));
    for (std::string tok; std::getline(ss, tok, ',');) sizes.push_back(std::stoi(tok));
    auto time_ms = [](auto&& fn) {
        double best = 1e300;
        for (int rep = 0; rep < 3; ++rep) {
            const auto t0 = std::chrono::steady_clock::now();
            fn();
            best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        return best;
    };
    nlohmann::json rows = nlohmann::json::array();
    std::cout << "Observatory benchmark: cost of each viewer feed on the simulation thread, and of the viewer's population query.\n"
                 "     agents   first_frame_ms   frame_ms   census_ms   census_again_ms   query_ms   society_ms   timeline_ms   detail_ms   census_mb\n";
    for (int n : sizes) {
        Args b = a;
        b.population = n;
        b.mode = "baseline";
        EngineConfig cfg = resolve_config(b);
        cfg.world.width = cfg.world.height = world_size_for(n);
        cfg.output_dir = std::filesystem::temp_directory_path() / "ase-bench";
        SimulationOptions opts;
        opts.write_log = false;
        opts.autosave = false;
        const auto t_init = std::chrono::steady_clock::now();
        Simulation sim(cfg, std::move(opts));
        sim.initialize();
        const double init_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_init).count();
        const int ticks = n >= 1000000 ? 2 : 6;
        const auto t_run = std::chrono::steady_clock::now();
        sim.run_ticks(static_cast<std::uint64_t>(ticks));
        const double tick_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_run).count() / ticks;
        std::cout << std::format("{:>11} init {:.0f} ms, tick {:.1f} ms\n", n, init_ms, tick_ms) << std::flush;
        view::Census census;
        const auto t_first = std::chrono::steady_clock::now();
        (void)sim.frame();
        const double first_frame_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_first).count();
        const double frame_ms = time_ms([&] { (void)sim.frame(); });
        const double census_ms = time_ms([&] { census = sim.census(nullptr); });
        const double again_ms = time_ms([&] { (void)sim.census(&census); });
        view::PopulationQuery q;
        q.sort = view::PersonColumn::Age;
        q.descending = true;
        q.filter.text = "a";
        std::size_t matches = 0;
        const double query_ms = time_ms([&] { matches = view::query_population(census, q).size(); });
        const double society_ms = time_ms([&] { (void)sim.society(); });
        const double timeline_ms = time_ms([&] { (void)sim.timeline(view::TimelineQuery{}); });
        const double detail_ms = time_ms([&] { (void)sim.agent_detail(static_cast<AgentId>(n / 2)); });
        const double census_mb = static_cast<double>(census.rows.size() * sizeof(view::PersonRow)) / (1024.0 * 1024.0);
        std::cout << std::format("{:>11} {:>16.2f} {:>10.2f} {:>11.2f} {:>17.2f} {:>10.2f} {:>12.2f} {:>13.2f} {:>11.2f} {:>11.1f}\n", n, first_frame_ms, frame_ms, census_ms,
                                 again_ms, query_ms, society_ms, timeline_ms, detail_ms, census_mb)
                  << std::flush;
        rows.push_back({{"agents", n}, {"init_ms", init_ms}, {"tick_ms", tick_ms}, {"first_frame_ms", first_frame_ms}, {"frame_ms", frame_ms}, {"census_ms", census_ms}, {"census_incremental_ms", again_ms},
                        {"query_ms", query_ms}, {"query_matches", matches}, {"society_ms", society_ms}, {"timeline_ms", timeline_ms},
                        {"agent_detail_ms", detail_ms}, {"census_mb", census_mb}});
        sim.shutdown();
    }
    auto out = a.out.value_or("benchmarks/results") / "bench-observatory.json";
    write_json(out, {{"kind", "observatory"},
                     {"method", "best of 3 per call after initialise + a few baseline ticks; first_frame_ms = the one frame that builds the shared map layers, frame_ms = later frames that reuse unchanged layers; query = name contains 'a', sorted by age desc"},
                     {"git", ASE_GIT_HASH}, {"system", system_json()}, {"rows", rows}});
    std::cout << "saved " << out.generic_string() << "\n";
    return 0;
}

}  // namespace ase::app
