#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "core/types.hpp"

namespace ase {

// Uniform bucket grid rebuilt once per tick: O(n) build, O(k) radius queries.
class SpatialGrid {
public:
    void reset(int world_w, int world_h, int cell_size);
    void rebuild(std::span<const Vec2i> positions, std::span<const std::uint8_t> alive);

    template <typename Fn>
    void for_each_in_radius(Vec2i c, int radius, Fn&& fn) const {
        int cx0 = std::max(0, (c.x - radius) / cell_), cx1 = std::min(cols_ - 1, (c.x + radius) / cell_);
        int cy0 = std::max(0, (c.y - radius) / cell_), cy1 = std::min(rows_ - 1, (c.y + radius) / cell_);
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cx = cx0; cx <= cx1; ++cx) {
                int cell = cy * cols_ + cx;
                for (std::uint32_t i = starts_[cell]; i < starts_[cell + 1]; ++i) {
                    AgentId a = items_[i];
                    if (chebyshev(positions_[a], c) <= radius) fn(a);
                }
            }
    }

private:
    int cell_ = 8, cols_ = 0, rows_ = 0;
    std::vector<std::uint32_t> starts_;
    std::vector<AgentId> items_;
    std::vector<Vec2i> positions_;
};

}  // namespace ase
