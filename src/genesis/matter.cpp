#include "genesis/matter.hpp"

#include <algorithm>

#include "core/rng.hpp"

namespace ase::genesis {

namespace {

constexpr std::array<std::string_view, kMatterCount> kMatterNames{"wood", "stone", "earth", "leaves",
                                                                  "fiber", "food", "composite"};
constexpr std::array<std::string_view, kPropertyCount> kPropertyNames{
    "mass", "density", "strength", "stiffness", "flexibility", "permeability", "insulation", "combustibility",
    "durability", "load_capacity"};

// Rough orders of magnitude, consistent with each other: a branch, a hand-sized rock, a lump of soil, an armful of
// leaves, a bundle of plant fibre, a handful of fruit.
//                                   mass  dens  str   stiff flex  perm  insul comb  dur   load
constexpr std::array<Properties, kMatterCount> kTypical{{
    /* wood      */ {0.24f, 0.55f, 0.65f, 0.60f, 0.35f, 0.30f, 0.55f, 0.80f, 0.65f, 0.60f},
    /* stone     */ {0.40f, 0.95f, 0.85f, 0.95f, 0.02f, 0.05f, 0.25f, 0.00f, 0.95f, 0.90f},
    /* earth     */ {0.30f, 0.60f, 0.20f, 0.30f, 0.15f, 0.55f, 0.70f, 0.00f, 0.30f, 0.30f},
    /* leaves    */ {0.04f, 0.08f, 0.05f, 0.05f, 0.90f, 0.35f, 0.50f, 0.90f, 0.15f, 0.05f},
    /* fiber     */ {0.03f, 0.20f, 0.55f, 0.10f, 0.95f, 0.80f, 0.30f, 0.70f, 0.40f, 0.10f},
    /* food      */ {0.02f, 0.40f, 0.05f, 0.10f, 0.40f, 0.60f, 0.20f, 0.30f, 0.10f, 0.05f},
    /* composite */ {0.30f, 0.50f, 0.40f, 0.40f, 0.30f, 0.40f, 0.60f, 0.20f, 0.50f, 0.40f},
}};

}  // namespace

std::string_view matter_name(Matter m) {
    return m < Matter::Count ? kMatterNames[idx(m)] : std::string_view{"?"};
}

std::optional<Matter> parse_matter(std::string_view s) {
    for (std::size_t i = 0; i < kMatterCount; ++i)
        if (kMatterNames[i] == s) return static_cast<Matter>(i);
    return std::nullopt;
}

std::string_view property_name(Property p) {
    return p < Property::Count ? kPropertyNames[idx(p)] : std::string_view{"?"};
}

std::optional<Property> parse_property(std::string_view s) {
    for (std::size_t i = 0; i < kPropertyCount; ++i)
        if (kPropertyNames[i] == s) return static_cast<Property>(i);
    return std::nullopt;
}

const Properties& typical(Matter m) { return kTypical[std::min(idx(m), kMatterCount - 1)]; }

Properties vary(Matter m, std::uint64_t seed, std::uint32_t piece_id, float spread) {
    Properties p = typical(m);
    std::uint64_t s = mix_seed(seed ^ 0x6E5E515ull, (static_cast<std::uint64_t>(piece_id) << 8) | idx(m));
    for (float& v : p) {
        const float u = static_cast<float>(splitmix64(s) >> 40) * (1.0f / 16777216.0f);
        // Symmetric around the typical value and never clipped, so the typical value is also the mean of real pieces.
        v = clamp01(v + (u * 2.0f - 1.0f) * std::min({spread, v, 1.0f - v}));
    }
    return p;
}

Properties mix(const Properties& a, const Properties& b) {
    const float ma = std::max(a[idx(Property::Mass)], 1e-3f), mb = std::max(b[idx(Property::Mass)], 1e-3f);
    const float wa = ma / (ma + mb), wb = 1.0f - wa;
    Properties out{};
    for (std::size_t i = 0; i < kPropertyCount; ++i) out[i] = a[i] * wa + b[i] * wb;
    out[idx(Property::Mass)] = clamp01(ma + mb);
    // A flexible, tensile part spread through a brittle mass holds it together.
    const Properties& tensile = a[idx(Property::Flexibility)] >= b[idx(Property::Flexibility)] ? a : b;
    const Properties& brittle = &tensile == &a ? b : a;
    const float bind = tensile[idx(Property::Flexibility)] * tensile[idx(Property::Strength)] *
                       (1.0f - brittle[idx(Property::Flexibility)]);
    out[idx(Property::Strength)] = clamp01(out[idx(Property::Strength)] + 0.5f * bind);
    out[idx(Property::Durability)] = clamp01(out[idx(Property::Durability)] + 0.4f * bind);
    out[idx(Property::LoadCapacity)] = clamp01(out[idx(Property::LoadCapacity)] + 0.3f * bind);
    // Dense, fine matter fills the gaps of a porous one.
    const float fill = std::min(a[idx(Property::Density)], b[idx(Property::Density)]);
    out[idx(Property::Permeability)] = clamp01(std::min(a[idx(Property::Permeability)], b[idx(Property::Permeability)]) *
                                               (1.0f - 0.3f * fill));
    return out;
}

Properties wetted(const Properties& p, float wetness) {
    Properties out = p;
    const float soak = std::clamp(wetness, 0.0f, 1.0f) * p[idx(Property::Permeability)];
    out[idx(Property::Strength)] *= 1.0f - 0.6f * soak;
    out[idx(Property::LoadCapacity)] *= 1.0f - 0.6f * soak;
    out[idx(Property::Combustibility)] *= 1.0f - 0.9f * std::clamp(wetness, 0.0f, 1.0f);
    return out;
}

}  // namespace ase::genesis
