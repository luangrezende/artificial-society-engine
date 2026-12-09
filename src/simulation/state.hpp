#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "brain/network.hpp"
#include "psyche/psyche.hpp"
#include "core/rng.hpp"
#include "memory/memory.hpp"
#include "modern/modern.hpp"
#include "population/population.hpp"
#include "social/social.hpp"
#include "world/spatial.hpp"
#include "world/world.hpp"

namespace ase {

enum class EventKind : std::uint8_t {
    ActionStarted, ActionCompleted, ActionFailed, DecisionInvalid,
    Talk, InfoShared, TradeProposed, TradeAccepted, TradeRejected, TradeExpired,
    Gift, HelpRequested, HelpGiven, HelpRefused, GroupFormed, GroupJoined, GroupLeft,
    BuildingBuilt, Death, Discovery, PairBond, Birth,
    Candidacy, Election, LawProposed, LawDecided, JobChanged, FellIll, Recovered, Converted,
    EstablishmentOpened, EstablishmentClosed, Departure, LeaseSigned, Evicted, Count
};
const char* to_string(EventKind k);

struct SimEvent {
    Tick tick = 0;
    EventKind kind = EventKind::Count;
    AgentId a = kNoAgent;
    AgentId b = kNoAgent;
    Resource resource = Resource::Count;
    std::int32_t amount = 0;
    Vec2i where{};
    std::uint32_t extra = 0;
    std::string note;
};

struct Counters {
    std::uint64_t talks = 0, info_shared = 0, places_learned_from_others = 0;
    std::uint64_t trades_proposed = 0, trades_accepted = 0, trades_rejected = 0, trades_expired = 0;
    std::uint64_t gifts = 0, help_requested = 0, help_given = 0, help_refused = 0;
    std::uint64_t groups_formed = 0, group_joins = 0, group_leaves = 0;
    std::uint64_t buildings_built = 0, deaths = 0, discoveries = 0;
    std::uint64_t pair_bonds = 0, births = 0, old_age_deaths = 0, infant_deaths = 0;
    std::uint64_t actions_started = 0, actions_completed = 0, actions_failed = 0, decisions_invalid = 0;
    std::array<std::uint64_t, kActionCount> by_action{};
};

// Everything that defines the simulated universe; snapshots serialize exactly this.
struct WorldState {
    EngineConfig cfg;
    World world;
    Population pop;
    MemorySystem memory;
    SocialGraph social;
    BrainSystem brain;  // empty unless brain.enabled
    PsycheSystem psyche;  // empty unless psyche.enabled
    ModernSystem modern;  // empty unless the scenario is modern_village
    GroupRegistry groups;
    ProposalBook proposals;
    ResourceLedger ledger;
    Counters counters;
    std::vector<std::int32_t> commons_balance;  // deposits minus takes, per agent
    Rng rng;
    SpatialGrid grid;  // derived, rebuilt each tick

    std::function<void(const SimEvent&)> on_event;
    void emit(SimEvent e) const {
        if (on_event) on_event(e);
    }

    Tick now() const { return world.clock.tick; }
};

inline bool weather_on(const WorldState& s) { return s.cfg.weather.enabled; }
// The air the inhabitants feel: the weather's temperature when weather is on, the plain daily cycle otherwise.
inline float air_temperature(const WorldState& s) {
    return weather_on(s) ? air_temperature(s.cfg.weather, s.world.weather.sky, s.now()) : s.world.clock.temperature_c();
}

}  // namespace ase
