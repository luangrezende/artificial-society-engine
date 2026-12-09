#pragma once

#include <span>

#include "ase/world_view.hpp"
#include "simulation/state.hpp"

namespace ase {

// Fills o.panorama from the world and from the rest of o (history, town, groups), which must already be built;
// `housing` holds the blocks of flats finished and the evictions, oldest first.
void build_panorama(const WorldState& s, view::Society& o, std::span<const SimEvent> housing = {});

}  // namespace ase
