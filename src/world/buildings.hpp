#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "core/types.hpp"
#include "modern/vocab.hpp"

namespace ase {

// Wood and Stone are the tile-resource stock; Brick and Clay exist only in the modern village.
enum class Material : std::uint8_t { Wood, Stone, Brick, Clay, Count };
inline constexpr std::size_t kMaterialCount = 4;
inline constexpr std::size_t kTradedMaterials = 3;  // clay never reaches the market

enum class Family : std::uint8_t { Housing, Commerce, Production, Public, Civic, Infrastructure };

// Materials and labour (agent-ticks of work) a building needs before it works.
struct BuildingSpec {
    std::uint16_t wood = 0, stone = 0, labour = 0, brick = 0;
};

struct JobSlots {
    Occupation occupation = Occupation::None;
    std::uint8_t count = 0;
};

// What one work session turns into what.
struct Recipe {
    Resource gathers = Resource::Count;  // tile resource harvested nearby
    Material in = Material::Count;
    std::uint8_t in_n = 0;
    Material in2 = Material::Count;
    std::uint8_t in2_n = 0;
    Material out = Material::Count;
    std::uint8_t out_n = 0;
};

struct BuildingRow {
    BuildingKind kind;
    std::string_view name;
    Family family;
    BuildingSpec cost;
    std::uint8_t residents;
    JobSlots jobs;
    std::uint16_t serves;
    Recipe recipe;
    bool needs_road;
    std::string_view archetype;
    std::uint8_t flats;  // households the building holds, each in its own flat; residents are shared evenly
};

std::span<const BuildingRow> building_table();
const BuildingRow& row_of(BuildingKind k);
BuildingSpec spec_of(BuildingKind k);
std::optional<BuildingKind> parse_building_kind(std::string_view s);

}  // namespace ase
