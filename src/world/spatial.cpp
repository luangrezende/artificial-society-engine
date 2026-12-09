#include "world/spatial.hpp"

namespace ase {

void SpatialGrid::reset(int world_w, int world_h, int cell_size) {
    cell_ = std::max(1, cell_size);
    cols_ = (world_w + cell_ - 1) / cell_;
    rows_ = (world_h + cell_ - 1) / cell_;
    starts_.assign(static_cast<std::size_t>(cols_) * rows_ + 1, 0);
}

void SpatialGrid::rebuild(std::span<const Vec2i> positions, std::span<const std::uint8_t> alive) {
    positions_.assign(positions.begin(), positions.end());
    std::fill(starts_.begin(), starts_.end(), 0u);
    auto cell_of = [&](Vec2i p) { return (p.y / cell_) * cols_ + (p.x / cell_); };
    for (std::size_t a = 0; a < positions.size(); ++a)
        if (alive[a]) ++starts_[static_cast<std::size_t>(cell_of(positions[a])) + 1];
    for (std::size_t i = 1; i < starts_.size(); ++i) starts_[i] += starts_[i - 1];
    items_.resize(starts_.back());
    std::vector<std::uint32_t> cursor(starts_.begin(), starts_.end() - 1);
    for (std::size_t a = 0; a < positions.size(); ++a)
        if (alive[a]) items_[cursor[static_cast<std::size_t>(cell_of(positions[a]))]++] = static_cast<AgentId>(a);
}

}  // namespace ase
