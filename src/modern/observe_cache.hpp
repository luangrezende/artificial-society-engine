#pragma once

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace ase {

// Answers that would otherwise scan every person or building once per observer. On only while every observer of a
// tick looks at the same world (request_decisions builds all observations before any decision applies); each part is
// filled on first use and gives exactly what the scan gives.
struct ObserveCache {
    bool on = false;
    bool holders = false, duty = false, sites = false, workers = false, households = false, apartment = false;
    std::vector<AgentId> first_holder;     // by occupation, lowest living id
    std::vector<AgentId> first_holder_in;  // occupation * districts + district
    std::vector<std::vector<AgentId>> performing;  // by occupation: living, mid-shift
    std::unordered_map<AgentId, std::vector<std::uint32_t>> sites_of_owner;  // unfinished buildings by owner, building order
    std::vector<std::uint32_t> first_owned_site_of_kind;  // by BuildingKind: first unfinished building that has an owner
    std::vector<AgentId> establishment_owners;  // owners of live establishments, sorted
    std::unordered_map<std::uint64_t, int> workers_at;  // building << 8 | occupation -> living workers
    std::unordered_map<std::uint64_t, std::vector<AgentId>> household;  // home << 8 | flat -> living residents, by id
    std::uint32_t apartment_site = 0;  // index + 1 of the first fundable unfinished block, 0 = none
};

inline constexpr std::uint32_t kNoSiteIndex = 0xFFFFFFFFu;

struct WorldState;
// Building indices of the unfinished buildings `a` owns, in building order; the observe cache must be on.
const std::vector<std::uint32_t>& owned_sites(const WorldState& s, AgentId a);

// Turns the cache on for its lifetime and empties it after.
class ObserveScope {
public:
    explicit ObserveScope(ObserveCache& c) : c_(c) {
        c_ = ObserveCache{};
        c_.on = true;
    }
    ~ObserveScope() { c_ = ObserveCache{}; }
    ObserveScope(const ObserveScope&) = delete;
    ObserveScope& operator=(const ObserveScope&) = delete;

private:
    ObserveCache& c_;
};

}  // namespace ase
