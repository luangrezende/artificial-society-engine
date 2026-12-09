#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "actions/decision.hpp"
#include "core/types.hpp"

namespace ase {

enum class MemoryKind : std::uint8_t {
    FoundResource, SourceDepleted, Ate, Drank, Slept, Talked, ReceivedInfo, SharedInfo,
    TradeAccepted, TradeRejected, TradeOffered, GiftReceived, GiftGiven, HelpRefused,
    JoinedGroup, LeftGroup, FormedGroup, Built, ActionFailed, MetStranger, SawDeath, NoticedStranger, PairedUp, ChildBorn,
    Count
};
const char* to_string(MemoryKind k);

struct MemoryItem {
    Tick tick = 0;
    MemoryKind kind = MemoryKind::Count;
    AgentId other = kNoAgent;
    Resource resource = Resource::Count;
    std::int16_t amount = 0;
    Vec2i where{};
    float importance = 0.3f;  // 0..1
    float valence = 0.0f;     // -1..1
    std::uint16_t count = 1;  // merged repeats
};

enum class PlaceKind : std::uint8_t { Resource, Home, Storehouse, Well, Plaza, House };

struct KnownPlace {
    Vec2i pos{};
    PlaceKind kind = PlaceKind::Resource;
    Resource resource = Resource::Count;
    std::uint16_t last_amount = 0;
    Tick last_seen = 0;
    AgentId source = kNoAgent;  // kNoAgent = seen personally
    float confidence = 1.0f;
};

// Running estimate of how well an action type served this agent: behavioral adaptation, not neural training.
struct StrategyStat {
    std::uint16_t tries = 0;
    std::uint16_t successes = 0;
    float value = 0.0f;  // EMA of observed reward
};

struct AgentMemory {
    std::vector<MemoryItem> episodic;
    std::vector<KnownPlace> places;
    std::array<StrategyStat, kActionCount> strategy{};
};

struct MemoryQuery {
    std::span<const AgentId> people;
    std::span<const Resource> resources;
    int k = 5;
};

class MemorySystem {
public:
    static constexpr std::size_t kEpisodicCap = 64;
    static constexpr std::size_t kPlaceCap = 24;
    // Fixed places other than homes never take more than half, so a big village still leaves room for resources.
    static constexpr std::size_t kFixedPlaceCap = kPlaceCap / 2;

    void resize(std::size_t n) { agents_.resize(n); }
    std::size_t size() const { return agents_.size(); }
    AgentMemory& of(AgentId a) { return agents_[a]; }
    const AgentMemory& of(AgentId a) const { return agents_[a]; }
    std::vector<AgentMemory>& all() { return agents_; }
    const std::vector<AgentMemory>& all() const { return agents_; }

    void record(AgentId a, const MemoryItem& item);
    // Returns true when the place was new to this agent.
    bool observe_place(AgentId a, const KnownPlace& place);
    void forget_place(AgentId a, Vec2i pos, Resource r);
    void learn(AgentId a, ActionType action, bool success, float reward);

    std::vector<const MemoryItem*> retrieve(AgentId a, Tick now, const MemoryQuery& q) const;
    // Daily: decay, forget weak items; without persistent memory, wipe experience.
    void consolidate(AgentId a, Tick now, bool persistent);

    std::size_t total_items() const;

private:
    std::vector<AgentMemory> agents_;
};

float memory_score(const MemoryItem& m, Tick now);

}  // namespace ase
