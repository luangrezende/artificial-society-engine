#pragma once

// Observation-only bookkeeping for front-ends: the chronicle of notable events, per-agent decision tallies and a
// daily sample of the society. None of it feeds back into the world, so it stays out of the snapshot and of
// state_hash(); a loaded world rebuilds the chronicle and the tallies from the history next to its snapshot.

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "actions/decision.hpp"
#include "ase/world_view.hpp"
#include "persistence/event_log.hpp"
#include "simulation/state.hpp"

namespace ase {

view::EventCategory category_of(EventKind k);
// Births, deaths and couples: few per person, so they are kept for the whole run.
bool is_vital(EventKind k);
// Started and completed actions repeat every few ticks per person and stay out of the chronicle.
bool is_routine(EventKind k);

struct ChronicleEntry {
    std::uint64_t seq = 0;
    SimEvent event;
};

class Chronicle {
public:
    static constexpr std::size_t kCapacity = 200'000;  // non-vital events kept in memory

    void record(const SimEvent& e);
    std::uint64_t last_seq() const { return next_seq_ - 1; }
    const std::deque<ChronicleEntry>& recent() const { return recent_; }
    const std::vector<ChronicleEntry>& vital() const { return vital_; }
    // Blocks of flats finished and evictions, kept for the whole run like vital events.
    const std::vector<SimEvent>& housing() const { return housing_; }
    const std::array<std::uint64_t, static_cast<std::size_t>(view::EventCategory::Count)>& totals() const { return totals_; }
    bool evicted() const { return evicted_; }

private:
    std::deque<ChronicleEntry> recent_;
    std::vector<ChronicleEntry> vital_;
    std::vector<SimEvent> housing_;
    std::array<std::uint64_t, static_cast<std::size_t>(view::EventCategory::Count)> totals_{};
    std::uint64_t next_seq_ = 1;
    bool evicted_ = false;
};

inline constexpr std::size_t kSourceCount = 5;
inline constexpr std::uint8_t kNoSource = 255;

struct DecisionTally {
    std::vector<std::array<std::uint32_t, kSourceCount>> by_source;
    std::vector<std::uint32_t> invalid;
    std::vector<std::uint8_t> last_source;
    std::vector<LlmUse> llm;
    void note(AgentId a, DecisionSource source, bool valid);
    LlmUse& llm_of(AgentId a);
};

// Daily samples go to the history as metrics rows of their own so a loaded world keeps its curves.
std::string day_sample_json(const view::DaySample& d);
inline constexpr std::string_view kDaySamplePrefix = R"({"day_sample":)";
view::DaySample day_sample_from_json(const std::string& json);

struct Observatory {
    Chronicle chronicle;
    DecisionTally decisions;
    std::vector<view::DaySample> days;
    std::uint64_t births_seen = 0, deaths_seen = 0;
};

}  // namespace ase
