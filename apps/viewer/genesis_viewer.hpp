#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <imgui.h>

#include "ase/genesis_host.hpp"
#include "genesis_scene.hpp"
#include "viewer.hpp"

namespace ase::viewer {

// Observatory of the Genesis lab (ADR 0016): the small natural world from above, what each person built, and each
// person's beliefs next to the engine's truth, evidence, learned models, life and trust.
class GenesisViewer {
public:
    enum class Tab : int { Summary, Beliefs, Evidence, Models, Life, Relations, Personality, Count };

    struct OpenAt {
        std::int32_t select = -1;
        std::string tab;  // summary, beliefs, evidence, models, life, relations, personality
        std::string map;    // 2d or 3d
        std::string speed;  // slow, normal, fast or max; starts the clock
    };

    GenesisViewer(std::unique_ptr<GenesisHost> host, Fonts fonts, bool dark);
    void draw();
    void open(const OpenAt& at);
    // The theme the main viewer saved (ASE_VIEWER_PREFS or the per-user file), so both modes look the same.
    static bool dark_from_prefs();

private:
    void top_bar();
    void people_panel(ImVec2 size);
    void map_panel(ImVec2 size);
    void draw_map(ImVec2 origin, ImVec2 size);
    bool draw_map3d(ImVec2 origin, ImVec2 size);
    void draw_labels(ImDrawList* dl, bool above, float r, const std::function<bool(const view::genesis::Person&, ImVec2&)>& anchor);
    void map_pointer(int x, int y, std::int32_t person, bool click);
    void map_tooltip(int x, int y);
    void log_panel(ImVec2 size);
    void inspector(ImVec2 size);
    void cell_inspector();
    void tab_summary(const view::genesis::PersonDetail& d);
    void tab_beliefs(const view::genesis::PersonDetail& d);
    void tab_evidence(const view::genesis::PersonDetail& d);
    void tab_models(const view::genesis::PersonDetail& d);
    void tab_life(const view::genesis::PersonDetail& d);
    void tab_relations(const view::genesis::PersonDetail& d);
    void tab_personality(const view::genesis::PersonDetail& d);
    void person_link(std::int32_t id);
    std::string name(std::int32_t id) const;
    void select(std::int32_t id);
    void save();

    std::unique_ptr<GenesisHost> host_;
    Fonts fonts_;
    bool dark_ = false;
    std::shared_ptr<const view::genesis::Frame> frame_;
    std::optional<view::genesis::PersonDetail> detail_;
    std::uint64_t detail_tick_ = ~0ull;
    std::int32_t detail_id_ = -1;

    std::int32_t selected_ = -1;
    int cell_x_ = -1, cell_y_ = -1;  // selected place when no person is
    Tab tab_ = Tab::Summary;
    int log_tab_ = 0;
    bool log_selected_only_ = false;
    int belief_matter_ = 0;
    bool overlay_shelter_ = false, names_ = true;
    float zoom_ = 1.0f;
    bool fit_all_ = false, fit_pending_ = true;
    ImVec2 pan_{0, 0};  // in cells
    std::unique_ptr<GenesisScene> scene_ = std::make_unique<GenesisScene>();
    int map_mode_ = 1;  // 0 flat, 1 3D
    bool crowns_ = true;
    int speed_ = 1;
    std::string status_;
    double status_until_ = 0;
};

}  // namespace ase::viewer
