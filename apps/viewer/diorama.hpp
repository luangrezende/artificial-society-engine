#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <imgui.h>

#include "ase/world_view.hpp"

namespace ase::viewer {

enum class AgentColor : int { Activity, Needs, Mood, Layer };

// Bit in a layer colour that draws the person faded: outside the current filter.
inline constexpr std::uint32_t kFaded = 0x01000000;

struct DioramaStyle {
    AgentColor agents = AgentColor::Activity;
    bool resources = false;  // shade tiles by how much is left to harvest
    bool names = false;
    std::int32_t selected = -1;
    std::vector<std::uint32_t> layer;  // 0xRRGGBB per agent id while agents == Layer
    std::vector<std::int32_t> marked;  // pinned or compared people, drawn with a thin ring
    bool region_tool = false;          // a left drag selects a rectangle instead of panning
};

// Isometric low-poly view of a frame: flat-shaded tiles raised by terrain, a soil slab, trees, houses and people.
// Owns the camera (zoom, pan, quarter-turn rotation) and smooths movement between frames.
class Diorama {
public:
    // Draws into the current window at the cursor and takes mouse input over that rectangle.
    // `move_seconds` is how long a step between two frames is animated.
    void draw(const view::Frame& f, const DioramaStyle& style, ImVec2 size, double move_seconds);

    std::int32_t hovered_agent() const { return hovered_agent_; }
    bool hovered_tile(int& x, int& y) const;
    bool clicked() const { return clicked_; }  // left button released without dragging

    void fit() { fit_ = true; }
    void rotate(int quarter_turns);
    void zoom_by(float factor);
    // Screen position of a tile centre on the ground; false before the first draw.
    bool project(float tile_x, float tile_y, ImVec2& out) const;
    void look_at(float tile_x, float tile_y);

private:
    struct Hit {
        std::int32_t id;
        ImVec2 at;
        float r;
    };
    struct Motion {
        ImVec2 from, to;
    };

    ImVec2 rotated(float px, float py) const;
    void world_of(int u, int v, int& x, int& y) const;
    ImVec2 proj(float u, float v, float z) const;
    ImVec2 unproject(ImVec2 screen, float z) const;  // rotated tile coordinates
    ImU32 lit(ImU32 c) const;
    void fit_now(ImVec2 size);
    void update_motion(const view::Frame& f, double now, double move_seconds);

    void tile(const view::Frame& f, int u, int v, const DioramaStyle& style);
    void building(const view::Building& b, int u, int v, float z);
    void person(const view::Agent& a, const std::string& name, ImVec2 rot_pos, float z, const DioramaStyle& style);
    void tree(ImVec2 rot_pos, float z, float scale);
    void bush(ImVec2 rot_pos, float z);
    void poly(std::initializer_list<ImVec2> pts, ImU32 col);
    void hexagon(ImVec2 c, float rx, float ry, ImU32 col, float rot = 0);

    ImDrawList* dl_ = nullptr;
    ImVec2 origin_{}, size_{}, pan_{};
    float zoom_ = 1;
    int rot_ = 0;
    bool fit_ = true;
    int w_ = 0, h_ = 0;
    float light_ = 1, night_ = 0;

    std::vector<std::int32_t> building_at_;  // per world tile, index into frame buildings or -1
    std::vector<int> bucket_start_, bucket_items_;  // agents per world tile (counting sort)
    std::vector<Motion> motion_;
    std::uint64_t motion_tick_ = UINT64_MAX;
    double motion_start_ = 0, motion_seconds_ = 0.2;
    std::vector<ImVec2> shown_;  // interpolated world position per agent this frame

    struct Label {
        ImVec2 at;
        std::string text;
        bool selected;
    };
    std::vector<Label> labels_;
    std::vector<Hit> hits_;
    std::int32_t hovered_agent_ = -1;
    bool hovered_ = false;
    bool clicked_ = false;
    bool dragged_ = false;
    ImVec2 mouse_{};
};

}  // namespace ase::viewer
