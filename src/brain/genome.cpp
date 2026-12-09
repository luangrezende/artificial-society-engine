#include "brain/genome.hpp"

#include <algorithm>
#include <cmath>

#include "core/rng.hpp"
#include "population/population.hpp"

namespace ase {

namespace {

float spread(Rng& rng) { return (rng.unit() + rng.unit() + rng.unit()) / 1.5f - 1.0f; }  // -1..1, peaked at 0

float mix(float a, float b, float lo, float hi, float mutation, Rng& rng) {
    const float mid = 0.5f * (a + b);
    return std::clamp(mid + spread(rng) * mutation * (hi - lo), lo, hi);
}

}  // namespace

Genome founder_genome(const Personality& temperament, Rng& rng) {
    Genome g;
    g.temperament = temperament;
    g.plasticity = std::clamp(0.5f + 0.25f * spread(rng), 0.05f, 1.0f);
    g.learning_rate = std::clamp(0.03f * std::exp(0.4f * spread(rng)), 0.005f, 0.1f);
    g.exploration = std::clamp(0.08f * std::exp(0.5f * spread(rng)), 0.02f, 0.3f);
    g.reward_sensitivity = std::clamp(1.0f + 0.25f * spread(rng), 0.5f, 1.5f);
    g.learning_trust = std::clamp(0.5f + 0.25f * spread(rng), 0.0f, 1.0f);
    return g;
}

Genome inherit_genome(const Genome& mother, const Genome* father, Rng& rng, const GeneticsConfig& cfg) {
    const Genome& f = father ? *father : mother;
    Genome g;
    for (std::size_t t = 0; t < kTraitCount; ++t) {
        const float v = mix(mother.temperament.v[t], f.temperament.v[t], 0.0f, 100.0f, cfg.mutation, rng);
        g.temperament.v[t] = static_cast<std::uint8_t>(std::lround(v));
    }
    g.plasticity = mix(mother.plasticity, f.plasticity, 0.05f, 1.0f, cfg.mutation, rng);
    g.learning_rate = mix(mother.learning_rate, f.learning_rate, 0.005f, 0.1f, cfg.mutation, rng);
    g.exploration = mix(mother.exploration, f.exploration, 0.02f, 0.3f, cfg.mutation, rng);
    g.reward_sensitivity = mix(mother.reward_sensitivity, f.reward_sensitivity, 0.5f, 1.5f, cfg.mutation, rng);
    g.learning_trust = mix(mother.learning_trust, f.learning_trust, 0.0f, 1.0f, cfg.mutation, rng);
    return g;
}

float stage_plasticity(const Genome& g, float age_years) {
    if (age_years < kAdultAge) return 1.5f;
    if (age_years < kElderAge) return 0.5f + 0.5f * g.plasticity;
    return 0.2f + 0.6f * g.plasticity;
}

}  // namespace ase
