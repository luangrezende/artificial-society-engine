#pragma once

#include <memory>

#include "ase/mind_view.hpp"
#include "core/types.hpp"

namespace ase {

struct WorldState;

// Null when the psyche is off or the id is out of range.
std::shared_ptr<const view::MindDetail> build_mind_detail(const WorldState& s, AgentId a);

}  // namespace ase
