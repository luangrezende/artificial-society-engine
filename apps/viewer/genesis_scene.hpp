#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include "ase/genesis_view.hpp"

namespace ase::viewer {

// The Genesis lab in 3D at the engine's scale: a cell is 1 m, a placed piece stands in a 1 m band or lies flat as a
// surface at its height. How wide a standing piece or how thick a flat one is drawn are picture choices; nothing
// here adds to what the frame holds. Lit by the sun of the frame's hour, with shadows, so covers read from above.
class GenesisScene {
public:
    struct Style {
        bool shelter = false;  // tint covered cells by the share of rain the engine says they keep off
        bool crowns = true;    // tree crowns; trunks always stand
        std::int32_t selected = -1;
        ImU32 accent = 0;
    };

    GenesisScene();
    ~GenesisScene();
    GenesisScene(const GenesisScene&) = delete;
    GenesisScene& operator=(const GenesisScene&) = delete;

    // Renders into the rectangle of the last item and orbits, pans and zooms with the mouse over it. False when
    // OpenGL 3.3 is not there; error() says why and the caller keeps the flat map.
    bool draw(const view::genesis::Frame& f, const Style& style, ImVec2 origin, ImVec2 size);
    void fit(const view::genesis::Frame& f, bool whole_world);

    std::int32_t hovered_person() const { return hovered_person_; }
    bool hovered_cell(int& x, int& y) const;
    // A left click on the map that did not end a drag.
    bool clicked() const { return clicked_; }
    // Screen position of a world point (x east, y south in cells, h up in metres); false behind the camera.
    bool project(float x, float y, float h, ImVec2& out) const;
    const std::string& error() const { return error_; }

private:
    struct Mesh;
    struct Gpu;
    void build_ground(const view::genesis::Frame& f, const Style& style);
    void build_things(const view::genesis::Frame& f, const Style& style);
    void camera(ImVec2 size);
    void pick(const view::genesis::Frame& f, ImVec2 origin, ImVec2 size);

    std::unique_ptr<Gpu> gpu_;
    std::string error_;
    bool started_ = false;

    float target_x_ = 0, target_y_ = 0, yaw_ = 0.35f, pitch_ = 0.95f, dist_ = 30;
    std::array<float, 16> view_proj_{};
    float eye_[3]{}, right_[3]{}, up_[3]{}, fwd_[3]{};
    float tan_half_ = 0.36f, aspect_ = 1;
    ImVec2 origin_{0, 0}, size_{0, 0};

    std::uint64_t built_tick_ = ~0ull;
    std::vector<std::uint8_t> kinds_, built_kinds_;
    bool built_shelter_ = false, built_crowns_ = true;
    std::int32_t built_selected_ = -2;

    std::int32_t hovered_person_ = -1;
    int hover_x_ = -1, hover_y_ = -1;
    bool clicked_ = false;
};

}  // namespace ase::viewer
