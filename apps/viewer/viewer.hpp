#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include "ase/host.hpp"
#include "ase/population_query.hpp"
#include "diorama.hpp"
#include "scene3d.hpp"

namespace ase::viewer {

struct Fonts {
    ImFont* regular = nullptr;
    ImFont* semibold = nullptr;
};

// Filters and sorts the census away from the UI thread: a million rows take tens of milliseconds.
class PopulationWorker {
public:
    struct Result {
        std::shared_ptr<const view::Census> census;
        view::PopulationQuery query;
        std::vector<std::uint32_t> ids;
        double ms = 0;
    };

    PopulationWorker();
    ~PopulationWorker();
    PopulationWorker(const PopulationWorker&) = delete;
    PopulationWorker& operator=(const PopulationWorker&) = delete;

    // Runs the query once the worker is free; a newer request replaces an unstarted one.
    void request(std::shared_ptr<const view::Census> census, const view::PopulationQuery& q);
    std::shared_ptr<const Result> result() const;

private:
    void run();

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::shared_ptr<const view::Census> census_;
    view::PopulationQuery query_;
    bool pending_ = false, quit_ = false;
    std::shared_ptr<const Result> result_;
    std::thread thread_;
};

enum class Center : int {
    World, Population, Genealogy, Social, Cognition, Culture, Politics, Institutions, Economy, Technology, History, Experiments,
    Performance, Compare, Count
};

enum class Tab : int {
    Summary, Brain, Mind, Personality, Beliefs, Memory, Relations, Family, Goals, Knowledge, Economy, Decisions, Life, Technical, Count
};

enum class Layer : int {
    Activity, Needs, Mood, Health, Stress, Household, Generation, Group, Wealth, Skill, Relation, Cognition, Age, Count
};

// Social talk and failures are hidden until asked for: they outnumber everything else.
inline constexpr std::uint32_t kTimelineDefault = ((1u << static_cast<unsigned>(view::EventCategory::Count)) - 1) &
                                                  ~(1u << static_cast<unsigned>(view::EventCategory::Social)) &
                                                  ~(1u << static_cast<unsigned>(view::EventCategory::Failure));

struct Prefs {
    float left_w = 300, right_w = 460, bottom_h = 190;
    bool left_open = true, right_open = true, bottom_open = false, right_wide = false;
    bool dark = false;
    bool names = false, follow = false, show_route = true, density = false, panorama = true;
    int layer = static_cast<int>(Layer::Activity);
    std::array<bool, view::kPersonColumnCount> columns{};
    std::uint32_t timeline_categories = 0;
    std::vector<std::uint32_t> favorites;
};

// Where the viewer opens; names are the ids printed by `ase-viewer --help`.
struct OpenAt {
    std::int32_t select = -1;
    std::vector<std::int32_t> compare;
    std::string view, tab;
    bool timeline = false;
    std::string weather;  // clear, cloudy, rain, snow, fog: preview for a world without weather
    float zoom = 0;       // height of the map view in metres, 0 keeps the default
};

class Viewer {
public:
    Viewer(std::unique_ptr<Host> host, std::string notice, Fonts fonts, std::filesystem::path model_pack);
    ~Viewer();
    // Draws one UI frame into the current ImGui context.
    void draw();
    void open(const OpenAt& at);

private:
    struct RunInfo {
        std::string scenario, mode, model;
        std::uint64_t seed = 0;
    };

    void shortcuts();
    void top_bar(const view::Summary* s);
    void transport(float& x, float y);
    void nav_bar();
    bool splitter(const char* id, bool vertical, float& value, float min, float max, float length, bool invert);
    void center(const view::Frame& f, const view::Summary* s, ImVec2 size);

    void stage(const view::Frame& f, ImVec2 size);
    void map_overlays(const view::Frame& f, ImVec2 origin, ImVec2 size);
    void map_toolbar(ImVec2 origin, ImVec2 size);
    bool world_weather() const { return frame_ && frame_->sky >= 0; }  // the simulation runs with weather
    std::string weather_line() const;
    void round_corners(ImVec2 origin, ImVec2 size, float r);
    void layer_menu();
    void panorama_panel(ImVec2 origin, ImVec2 size, float right_inset);
    void panorama_now(const view::Panorama& p);
    void panorama_years(const view::Panorama& p);
    void update_layer(const view::Frame& f);
    void density_overlay(const view::Frame& f, ImVec2 origin, ImVec2 size);

    void population_panel(const view::Frame& f, ImVec2 size);
    void population_filters(bool wide);
    void filter_chips();
    int active_filters() const;
    void population_list(const view::Frame& f);
    void population_table();
    void refresh_query();

    void inspector(const view::Frame& f, const view::Summary* s, ImVec2 size);
    void inspector_header(const view::Frame& f, const view::AgentDetail& d);
    void tab_summary(const view::Frame& f, const view::AgentDetail& d);
    void tab_brain(const view::AgentDetail& d, const view::Summary* s);
    void brain_neurons(const view::BrainRecord& b);
    void tab_mind();
    void tab_personality(const view::AgentDetail& d);
    void tab_beliefs(const view::AgentDetail& d);
    void tab_memory(const view::Frame& f, const view::AgentDetail& d);
    void tab_relations(const view::AgentDetail& d);
    void tab_family(const view::AgentDetail& d);
    void tab_goals(const view::AgentDetail& d);
    void tab_knowledge(const view::AgentDetail& d);
    void tab_economy(const view::AgentDetail& d);
    void tab_decisions(const view::Frame& f, const view::AgentDetail& d, const view::Summary* s);
    void tab_life(const view::AgentDetail& d);
    void tab_technical(const view::AgentDetail& d);
    void ego_graph(const view::AgentDetail& d, float height);
    void family_tree(const view::AgentDetail& d);

