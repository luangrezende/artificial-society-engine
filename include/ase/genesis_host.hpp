#pragma once

// Front-end boundary of the Genesis lab (ADR 0016). Unlike Host, the lab runs on the caller's thread: ten people
// cost well under a millisecond per tick, so the viewer advances it inside its frame budget and reads plain data.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ase/genesis_view.hpp"

namespace ase {

struct GenesisOptions {
    std::filesystem::path config;               // JSON with a "genesis_lab" object; empty = lab defaults
    std::vector<std::string> sets;              // key=value overrides, "genesis_lab." prefix optional
    std::optional<std::uint64_t> seed;          // default: the config's "seed", else 1
    std::optional<std::filesystem::path> load;  // continue a saved lab.json instead of creating one
    double ticks_per_second = 36.0;
};

class GenesisHost {
public:
    // Throws on an unreadable config or save, or a value that does not parse.
    explicit GenesisHost(GenesisOptions opts);
    ~GenesisHost();
    GenesisHost(const GenesisHost&) = delete;
    GenesisHost& operator=(const GenesisHost&) = delete;

    void play();
    void pause();
    bool running() const;
    void set_speed(double ticks_per_second);  // 0 = as many ticks as fit in the budget
    double speed() const;
    // Runs the ticks owed for `wall_seconds` of real time while playing, never longer than `budget_ms`.
    void advance(double wall_seconds, double budget_ms = 8.0);
    void step(std::uint64_t ticks = 1);

    // Rebuilt only when the lab moved since the last call.
    std::shared_ptr<const view::genesis::Frame> frame();
    std::optional<view::genesis::PersonDetail> person(std::int32_t id) const;
    std::optional<view::genesis::CellDetail> cell(int x, int y) const;

    // Writes lab.json (the same format `ase genesis-lab --out` writes, so `--load` continues it).
    void save(const std::filesystem::path& file) const;
    std::uint64_t state_hash() const;
    std::uint64_t tick() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ase
