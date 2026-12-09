#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "geom.hpp"

namespace ase::viewer {

// What one building kind is made of, as the engine's building table says.
struct BuildingRecipe {
    int wood = 0, stone = 0, brick = 0;
    int flats = 1;
};

struct ComposedBuilding {
    std::vector<geom::Vtx> mesh;
    geom::V3 lo, hi;  // the walls, for the floor laid inside and the cut-open view
};

// True for the kinds whose look is composed from parts instead of drawn by hand.
bool composed_kind(std::string_view kind);

// Builds `kind` from walls, plinth, frame, openings and roof chosen by its materials: brick gives masonry walls, a
// stone-heavy recipe stone walls, wood with some stone a timber frame, mostly wood plank walls. `variant` picks
// finishes and proportions. Front at +z, ground at y = 0, centred on the origin.
ComposedBuilding compose_building(std::string_view kind, const BuildingRecipe& recipe, std::uint32_t variant);

}  // namespace ase::viewer
