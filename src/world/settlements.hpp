#pragma once

#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "world/world.hpp"

namespace ase {

// Houses this close (Chebyshev tiles) to one another belong to the same place.
inline constexpr int kSettlementGap = 6;

struct Settlement {
    int houses = 0;
    Vec2i centre{};
    int distance_from_plaza = 0;  // Chebyshev tiles from the plaza to the centre
};

struct SettlementReport {
    std::vector<Settlement> settlements;  // largest first
    int houses = 0;                       // finished houses
    int houses_by_road = 0;               // with a track or paved road on one of the eight tiles around
};

// Finished houses grouped by single linkage at `gap`.
SettlementReport find_settlements(const World& w, int gap = kSettlementGap);
nlohmann::json settlements_json(const SettlementReport& r);

}  // namespace ase
