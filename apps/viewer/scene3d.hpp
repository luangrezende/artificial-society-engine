#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include "ase/world_view.hpp"
#include "diorama.hpp"
#include "houses.hpp"

namespace ase::viewer {

// Weather drawn over the map. The simulation has no weather: this only changes the picture.
enum class Weather { Clear, Cloudy, Rain, Snow, Fog };

// Real-scale 3D map: one engine tile is 10 m, people are 1.7 m tall. Lit by the simulated sun and sky in linear
// HDR with soft shadows, ambient occlusion, fog and a colour grade; houses are composed from parts by what the
// engine says they are built of. Same contract as Diorama, which it falls back to when OpenGL 3.3 or the model
// pack is not available.
class Scene3D {
public:
    explicit Scene3D(std::filesystem::path model_pack);
    ~Scene3D();
    Scene3D(const Scene3D&) = delete;
    Scene3D& operator=(const Scene3D&) = delete;

    void draw(const view::Frame& f, const DioramaStyle& style, ImVec2 size, double move_seconds);

    std::int32_t hovered_agent() const;
    bool hovered_tile(int& x, int& y) const;
    bool clicked() const;

    void fit();
    void rotate(int quarter_turns);
    void zoom_by(float factor);
    // Height of the view in metres.
    void zoom_to(float metres);
    // Screen position of a tile centre on the ground; false while nothing is drawn yet or the point is behind the view.
    bool project(float tile_x, float tile_y, ImVec2& out) const;
    // Moves the camera over a tile; `closer` also zooms in to street scale when the view is wider than that.
    void look_at(float tile_x, float tile_y, bool closer = false);

    void set_weather(Weather w);
    Weather weather() const { return weather_; }
    // Materials of each building kind, from the host; houses are rebuilt when they arrive.
    void set_building_materials(const std::vector<view::BuildingMaterials>& materials);

    // Why the map fell back to the flat view; empty while the 3D map runs.
    const std::string& fallback_reason() const { return reason_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    Diorama flat_;
    std::filesystem::path pack_;
    std::string reason_;
    bool started_ = false;
    Weather weather_ = Weather::Clear;
    std::vector<view::BuildingMaterials> materials_;
    bool materials_dirty_ = false;
    float look_x_ = -1, look_y_ = -1, zoom_goal_ = 0;
    bool look_closer_ = false;
};

}  // namespace ase::viewer
