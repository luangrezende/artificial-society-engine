#pragma once

#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ase/world_view.hpp"
#include "cognition/cognition.hpp"
#include "persistence/event_log.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/demography.hpp"
#include "simulation/observatory.hpp"
#include "simulation/state.hpp"
#include "telemetry/metrics.hpp"

namespace ase {

struct SimulationOptions {
    bool write_log = true;
    bool autosave = true;
    std::shared_ptr<IInferenceBackend> backend;     // overrides the configured backend
    std::unique_ptr<ICognitiveEngine> cognition;    // overrides mode-based construction (replay, tests)
    // Where a loaded world writes its history and snapshots; empty = a new folder next to the snapshot. A loaded world
    // never writes into the run it came from.
    std::filesystem::path resume_dir;
};

struct Stats {
    Tick tick = 0;
    int day = 0, hour = 0, minute = 0;
    std::size_t alive = 0, total = 0;
    std::uint64_t births = 0, deaths = 0, old_age_deaths = 0, couples = 0;
    std::size_t buildings = 0, houses = 0;
    std::array<std::int64_t, kResourceCount> on_land{}, carried{}, stored{};
    std::size_t groups = 0, relationships = 0, friendships = 0, hostilities = 0;
    std::size_t awaiting = 0, queued = 0, in_flight = 0;
    std::uint64_t llm_decisions = 0, utility_decisions = 0, neural_decisions = 0, fallback_decisions = 0, applied = 0, invalid = 0;
    double valid_rate = 1.0;
    LatencyStats::Summary latency, queue_wait;
    double gen_tok_s = 0, prompt_tok_s = 0;  // aggregate over wall time spent running
    std::uint64_t prompt_tokens = 0, gen_tokens = 0;
    GpuStats gpu;
    ProcessStats proc;
    double tick_ms_mean = 0, ticks_per_s = 0, sim_days_per_hour = 0;
    double wall_s = 0, wait_ms = 0;
    std::uint64_t stalled_ticks = 0;
    std::uintmax_t db_bytes = 0;
    std::uint64_t db_rows = 0;
    std::uint64_t db_rows_dropped = 0;
    std::string cognition;
};

class Simulation {
public:
    explicit Simulation(EngineConfig cfg, SimulationOptions opts = {});
    ~Simulation();
    Simulation(const Simulation&) = delete;
    Simulation& operator=(const Simulation&) = delete;

    void initialize();
    void step();
    void run_ticks(std::uint64_t n);
    void shutdown();
    // Takes from `next` only what a running world may change and logs the difference, so replay applies it before
    // the same tick.
    void apply_live_settings(const EngineConfig& next);
    void apply_setting_change(const SettingChange& change);

    SnapshotInfo save(const std::filesystem::path& path);
    SnapshotInfo load(const std::filesystem::path& path);
    std::filesystem::path default_snapshot() const { return state_.cfg.output_dir / "society.snap"; }

    WorldState& state() { return state_; }
    const WorldState& state() const { return state_; }
    Stats stats() const;
    nlohmann::json metrics_json() const;
    // Woman-days by the condition that decided whether she could conceive (fertile age only).
    nlohmann::json conception_gate_json() const;
    const std::deque<SimEvent>& recent_events() const { return recent_; }
    EventLog& log() { return log_; }
    const TickProfile& profile() const { return profile_; }
    const InferenceMetrics& inference_metrics() const { return im_; }
    const CognitionMetrics& cognition_metrics() const { return cm_; }
    std::string conservation_report() const;
    bool conservation_ok() const;

    std::string inspect_agent(AgentId a) const;
    std::string inspect_prompt(AgentId a) const;
    std::string inspect_mind(AgentId a) const;
    std::string inspect_memory(AgentId a) const;
    std::string inspect_relationships(AgentId a) const;
    std::string inspect_inventory(AgentId a) const;
    std::string inspect_group(GroupId g) const;
    view::AgentDetail agent_detail(AgentId a) const;  // throws std::out_of_range for an unknown id
    std::string events_text(std::size_t n) const;
    std::string timeline_text() const;
    std::string population_text() const;
    std::string economy_text() const;
    std::string world_text() const;
    std::string stats_text() const;

    view::Frame frame(Tick events_after = 0) const;

    // Observatory queries; built on the simulation thread from the live state, cheap enough for a few hertz.
    // `previous` lets the census reuse name chunks that did not change.
    view::Census census(const view::Census* previous) const;
    view::TimelinePage timeline(const view::TimelineQuery& q) const;
    view::Society society() const;
    const Observatory& observatory() const { return obs_; }
    const std::string& halt_reason() const { return halt_reason_; }

private:
    void build_cognition();
    void build_reflection();
    void populate();
    void daily();
    void apply(std::vector<DecisionResult>& results);
    void collect_and_apply(Tick now);
    void request_decisions(std::vector<std::pair<AgentId, Trigger>>& ready);
    void expire_proposals();
    void on_event(const SimEvent& e);
    void remember(const SimEvent& e);
    void restore_observatory(const std::filesystem::path& history);
    void open_resumed_log();
    void sample_day();
    // Names never change once given, so a chunk of the same size can be shared instead of copied.
    static view::NameChunks share_names(const std::vector<std::string>& names, const view::NameChunks* previous);

    WorldState state_;
    SimulationOptions opts_;
    std::unique_ptr<ICognitiveEngine> cognition_;
    InferenceMetrics im_;
    CognitionMetrics cm_;
    TickProfile profile_;
    EventLog log_;
    std::deque<SimEvent> recent_;
    mutable view::NameChunks frame_names_;
    mutable view::Layer<std::uint8_t> frame_terrain_, frame_road_;
    mutable view::Layer<std::uint16_t> frame_capacity_;
    std::deque<std::pair<Tick, std::string>> timeline_;
    Observatory obs_;
    std::vector<std::pair<AgentId, Trigger>> ready_;
    std::vector<DecisionResult> results_;
    std::uint32_t apply_batch_ = 0;
    double wall_s_ = 0;
    bool initialized_ = false;
    bool log_pending_ = false;  // a loaded world opens its log when it first steps or saves
    std::filesystem::path resumed_snapshot_, resumed_history_;
    std::shared_ptr<IInferenceBackend> reflection_backend_;  // set only with psyche.reflection
    std::string reflection_label_;
    std::string halt_reason_;  // non-empty stops run_ticks (ethics monitor)
    ConceptionGateDays conception_gate_days_{};  // observation only: counted since this process started the world
};

// Runs up to tick `until`, applying each recorded change before the tick it is stamped with; returns how many it applied.
std::size_t run_with_setting_changes(Simulation& sim, Tick until, const std::vector<SettingChange>& changes);

std::string format_tick(Tick t);

}  // namespace ase
