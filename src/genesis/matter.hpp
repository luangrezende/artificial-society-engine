#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ase::genesis {

// What a loose piece is made of. Composite is anything people make by mixing; its properties come from its parts.
enum class Matter : std::uint8_t { Wood, Stone, Earth, Leaves, Fiber, Food, Composite, Count };
inline constexpr std::size_t kMatterCount = static_cast<std::size_t>(Matter::Count);

// Every property is on a relative 0..1 scale so beliefs, evidence and truth share one unit. Mass is per piece
// (1 = kMaxPieceKg); the others are intensive.
enum class Property : std::uint8_t {
    Mass,
    Density,
    Strength,
    Stiffness,
    Flexibility,
    Permeability,
    Insulation,
    Combustibility,
    Durability,
    LoadCapacity,
    Count
};
inline constexpr std::size_t kPropertyCount = static_cast<std::size_t>(Property::Count);
inline constexpr float kMaxPieceKg = 25.0f;

using Properties = std::array<float, kPropertyCount>;

std::string_view matter_name(Matter m);
std::optional<Matter> parse_matter(std::string_view s);
std::string_view property_name(Property p);
std::optional<Property> parse_property(std::string_view s);

inline std::size_t idx(Matter m) { return static_cast<std::size_t>(m); }
inline std::size_t idx(Property p) { return static_cast<std::size_t>(p); }
inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Engine truth for a typical piece. Inhabitants never read this; they only see outcomes of acting on pieces.
const Properties& typical(Matter m);

// A real piece differs from the typical one by up to +-spread on every property (natural variation), drawn from a
// deterministic hash so the same seed and piece id give the same piece.
Properties vary(Matter m, std::uint64_t seed, std::uint32_t piece_id, float spread);

// Mixing: mass adds, intensive properties follow the mass-weighted mean, and a flexible tensile part binds a brittle
// one (strength and durability gain from the weaker part's flexibility). No named product exists in the table.
Properties mix(const Properties& a, const Properties& b);

// Wet pieces lose strength and load capacity in proportion to how much water they let in.
Properties wetted(const Properties& p, float wetness);

}  // namespace ase::genesis
