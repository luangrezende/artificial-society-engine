#pragma once

#include "core/config.hpp"
#include "population/personality.hpp"

namespace ase {

class Rng;

// Predispositions fixed at conception. Nothing learned during a life is written here, so nothing learned is
// inherited; the genome shapes how fast and how boldly an agent learns, never what it learns.
struct Genome {
    Personality temperament;          // inherited starting point of the personality
    float plasticity = 0.5f;          // 0..1: how much learning survives into adulthood and old age
    float learning_rate = 0.03f;      // base step size of the agent's own network
    float exploration = 0.08f;        // softmax temperature over the options the agent weighs
    float reward_sensitivity = 1.0f;  // gain on experienced reward before it reaches the network
    float learning_trust = 0.5f;      // 0..1: weight given to what one's own network learned against instinct (0.5 = brain.influence)
};

Genome founder_genome(const Personality& temperament, Rng& rng);
Genome inherit_genome(const Genome& mother, const Genome* father, Rng& rng, const GeneticsConfig& cfg);
// Step-size multiplier by age: high in childhood, lower in adulthood, lowest in old age; plasticity flattens it.
float stage_plasticity(const Genome& g, float age_years);

}  // namespace ase
