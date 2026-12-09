#pragma once

// Integration boundary for every front-end: line REPL, ImGui viewer and a Godot GDExtension.
// Only types from include/ase cross it, so a front-end never includes engine headers.
// The simulation runs on its own thread; frames and summaries are published as immutable snapshots
// that callers read without blocking a tick.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ase/mind_view.hpp"
#include "ase/world_view.hpp"

namespace ase {

struct HostOptions {
    std::filesystem::path config;                   // JSON file; empty = engine defaults
    std::string config_json;                        // inline JSON, takes precedence over `config`
    std::optional<std::filesystem::path> snapshot;  // restore this snapshot instead of creating a world
    double ticks_per_second = 6.0;                  // initial clock speed when the config has none
    double max_frames_per_second = 60.0;            // publish rate cap while the clock runs
    double summaries_per_second = 4.0;
};

using SettingValue = std::variant<bool, std::int64_t, double, std::string>;

enum class SettingApply : std::uint8_t {
    Live,     // applied at the next tick boundary
    Restart,  // staged; takes effect on restart(), which builds a new world
};

struct Setting {
    std::string key;    // dotted path in the config JSON, e.g. "cognition.memory_items"
    std::string label;
    std::string group;
    SettingApply apply = SettingApply::Restart;
    SettingValue value;                // staged value
    SettingValue running;              // value in the world that exists now
    double min = 0, max = 0;           // numeric bounds; equal means unbounded
    std::vector<std::string> options;  // allowed values when the setting is an enumeration
};

// Stable JSON form of a frame (same field names as view::Frame) for tools and engine bindings.
std::string frame_to_json(const view::Frame& f);

class Host {
public:
    // Throws when the config is invalid or the configured inference backend is unreachable.
    explicit Host(HostOptions opts);
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    void play();
    void pause();
    bool running() const;
    // Queues ticks for the simulation thread and returns at once; they run even while paused.
    void step(std::uint64_t ticks = 1);
    void set_speed(double ticks_per_second);  // 0 = as fast as possible
    double speed() const;

    std::shared_ptr<const view::Frame> frame() const;
    std::shared_ptr<const view::Summary> summary() const;
    std::uint64_t frame_serial() const;  // increases on every publish

    // The line-REPL command set ("help" lists it); returns the text the REPL would print.
    // Runs on the caller's thread and waits for the current tick, so a UI thread should prefer watch().
    std::string execute(std::string_view command_line);
    // A read-only command (e.g. "inspect agent 3") re-run by the simulation thread at the summary rate.
    void watch(std::string command_line);
    std::shared_ptr<const std::string> watch_output() const;
    // Structured detail of one agent, rebuilt by the simulation thread at the summary rate; -1 stops it.
    void watch_agent(std::int32_t id);
    // Null until the first rebuild after watch_agent, and after watch_agent(-1).
    std::shared_ptr<const view::AgentDetail> agent_detail() const;
    // Mind Inspector data of the agent given to watch_agent, at the same rate; null while psyche.enabled is off.
    std::shared_ptr<const view::MindDetail> mind_detail() const;

    // Observatory feeds. Each one is rebuilt by the simulation thread only while it is watched, at an interval that
    // keeps its cost a small share of the simulation's time; readers get immutable snapshots and never block a tick.
    void watch_census(bool on);
    std::shared_ptr<const view::Census> census() const;
    void watch_timeline(std::optional<view::TimelineQuery> query);  // nullopt stops
    std::shared_ptr<const view::TimelinePage> timeline() const;
    void watch_society(bool on);
    std::shared_ptr<const view::Society> society() const;
    // Several agents at once (selection, pinned, comparison); replaces the watched set. Details keep the set's order.
    void watch_agents(std::vector<std::int32_t> ids);
    std::shared_ptr<const std::vector<view::AgentDetail>> agent_details() const;
    // Increases whenever restart or load replaces the world, so a front-end can drop ids from the old one.
    std::uint64_t world_epoch() const;
    // Error that stopped the clock, if any; cleared on read.
    std::string take_error();

    // Materials of every building kind; fixed for the life of the program.
    static std::vector<view::BuildingMaterials> building_materials();

    std::vector<Setting> settings() const;
    // Returns an empty string on success, otherwise the reason the value was rejected.
    // Live settings reach the world at the next tick boundary without blocking the caller.
    std::string set(std::string_view key, const SettingValue& value);
    bool restart_pending() const;
    // Drops staged values that only a restart would apply.
    void discard_staged();
    // Builds a new world from the staged settings; the clock is paused afterwards.
    void restart();
    // Staged configuration, or with running = true the one the current world uses.
    std::string config_json(bool running = false) const;

    // Every summary.json up to three folders below root, by path; unreadable files are skipped. Reads only.
    static std::vector<view::RunRecord> read_runs(const std::filesystem::path& root);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ase
