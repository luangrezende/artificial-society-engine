#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ase {

enum class Trait : std::uint8_t {
    Openness, Conscientiousness, Extraversion, Agreeableness, Neuroticism,
    Curiosity, Ambition, Empathy, Courage, Impulsivity, Aggressiveness, Trust, RiskTolerance,
    Count
};
inline constexpr std::size_t kTraitCount = static_cast<std::size_t>(Trait::Count);
const char* trait_name(Trait t);

struct Personality {
    std::array<std::uint8_t, kTraitCount> v{};
    float get(Trait t) const { return v[static_cast<std::size_t>(t)] / 100.0f; }
};

}  // namespace ase
