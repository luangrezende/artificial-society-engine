#pragma once

#include <imgui.h>

#include "ase/mind_view.hpp"

namespace ase::viewer {

// Mind Inspector: draws inside the current child, full available width, with the shared ui palette.
void draw_mind_panel(const view::MindDetail& d, ImFont* heading = nullptr);

}  // namespace ase::viewer
