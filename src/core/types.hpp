#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>

namespace ase {

using AgentId = std::uint32_t;
using BuildingId = std::uint32_t;
using GroupId = std::uint32_t;
using Tick = std::uint64_t;

inline constexpr AgentId kNoAgent = 0xFFFFFFFFu;
inline constexpr BuildingId kNoBuilding = 0xFFFFFFFFu;
inline constexpr GroupId kNoGroup = 0xFFFFFFFFu;
inline constexpr Tick kNever = ~Tick{0};

inline constexpr int kMinutesPerTick = 10;
inline constexpr int kTicksPerHour = 60 / kMinutesPerTick;
inline constexpr int kTicksPerDay = 24 * kTicksPerHour;

struct Vec2i {
    std::int16_t x = 0;
    std::int16_t y = 0;
    friend bool operator==(Vec2i, Vec2i) = default;
};

inline int chebyshev(Vec2i a, Vec2i b) {
    return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y));
}

enum class Resource : std::uint8_t { Food, Water, Wood, Stone, Fiber, Count };
inline constexpr std::size_t kResourceCount = static_cast<std::size_t>(Resource::Count);
using Inventory = std::array<std::uint16_t, kResourceCount>;

enum class BuildingKind : std::uint8_t { House, Storehouse, Well, Plaza, Market, TownHall, Clinic, School, Church, Sawmill, Quarry, Brickworks,
                                       HouseSmall, Townhouse, Apartment, Bakery, Restaurant, Shop };

inline constexpr std::array<std::string_view, kResourceCount> kResourceNames = {
    "food", "water", "wood", "stone", "fiber"};

inline std::string_view resource_name(Resource r) { return kResourceNames[static_cast<std::size_t>(r)]; }

inline std::optional<Resource> parse_resource(std::string_view s) {
    for (std::size_t i = 0; i < kResourceCount; ++i)
        if (kResourceNames[i] == s) return static_cast<Resource>(i);
    return std::nullopt;
}

inline std::size_t idx(Resource r) { return static_cast<std::size_t>(r); }

}  // namespace ase
