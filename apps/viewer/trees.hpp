#pragma once

#include <cstdint>
#include <vector>

#include "geom.hpp"

namespace ase::viewer {

enum class TreeShape { Broadleaf, Tall, Conifer, Bush };

// A tree or bush about one metre tall with its base at the origin, to be scaled to size: a tapered trunk and a
// canopy of jittered clusters, darker toward the inside and the bottom so it reads as a mass of leaves.
std::vector<geom::Vtx> compose_tree(TreeShape shape, std::uint32_t variant);

}  // namespace ase::viewer