    void view_genealogy(const view::Summary* s);
    void view_social(const view::Summary* s);
    void view_cognition(const view::Summary* s);
    void view_culture();
    void view_politics();
    void view_institutions();
    void view_economy(const view::Summary* s);
    void view_technology();
    void view_history();
    void view_experiments(const view::Summary* s);
    void runs_table();
    void view_performance(const view::Summary* s);
    void view_compare();

    void timeline_panel(const view::Frame& f, ImVec2 size);
    void timeline_item(const view::TimelineItem& it, int today, bool with_people);
    std::string event_text(const view::TimelineItem& it) const;

    void select(std::int32_t agent, bool remember = true);
    void locate(std::int32_t agent);
    void refresh_marks();
    void go_back();
    void go_forward();
    void toggle_mark(std::int32_t agent);
    void toggle_pin(std::int32_t agent);
    void toggle_favorite(std::int32_t agent);
    bool is_favorite(std::int32_t agent) const;
    void sync_watch();
    void reset_after_restart();
    void person_link(std::int32_t id, const std::string& label, std::uint32_t ink = 0);
    std::string name(std::int32_t id) const;
    const view::AgentDetail* detail_of(std::int32_t id) const;

    void refresh_run_info();
    void measure_rate(const view::Summary& s);
    std::string doing(const view::Frame& f, const view::Agent& a) const;
    std::string cognition_chip(const view::Summary* s) const;

    void load_prefs();
    void save_prefs() const;
    void apply_theme();

    void settings_drawer();
    void console(ImVec2 origin, ImVec2 size);

    std::unique_ptr<Host> host_;
    std::string notice_;
    std::string error_;
    std::string status_;  // short confirmation, e.g. after saving
    double status_until_ = 0;
    Fonts fonts_;
    Scene3D diorama_;
    DioramaStyle style_;
    RunInfo run_;
    double run_info_time_ = -1;
    int clock_day_ = 0, clock_minute_ = 0;  // from the frame, so the clock matches the light on the map
    Prefs prefs_;
    std::filesystem::path prefs_path_;
    double prefs_saved_at_ = 0;
    mutable std::string saved_prefs_;
    std::shared_ptr<const view::Frame> frame_;
    std::shared_ptr<const std::vector<view::AgentDetail>> details_;

    Center center_ = Center::World;
    Tab tab_ = Tab::Summary;
    bool settings_open_ = false;
    std::vector<view::RunRecord> runs_;
    char runs_root_[260] = "runs";
    char runs_filter_[64] = "";
    bool runs_read_ = false;
    bool console_open_ = false;

    std::int32_t selected_ = -1;
    std::vector<std::int32_t> marked_;  // chosen for comparison, also highlighted on the map
    std::vector<std::int32_t> pinned_;  // kept at the top of the list and in the inspector's quick bar
    std::vector<std::int32_t> back_, forward_;
    std::uint64_t epoch_ = 0;
    bool locate_pending_ = false;
    float zoom_pending_ = 0;

    std::shared_ptr<const view::Census> census_;
    PopulationWorker worker_;
    view::PopulationQuery query_;
    view::PopulationQuery requested_query_;
    std::shared_ptr<const view::Census> requested_census_;
    double query_dirty_at_ = -1;
    char search_[64] = {};
    bool focus_search_ = false;
    std::int32_t mind_watch_ = -2;
    bool filters_open_ = false;
    std::vector<std::uint32_t> children_offsets_, children_;  // children index over the census, for descendants
    std::shared_ptr<const view::Census> children_built_for_;
    bool scroll_to_selected_ = false;

    bool region_tool_ = false;
    bool region_dragging_ = false;
    int region_x0_ = 0, region_y0_ = 0, region_x1_ = 0, region_y1_ = 0;

    char memory_search_[64] = {};
    int memory_sort_ = 0;
    int relation_sort_ = 0;
    bool relation_graph_ = true;
    int decision_filter_ = -1;

    view::TimelineQuery timeline_query_;
    char timeline_search_[64] = {};
    bool timeline_selected_only_ = false;
    bool timeline_filters_open_ = false;
    std::uint64_t timeline_expanded_ = 0;
    std::vector<std::uint64_t> timeline_pages_;  // before_seq of each page we paged through, for going back

    std::string settings_error_;
    std::unordered_map<std::string, std::string> edits_;
    std::unordered_map<std::string, std::string> field_errors_;
    std::unordered_map<std::string, double> applied_at_;
    bool server_open_ = false;
    std::unordered_map<std::string, ImVec2> overlay_size_;
    std::size_t panorama_years_shown_ = 20;
    std::vector<std::string> console_lines_;
    char console_input_[256] = {};
    bool console_scroll_ = false;
    bool console_focus_ = false;

    std::uint64_t rate_tick_ = 0;
    double rate_time_ = 0;
    double measured_tps_ = 0;  // ticks per wall-clock second; Summary::ticks_per_s is compute capacity
    std::deque<float> ui_ms_;  // UI frame times, for the performance view
};

}  // namespace ase::viewer
