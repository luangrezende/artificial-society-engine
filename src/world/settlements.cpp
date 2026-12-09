#include "world/settlements.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <numeric>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "world/buildings.hpp"

namespace ase {

namespace {

std::size_t find_root(std::vector<std::size_t>& parent, std::size_t i) {
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

bool road_beside(const World& w, Vec2i p) {
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const Vec2i q{static_cast<std::int16_t>(p.x + dx), static_cast<std::int16_t>(p.y + dy)};
            if (w.in_bounds(q) && w.at(q).road != kNoRoad) return true;
        }
    return false;
}

}  // namespace

SettlementReport find_settlements(const World& w, int gap) {
    SettlementReport r;
    std::vector<Vec2i> homes;
    for (const auto& b : w.buildings())
        if (b.complete && row_of(b.kind).family == Family::Housing) homes.push_back(b.pos);
    r.houses = static_cast<int>(homes.size());
    for (Vec2i p : homes)
        if (road_beside(w, p)) ++r.houses_by_road;
    if (homes.empty()) return r;

    // Buckets of side `gap`: any two houses within `gap` sit in the same or adjacent buckets.
    const int cell = std::max(1, gap);
    const auto key = [&](int cx, int cy) { return (static_cast<std::int64_t>(cx) << 32) ^ static_cast<std::uint32_t>(cy); };
    std::unordered_map<std::int64_t, std::vector<std::size_t>> buckets;
    for (std::size_t i = 0; i < homes.size(); ++i) buckets[key(homes[i].x / cell, homes[i].y / cell)].push_back(i);

    std::vector<std::size_t> parent(homes.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    for (std::size_t i = 0; i < homes.size(); ++i) {
        const int cx = homes[i].x / cell, cy = homes[i].y / cell;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                auto it = buckets.find(key(cx + dx, cy + dy));
                if (it == buckets.end()) continue;
                for (std::size_t j : it->second)
                    if (j > i && chebyshev(homes[i], homes[j]) <= gap) parent[find_root(parent, j)] = find_root(parent, i);
            }
    }

    struct Acc { int n = 0; std::int64_t x = 0, y = 0; };
    std::unordered_map<std::size_t, Acc> groups;
    for (std::size_t i = 0; i < homes.size(); ++i) {
        auto& g = groups[find_root(parent, i)];
        ++g.n;
        g.x += homes[i].x;
        g.y += homes[i].y;
    }
    for (const auto& [root, g] : groups) {
        Settlement s;
        s.houses = g.n;
        s.centre = Vec2i{static_cast<std::int16_t>(g.x / g.n), static_cast<std::int16_t>(g.y / g.n)};
        s.distance_from_plaza = chebyshev(s.centre, w.plaza());
        r.settlements.push_back(s);
    }
    std::ranges::sort(r.settlements, [](const Settlement& a, const Settlement& b) {
        if (a.houses != b.houses) return a.houses > b.houses;
        if (a.centre.y != b.centre.y) return a.centre.y < b.centre.y;
        return a.centre.x < b.centre.x;
    });
    return r;
}

nlohmann::json settlements_json(const SettlementReport& r) {
    nlohmann::json places = nlohmann::json::array();
    for (const auto& s : r.settlements)
        places.push_back({{"houses", s.houses}, {"x", s.centre.x}, {"y", s.centre.y}, {"distance_from_plaza", s.distance_from_plaza}});
    return {{"houses", r.houses}, {"houses_by_road", r.houses_by_road}, {"count", r.settlements.size()}, {"places", places}};
}

}  // namespace ase
