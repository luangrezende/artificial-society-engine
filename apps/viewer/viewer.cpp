#include "viewer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <numbers>
#include <ranges>

#include <nlohmann/json.hpp>

#include "texts_pt.hpp"
#include "ui.hpp"

namespace ase::viewer {

using namespace ui;

namespace {

constexpr float kBarH = 60;   // top bar
constexpr float kTop = 36;    // controls in the top bar
constexpr float kStrip = 26;  // a collapsed panel
constexpr float kGrip = 10;   // splitter, also the gap between panels
constexpr float kGap = 10;    // margin around the panels
constexpr float kNavH = 40;

constexpr std::array<const char*, static_cast<std::size_t>(Center::Count)> kCenterNames = {
    "Mundo", "População", "Genealogia", "Rede social", "Cognição", "Cultura", "Política", "Instituições", "Economia", "Tecnologia",
    "História", "Experimentos", "Performance", "Comparar"};

constexpr std::array<const char*, static_cast<std::size_t>(Layer::Count)> kLayerNames = {
    "Atividade", "Necessidades", "Humor", "Saúde", "Estresse", "Família (casa)", "Geração", "Grupo", "Patrimônio", "Habilidade",
    "Relação com a pessoa selecionada", "Mecanismo da última decisão", "Fase da vida"};

constexpr std::array<std::string_view, static_cast<std::size_t>(Center::Count)> kCenterIds = {
    "world", "population", "genealogy", "social", "cognition", "culture", "politics", "institutions", "economy", "technology",
    "history", "experiments", "performance", "compare"};
constexpr std::array<std::string_view, static_cast<std::size_t>(Tab::Count)> kTabIds = {
    "summary", "brain", "mind", "personality", "beliefs", "memory", "relations", "family", "goals", "knowledge", "economy", "decisions",
    "life", "technical"};

bool society_view(Center c) { return c != Center::World && c != Center::Population && c != Center::Compare; }

std::string env(const char* name) {
#ifdef _WIN32
    char* buf = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&buf, &len, name) == 0 && buf) {
        out = buf;
        std::free(buf);
    }
    return out;
#else
    const char* v = std::getenv(name);
    return v ? v : "";
#endif
}

std::filesystem::path prefs_file() {
    if (auto own = env("ASE_VIEWER_PREFS"); !own.empty()) return own;
#ifdef _WIN32
    const std::filesystem::path base = env("LOCALAPPDATA");
#else
    const std::filesystem::path base = env("HOME").empty() ? std::filesystem::path() : std::filesystem::path(env("HOME")) / ".local" / "share";
#endif
    return base.empty() ? std::filesystem::path("viewer.json") : base / "ArtificialSocietyEngine" / "viewer.json";
}

}  // namespace


PopulationWorker::PopulationWorker() : thread_([this] { run(); }) {}

PopulationWorker::~PopulationWorker() {
    {
        std::lock_guard lk(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    thread_.join();
}

void PopulationWorker::request(std::shared_ptr<const view::Census> census, const view::PopulationQuery& q) {
    {
        std::lock_guard lk(mu_);
        census_ = std::move(census);
        query_ = q;
        pending_ = true;
    }
    cv_.notify_all();
}

std::shared_ptr<const PopulationWorker::Result> PopulationWorker::result() const {
    std::lock_guard lk(mu_);
    return result_;
}

void PopulationWorker::run() {
    for (;;) {
        std::shared_ptr<const view::Census> census;
        view::PopulationQuery q;
        {
            std::unique_lock lk(mu_);
            cv_.wait(lk, [&] { return quit_ || pending_; });
            if (quit_) return;
            census = census_;
            q = query_;
            pending_ = false;
        }
        if (!census) continue;
        const auto t0 = std::chrono::steady_clock::now();
        auto r = std::make_shared<Result>();
        r->ids = view::query_population(*census, q);
        r->census = std::move(census);
        r->query = q;
        r->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::lock_guard lk(mu_);
        result_ = std::move(r);
    }
}


Viewer::Viewer(std::unique_ptr<Host> host, std::string notice, Fonts fonts, std::filesystem::path model_pack)
    : host_(std::move(host)), notice_(std::move(notice)), fonts_(fonts), diorama_(std::move(model_pack)) {
    diorama_.set_building_materials(Host::building_materials());
    using C = view::PersonColumn;
    for (const auto c : {C::Name, C::Id, C::Age, C::Vital, C::Activity, C::Health, C::Hunger, C::Thirst, C::Mood, C::Wealth, C::Ties,
                         C::Decisions, C::Cognition})
        prefs_.columns[static_cast<std::size_t>(c)] = true;
    prefs_.timeline_categories = kTimelineDefault;
    prefs_path_ = prefs_file();
    load_prefs();
    apply_theme();
    style_.names = prefs_.names;
    timeline_query_.categories = prefs_.timeline_categories;
    timeline_query_.limit = 150;
    epoch_ = host_->world_epoch();
}

Viewer::~Viewer() { save_prefs(); }

void Viewer::open(const OpenAt& at) {
    for (std::size_t i = 0; i < kCenterIds.size(); ++i)
        if (kCenterIds[i] == at.view) center_ = static_cast<Center>(i);
    for (std::size_t i = 0; i < kTabIds.size(); ++i)
        if (kTabIds[i] == at.tab) tab_ = static_cast<Tab>(i);
    marked_ = at.compare;
    if (at.timeline) prefs_.bottom_open = true;
    if (at.weather == "cloudy") diorama_.set_weather(Weather::Cloudy);
    else if (at.weather == "rain") diorama_.set_weather(Weather::Rain);
    else if (at.weather == "snow") diorama_.set_weather(Weather::Snow);
    else if (at.weather == "fog") diorama_.set_weather(Weather::Fog);
    zoom_pending_ = at.zoom;
    if (at.select >= 0) {
        select(at.select, false);
        locate_pending_ = center_ == Center::World;
    }
    refresh_marks();
}

void Viewer::load_prefs() {
    std::ifstream in(prefs_path_);
    if (!in) return;
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    auto get = [&](const char* k, auto& v) {
        if (const auto it = j.find(k); it != j.end()) {
            try {
                v = it->get<std::remove_reference_t<decltype(v)>>();
            } catch (const std::exception&) {
            }
        }
    };
    get("left_w", prefs_.left_w);
    get("right_w", prefs_.right_w);
    get("bottom_h", prefs_.bottom_h);
    get("left_open", prefs_.left_open);
    get("right_open", prefs_.right_open);
    get("dark", prefs_.dark);
    get("names", prefs_.names);
    get("follow", prefs_.follow);
    get("show_route", prefs_.show_route);
    get("density", prefs_.density);
    get("panorama", prefs_.panorama);
    get("layer", prefs_.layer);
    get("timeline_categories", prefs_.timeline_categories);
    get("favorites", prefs_.favorites);
    if (const auto it = j.find("columns"); it != j.end() && it->is_array()) {
        prefs_.columns.fill(false);
        for (const auto& c : *it)
            if (c.is_string())
                for (std::size_t i = 0; i < view::kPersonColumnCount; ++i)
                    if (view::kPersonColumnNames[i] == c.get<std::string>()) prefs_.columns[i] = true;
    }
    prefs_.layer = std::clamp(prefs_.layer, 0, static_cast<int>(Layer::Count) - 1);
}

void Viewer::save_prefs() const {
    nlohmann::json j = {{"left_w", prefs_.left_w},
                        {"right_w", prefs_.right_w},
                        {"bottom_h", prefs_.bottom_h},
                        {"left_open", prefs_.left_open},
                        {"right_open", prefs_.right_open},
                        {"dark", prefs_.dark},
                        {"names", style_.names},
                        {"follow", prefs_.follow},
                        {"show_route", prefs_.show_route},
                        {"density", prefs_.density},
                        {"panorama", prefs_.panorama},
                        {"layer", prefs_.layer},
                        {"timeline_categories", timeline_query_.categories},
                        {"favorites", prefs_.favorites}};
    auto cols = nlohmann::json::array();
    for (std::size_t i = 0; i < view::kPersonColumnCount; ++i)
        if (prefs_.columns[i]) cols.push_back(std::string(view::kPersonColumnNames[i]));
    j["columns"] = cols;
    const auto text = j.dump(2);
    if (text == saved_prefs_) return;
    std::error_code ec;
    std::filesystem::create_directories(prefs_path_.parent_path(), ec);
    std::ofstream out(prefs_path_);
    if (!out) return;
    out << text;
    saved_prefs_ = text;
}

void Viewer::apply_theme() { set_palette(prefs_.dark); }


void Viewer::select(std::int32_t agent, bool remember) {
    if (agent == selected_) return;
    if (remember && selected_ >= 0) {
        back_.push_back(selected_);
        if (back_.size() > 64) back_.erase(back_.begin());
        forward_.clear();
    }
    if (remember && agent >= 0) {
        prefs_.right_open = true;
        tab_ = Tab::Summary;
    }
    selected_ = agent;
    style_.selected = agent;
    scroll_to_selected_ = true;
    sync_watch();
}

void Viewer::locate(std::int32_t agent) {
    if (agent < 0) return;
    if (agent != selected_) select(agent);
    locate_pending_ = true;
    if (center_ != Center::World) center_ = Center::World;
    prefs_.right_wide = false;
}

void Viewer::refresh_marks() {
    style_.marked = marked_;
    for (const auto p : pinned_)
        if (std::ranges::find(style_.marked, p) == style_.marked.end()) style_.marked.push_back(p);
    sync_watch();
}

void Viewer::toggle_mark(std::int32_t agent) {
    if (agent < 0) return;
    if (const auto it = std::ranges::find(marked_, agent); it != marked_.end()) marked_.erase(it);
    else marked_.push_back(agent);
    refresh_marks();
}

void Viewer::toggle_pin(std::int32_t agent) {
    if (agent < 0) return;
    if (const auto it = std::ranges::find(pinned_, agent); it != pinned_.end()) pinned_.erase(it);
    else pinned_.push_back(agent);
    refresh_marks();
}

void Viewer::toggle_favorite(std::int32_t agent) {
    if (agent < 0) return;
    const auto id = static_cast<std::uint32_t>(agent);
    if (const auto it = std::ranges::find(prefs_.favorites, id); it != prefs_.favorites.end()) prefs_.favorites.erase(it);
    else prefs_.favorites.push_back(id);
}

bool Viewer::is_favorite(std::int32_t agent) const {
    return agent >= 0 && std::ranges::find(prefs_.favorites, static_cast<std::uint32_t>(agent)) != prefs_.favorites.end();
}

void Viewer::sync_watch() {
    std::vector<std::int32_t> ids;
    auto add = [&](std::int32_t id) {
        if (id >= 0 && std::ranges::find(ids, id) == ids.end()) ids.push_back(id);
    };
    add(selected_);
    for (const auto id : marked_) add(id);
    for (const auto id : pinned_) add(id);
    host_->watch_agents(std::move(ids));
}

const view::AgentDetail* Viewer::detail_of(std::int32_t id) const {
    if (!details_ || id < 0) return nullptr;
    for (const auto& d : *details_)
        if (static_cast<std::int32_t>(d.id) == id) return &d;
    return nullptr;
}

std::string Viewer::name(std::int32_t id) const {
    if (id < 0) return "alguém";
    if (census_ && static_cast<std::size_t>(id) < census_->rows.size()) return census_->name(static_cast<std::uint32_t>(id));
    if (frame_ && static_cast<std::size_t>(id) < frame_->agents.size()) return frame_->name(static_cast<std::uint32_t>(id));
    return std::format("#{}", id);
}

// A name that selects its person when clicked; right click offers the other person actions.
void Viewer::person_link(std::int32_t id, const std::string& label, std::uint32_t ink) {
    ImGui::PushID(id);
    ImGui::PushID(label.c_str());
    const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("link", ImVec2(std::max(ts.x, 1.0f), ts.y)) && id >= 0) select(id);
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, col(ink ? ink : (id >= 0 ? kAccentInk : kInk)), label.c_str());
    if (hov && id >= 0) {
        dl->AddLine(ImVec2(p.x, p.y + ts.y), ImVec2(p.x + ts.x, p.y + ts.y), col(kAccentInk));
        ImGui::SetTooltip("Abrir %s (#%d)\nBotão direito: mais ações", name(id).c_str(), id);
    }
    if (id >= 0 && ImGui::BeginPopupContextItem("person")) {
        if (ImGui::MenuItem("Inspecionar")) select(id);
        if (ImGui::MenuItem("Localizar no mapa")) locate(id);
        if (ImGui::MenuItem(std::ranges::find(marked_, id) != marked_.end() ? "Tirar da comparação" : "Comparar")) toggle_mark(id);
        if (ImGui::MenuItem(std::ranges::find(pinned_, id) != pinned_.end() ? "Desafixar" : "Fixar")) toggle_pin(id);
        if (ImGui::MenuItem(is_favorite(id) ? "Tirar dos favoritos" : "Favoritar")) toggle_favorite(id);
        ImGui::EndPopup();
    }
    ImGui::PopID();
    ImGui::PopID();
}

void Viewer::reset_after_restart() {
    rate_time_ = 0;
    selected_ = -1;
    style_.selected = -1;
    marked_.clear();
    pinned_.clear();
    style_.marked.clear();
    back_.clear();
    forward_.clear();
    census_.reset();
    requested_census_.reset();
    children_built_for_.reset();
    timeline_pages_.clear();
    timeline_query_.before_seq = UINT64_MAX;
    diorama_.fit();
    run_info_time_ = -1;
    epoch_ = host_->world_epoch();
    sync_watch();
}

void Viewer::refresh_run_info() {
    const double now = ImGui::GetTime();
    if (run_info_time_ >= 0 && now - run_info_time_ < 1.0) return;
    run_info_time_ = now;
    try {
        const auto j = nlohmann::json::parse(host_->config_json(true));
        run_.scenario = j.at("world").at("scenario").get<std::string>();
        run_.mode = j.at("cognition").at("mode").get<std::string>();
        run_.model = j.at("cognition").at("inference").at("model").get<std::string>();
        run_.seed = j.at("seed").get<std::uint64_t>();
    } catch (const std::exception&) {
    }
}

void Viewer::measure_rate(const view::Summary& s) {
    const double now = ImGui::GetTime();
    if (s.tick < rate_tick_) rate_time_ = 0;
    if (rate_time_ == 0) {
        rate_tick_ = s.tick;
        rate_time_ = now;
        measured_tps_ = 0;
    } else if (now - rate_time_ >= 1.0) {
        measured_tps_ = static_cast<double>(s.tick - rate_tick_) / (now - rate_time_);
        rate_tick_ = s.tick;
        rate_time_ = now;
    }
}

std::string Viewer::doing(const view::Frame& f, const view::Agent& a) const {
    if (!a.alive) return "Morreu";
    std::string s(pt::action(a.action));
    if (a.approaching) {
        const view::Building* target = nullptr;
        for (const auto& b : f.buildings)
            if (b.x == a.dest_x && b.y == a.dest_y) target = &b;
        if (target && static_cast<std::int32_t>(target->id) == a.home) s += ", voltando para casa";
        else if (target && target->kind == "house") s += ", a caminho de uma casa";
        else if (target && target->kind == "well") s += ", a caminho do poço";
        else if (target && target->kind == "storehouse") s += ", a caminho do armazém";
        else if (target && target->kind == "plaza") s += ", a caminho da praça";
        else s += std::format(", a caminho de ({}, {})", a.dest_x, a.dest_y);
    }
    if (a.thinking) s += ". Decidindo o próximo passo";
    return s;
}

// Which mechanisms actually choose actions in this world, from the running configuration.
std::string Viewer::cognition_chip(const view::Summary* s) const {
    const std::string mode = s ? s->cognition_mode : run_.mode;
    std::string out = mode == "pure_llm" ? "LLM" : mode == "hybrid" ? "Regras + LLM" : "Regras";
    if (s && s->brain_enabled) out += s->brain_learning ? " + rede neural (aprendendo)" : " + rede neural (congelada)";
    return out;
}


void Viewer::go_back() {
    if (back_.empty()) return;
    forward_.push_back(selected_);
    const auto id = back_.back();
    back_.pop_back();
    select(id, false);
}

void Viewer::go_forward() {
    if (forward_.empty()) return;
    back_.push_back(selected_);
    const auto id = forward_.back();
    forward_.pop_back();
    select(id, false);
}

void Viewer::shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) host_->running() ? host_->pause() : host_->play();
    if (ImGui::IsKeyPressed(ImGuiKey_Period) && !host_->running()) host_->step(1);
    if (io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_1, false)) prefs_.left_open = !prefs_.left_open;
        if (ImGui::IsKeyPressed(ImGuiKey_2, false)) prefs_.right_open = !prefs_.right_open;
        if (ImGui::IsKeyPressed(ImGuiKey_3, false)) prefs_.bottom_open = !prefs_.bottom_open;
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) prefs_.right_wide = !prefs_.right_wide;
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) focus_search_ = true;
        if (ImGui::IsKeyPressed(ImGuiKey_T, false)) {
            prefs_.dark = !prefs_.dark;
            apply_theme();
        }
        return;
    }
    if (io.KeyAlt) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) go_back();
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) go_forward();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) diorama_.rotate(io.KeyShift ? -1 : 1);
    if (ImGui::IsKeyPressed(ImGuiKey_F, false)) diorama_.fit();
    if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) diorama_.zoom_by(1.2f);
    if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) diorama_.zoom_by(1 / 1.2f);
    if (ImGui::IsKeyPressed(ImGuiKey_N, false)) style_.names = !style_.names;
    if (ImGui::IsKeyPressed(ImGuiKey_G, false)) prefs_.follow = !prefs_.follow;
    if (ImGui::IsKeyPressed(ImGuiKey_L, false)) locate(selected_);
    if (ImGui::IsKeyPressed(ImGuiKey_C, false)) toggle_mark(selected_);
    if (ImGui::IsKeyPressed(ImGuiKey_P, false)) toggle_pin(selected_);
    if (ImGui::IsKeyPressed(ImGuiKey_GraveAccent, false)) console_open_ = !console_open_;
    if (ImGui::IsKeyPressed(ImGuiKey_1, false)) prefs_.layer = static_cast<int>(Layer::Activity);
    if (ImGui::IsKeyPressed(ImGuiKey_2, false)) prefs_.layer = static_cast<int>(Layer::Needs);
    if (ImGui::IsKeyPressed(ImGuiKey_3, false)) prefs_.layer = static_cast<int>(Layer::Mood);
    if (ImGui::IsKeyPressed(ImGuiKey_4, false)) prefs_.layer = static_cast<int>(Layer::Health);
    if (ImGui::IsKeyPressed(ImGuiKey_5, false)) prefs_.layer = static_cast<int>(Layer::Relation);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (region_tool_) region_tool_ = false;
        else select(-1);
    }
}

// Draggable divider; `invert` grows the panel when dragged toward the start (right or bottom panels).
bool Viewer::splitter(const char* id, bool vertical, float& value, float min, float max, float length, bool invert) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size = vertical ? ImVec2(kGrip, length) : ImVec2(length, kGrip);
    ImGui::InvisibleButton(id, size);
    const bool active = ImGui::IsItemActive(), hov = ImGui::IsItemHovered();
    if (hov || active) ImGui::SetMouseCursor(vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
    if (active) {
        const float d = vertical ? ImGui::GetIO().MouseDelta.x : ImGui::GetIO().MouseDelta.y;
        value = std::clamp(value + (invert ? -d : d), min, std::max(min, max));
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + size.x * 0.5f, p.y + size.y * 0.5f);
    if (hov || active) {
        if (vertical) dl->AddLine(ImVec2(c.x, p.y), ImVec2(c.x, p.y + size.y), col(kAccent), 2);
        else dl->AddLine(ImVec2(p.x, c.y), ImVec2(p.x + size.x, c.y), col(kAccent), 2);
    }
    return active;
}


void Viewer::draw() {
    const ImGuiIO& io = ImGui::GetIO();
    ui_ms_.push_back(io.DeltaTime * 1000.0f);
    while (ui_ms_.size() > 240) ui_ms_.pop_front();
    if (auto e = host_->take_error(); !e.empty()) error_ = "A simulação parou: " + e;
    if (host_->world_epoch() != epoch_) reset_after_restart();
    refresh_run_info();
    frame_ = host_->frame();
    const auto summary = host_->summary();
    details_ = host_->agent_details();
    if (summary) measure_rate(*summary);
    if (frame_) {
        clock_day_ = frame_->day;
        clock_minute_ = frame_->minute_of_day;
        if (world_weather()) diorama_.set_weather(static_cast<Weather>(frame_->sky));
    }

    // Each feed is watched only while something on screen reads it.
    const bool data_layer = prefs_.layer >= static_cast<int>(Layer::Health);
    const bool need_census = prefs_.left_open || center_ == Center::Population || center_ == Center::Genealogy || data_layer ||
                             center_ == Center::Compare || (prefs_.right_open && tab_ == Tab::Family);
    host_->watch_census(need_census);
    host_->watch_society(society_view(center_) || (center_ == Center::World && prefs_.panorama));
    if (prefs_.bottom_open && !prefs_.right_wide) {
        view::TimelineQuery q = timeline_query_;
        q.text = timeline_search_;
        if (timeline_selected_only_) q.agent = selected_;
        host_->watch_timeline(q);
    } else {
        host_->watch_timeline(std::nullopt);
    }
    census_ = host_->census();
    if (const std::int32_t mind = prefs_.right_open && tab_ == Tab::Mind ? selected_ : -1; mind != mind_watch_) {
        host_->watch_agent(mind);
        mind_watch_ = mind;
    }
    refresh_query();
    shortcuts();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 5));
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    if (!frame_) {
        ImGui::SetCursorPos(ImVec2(24, 24));
        ImGui::TextUnformatted("Preparando o mundo");
        ImGui::End();
        ImGui::PopStyleVar(2);
        return;
    }
    const view::Frame& f = *frame_;
    top_bar(summary.get());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 5));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, vec(kPill));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, vec(kHover));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, vec(kHover));

    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
    const ImVec2 body(ImGui::GetCursorScreenPos().x + kGap, ImGui::GetCursorScreenPos().y);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float total_w = avail.x - 2 * kGap, total_h = avail.y - kGap;
    const float left = prefs_.left_open ? std::clamp(prefs_.left_w, 220.0f, std::max(220.0f, total_w * 0.4f)) : kStrip;
    const float right = prefs_.right_open ? std::clamp(prefs_.right_w, 320.0f, std::max(320.0f, total_w * 0.55f)) : kStrip;
    const bool wide = prefs_.right_open && prefs_.right_wide;

    ImGui::SetCursorScreenPos(body);
    if (prefs_.left_open) {
        population_panel(f, ImVec2(left, total_h));
        ImGui::SetCursorScreenPos(ImVec2(body.x + left, body.y));
        splitter("##split_left", true, prefs_.left_w, 220, total_w * 0.4f, total_h, false);
    } else {
        ImGui::BeginChild("left_strip", ImVec2(kStrip, total_h));
        if (icon_button("open_left", Icon::Panel, "Mostrar a população (Ctrl+1)", false, false, kStrip)) prefs_.left_open = true;
        ImGui::EndChild();
    }
    const float mid_x = body.x + left + (prefs_.left_open ? kGrip : 0);
    const float right_x = body.x + total_w - right - (prefs_.right_open ? kGrip : 0);
    const float mid_w = std::max(0.0f, right_x - mid_x);

    if (!wide && mid_w > 40) {
        ImGui::SetCursorScreenPos(ImVec2(mid_x, body.y));
        ImGui::BeginChild("middle", ImVec2(mid_w, total_h), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        nav_bar();
        const float bottom = prefs_.bottom_open ? std::clamp(prefs_.bottom_h, 110.0f, std::max(110.0f, total_h * 0.6f)) : kStrip;
        const float center_h = std::max(60.0f, ImGui::GetContentRegionAvail().y - bottom - (prefs_.bottom_open ? kGrip : 0));
        center(f, summary.get(), ImVec2(mid_w, center_h));
        if (prefs_.bottom_open) {
            splitter("##split_bottom", false, prefs_.bottom_h, 110, total_h * 0.6f, mid_w, true);
            timeline_panel(f, ImVec2(mid_w, bottom));
        } else {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (icon_button("open_bottom", Icon::ChevronUp, "Mostrar a linha do tempo (Ctrl+3)", false, false, kStrip)) prefs_.bottom_open = true;
            ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + kStrip + 6, p.y + 4), col(kMuted), "Linha do tempo");
        }
        ImGui::EndChild();
    }

    if (prefs_.right_open) {
        const float x = wide ? mid_x : right_x;
        ImGui::SetCursorScreenPos(ImVec2(x, body.y));
        if (!wide) splitter("##split_right", true, prefs_.right_w, 320, total_w * 0.55f, total_h, true);
        ImGui::SetCursorScreenPos(ImVec2(x + (wide ? 0 : kGrip), body.y));
        inspector(f, summary.get(), ImVec2(wide ? body.x + total_w - mid_x : right, total_h));
    } else {
        ImGui::SetCursorScreenPos(ImVec2(body.x + total_w - kStrip, body.y));
        ImGui::BeginChild("right_strip", ImVec2(kStrip, total_h));
        if (icon_button("open_right", Icon::Panel, "Mostrar o inspetor (Ctrl+2)", false, false, kStrip)) prefs_.right_open = true;
        ImGui::EndChild();
    }

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
    if (console_open_) {
        const float w = std::min(900.0f, total_w - 80), h = std::min(300.0f, total_h * 0.45f);
        console(ImVec2(body.x + (total_w - w) * 0.5f, body.y + total_h - h - 12), ImVec2(w, h));
    }
    settings_drawer();
    ImGui::End();
    ImGui::PopStyleVar(2);

    const double now = ImGui::GetTime();
    if (now - prefs_saved_at_ > 5.0) {
        prefs_saved_at_ = now;
        save_prefs();
    }
}

void Viewer::transport(float& x, float y) {
    Row r{x, y, kTop};
    const bool running = host_->running();
    ImGui::SetCursorScreenPos(r.next(kTop, kTop, 8));
    if (icon_button("play", running ? Icon::Pause : Icon::Play, running ? "Pausar (Espaço)" : "Executar (Espaço)", true, false, kTop))
        running ? host_->pause() : host_->play();
    struct Step {
        const char* label;
        int ticks;
        const char* tip;
    };
    static constexpr Step kSteps[] = {{"10 min", 1, "Avançar um tick, 10 minutos (.)"},
                                      {"1 h", 6, "Avançar 1 hora"},
                                      {"1 dia", 144, "Avançar 1 dia"},
                                      {"7 dias", 1008, "Avançar 7 dias"}};
    // Steps are actions, not a choice: one track like the speed control, no item stays selected.
    const char* lead = "Avançar";
    const ImVec2 ls = measure(nullptr, kSmall, lead);
    const float ih = kTop - 6, pad = 24;
    float track = 9 + ls.x + 8 + 3;
    for (const Step& st : kSteps) track += ImGui::CalcTextSize(st.label).x + pad + 2;
    track -= 2;
    const ImVec2 p = r.next(track, kTop, 10);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + track, p.y + kTop), col(kHover), 12);
    text_at(ImVec2(p.x + 9, std::floor(p.y + (kTop - ls.y) * 0.5f)), nullptr, kSmall, kMuted, lead);
    float bx = p.x + 9 + ls.x + 8;
    for (const Step& st : kSteps) {
        const ImVec2 ts = ImGui::CalcTextSize(st.label);
        const float w = ts.x + pad;
        const ImVec2 a(bx, p.y + 3), b(bx + w, p.y + 3 + ih);
        ImGui::SetCursorScreenPos(a);
        ImGui::BeginDisabled(running);
        if (ImGui::InvisibleButton(st.label, ImVec2(w, ih))) host_->step(static_cast<std::uint64_t>(st.ticks));
        ImGui::EndDisabled();
        if (!running) {
            if (ImGui::IsItemActive()) dl->AddRectFilled(a, b, col(kSurface), 9);
            else if (ImGui::IsItemHovered()) dl->AddRectFilled(a, b, col(kBorder), 9);
            if (nav_focused()) focus_ring(dl, a, b, 9);
        }
        dl->AddText(ImVec2(std::floor(bx + (w - ts.x) * 0.5f), std::floor(a.y + (ih - ts.y) * 0.5f)), col(running ? kMuted : kSoft), st.label);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", running ? "Pause para avançar passo a passo" : st.tip);
        bx += w + 2;
    }
    const std::uint32_t pill = kPill, hover = kHover;
    const std::vector<std::string> speeds = {"10 min/s", "1 h/s", "6 h/s", "Máx"};
    int sel = -1;
    const double tps = host_->speed();
    for (int i = 0; i < 4; ++i)
        if (std::abs(kSpeeds[i] - tps) < 1e-6) sel = i;
    kPill = hover;
    kHover = kBorder;
    ImGui::SetCursorScreenPos(r.next(segmented_width(speeds), kTop, 0));
    if (segmented("speed", speeds, sel, kTop)) host_->set_speed(kSpeeds[sel]);
    kPill = pill;
    kHover = hover;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Velocidade do relógio. Em Máx o mundo roda o mais rápido possível; a tela não segura a simulação.");
    x = r.x;
}

void Viewer::top_bar(const view::Summary* s) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kCanvas));
    ImGui::BeginChild("top", ImVec2(0, kBarH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 wp = ImGui::GetWindowPos();
    const float width = ImGui::GetWindowWidth();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Row r{wp.x + 18, wp.y + (kBarH - kTop) * 0.5f, kTop};

    if (width >= 1580) {
    const std::string title = "Sociedade Artificial", sub = std::format("{}, semente {}", pt::option(run_.scenario), run_.seed);
    const ImVec2 ts = measure(fonts_.semibold, 0, title), ss = measure(nullptr, kSmall, sub);
    const ImVec2 brand = r.next(std::max(ts.x, ss.x), ts.y + ss.y, 18);
    text_at(brand, fonts_.semibold, 0, kInk, title);
    text_at(ImVec2(brand.x, brand.y + ts.y), nullptr, kSmall, kMuted, sub);
    if (ImGui::IsMouseHoveringRect(brand, ImVec2(brand.x + std::max(ts.x, ss.x), brand.y + ts.y + ss.y)))
        ImGui::SetTooltip("Universo atual. Troque cenário e semente em Configurações, Mundo novo.");
    }

    transport(r.x, r.y);
    r.x += 8;

    const std::string time = std::format("Dia {} · {:02}:{:02}", clock_day_, clock_minute_ / 60, clock_minute_ % 60);
    std::string scale;
    if (s) scale = std::abs(s->days_per_year - 1.0f) < 1e-4f ? std::string("1 dia = 1 ano de vida") : std::format("{} dias = 1 ano de vida", dec(s->days_per_year, 1));
    const ImVec2 tsz = measure(fonts_.semibold, 0, time), csz = measure(nullptr, kSmall, scale);
    const ImVec2 clock = r.next(std::max(tsz.x, csz.x), tsz.y + csz.y, 16);
    text_at(clock, fonts_.semibold, 0, kInk, time);
    text_at(ImVec2(clock.x, clock.y + tsz.y), nullptr, kSmall, kMuted, scale);
    if (ImGui::IsMouseHoveringRect(clock, ImVec2(clock.x + std::max(tsz.x, csz.x), clock.y + tsz.y + csz.y)))
        ImGui::SetTooltip("Tempo simulado: cada tick vale 10 minutos. A idade avança pelo calendário de vida da configuração\n"
                          "(life.days_per_year); com 1 dia por ano, envelhecer e morrer de velhice leva poucos dias simulados.");

    if (s) {
        const std::string pop = std::format("{} vivos", thousands(static_cast<std::int64_t>(s->alive)));
        const std::string dead = std::format("{} · {}", plural(static_cast<int>(s->deaths), "morte", "mortes"),
                                             plural(static_cast<int>(s->births), "nascimento", "nascimentos"));
        const ImVec2 ps = measure(fonts_.semibold, 0, pop), ds = measure(nullptr, kSmall, dead);
        const ImVec2 at = r.next(std::max(ps.x, ds.x), ps.y + ds.y, 16);
        text_at(at, fonts_.semibold, 0, kInk, pop);
        text_at(ImVec2(at.x, at.y + ps.y), nullptr, kSmall, kMuted, dead);
    }

    const std::string chip_text = cognition_chip(s);
    const ImVec2 cs = measure(nullptr, kSmall, chip_text);
    const ImVec2 cp = r.next(cs.x + 18, 26, 10);
    dl->AddRectFilled(cp, ImVec2(cp.x + cs.x + 18, cp.y + 26), col(kChipBg), 6);
    text_at(ImVec2(cp.x + 9, std::floor(cp.y + (26 - cs.y) * 0.5f)), nullptr, kSmall, kChipInk, chip_text);
    if (ImGui::IsMouseHoveringRect(cp, ImVec2(cp.x + cs.x + 18, cp.y + 26))) {
        std::string tip = "Mecanismos que escolhem ações neste mundo, pela configuração em uso:\n";
        tip += "- Regras (utilidade): sempre presentes como instintos.\n";
        if (s && (s->cognition_mode == "hybrid" || s->cognition_mode == "pure_llm")) tip += "- LLM compartilhado: " + s->model + "\n";
        else tip += "- LLM: desligado neste modo.\n";
        if (s && s->brain_enabled)
            tip += std::format("- Rede neural individual: {} parâmetros por pessoa, {}.\n", thousands(static_cast<std::int64_t>(s->brain_params)),
                               s->brain_learning ? "aprendendo" : "pesos congelados");
        else tip += "- Rede neural individual: desligada (brain.enabled).\n";
        ImGui::SetTooltip("%s", tip.c_str());
    }

    const bool running = host_->running();
    const std::string status = !error_.empty() ? std::string("Parada por erro")
                               : running       ? std::format("Rodando · {} ticks/s", dec(measured_tps_, 1))
                                               : std::string("Pausada");
    const std::uint32_t status_ink = !error_.empty() ? kError : running ? kOk : kMuted;
    const ImVec2 sts = measure(nullptr, kSmall, status);
    const ImVec2 sp = r.next(sts.x + 14, sts.y, 10);
    dl->AddCircleFilled(ImVec2(sp.x + 4, sp.y + sts.y * 0.5f), 4, col(status_ink));
    text_at(ImVec2(sp.x + 14, sp.y), nullptr, kSmall, status_ink, status);

    const float right = wp.x + width - 12;
    Row rr{std::max(r.x + 8, right - (4 * kTop + 3 * 4)), r.y, kTop};
    ImGui::SetCursorScreenPos(rr.next(kTop, kTop, 4));
    if (icon_button("save", Icon::Save, "Salvar o mundo (snapshot)", false, false, kTop)) {
        const auto out = host_->execute("save");
        status_ = out.starts_with("error") ? "Não salvou: " + out : "Mundo salvo: " + out;
        status_until_ = ImGui::GetTime() + 5;
    }
    if (!status_.empty() && ImGui::GetTime() < status_until_) {
        const ImVec2 a = ImGui::GetItemRectMin();
        const ImVec2 m = measure(nullptr, kSmall, status_);
        dl->AddRectFilled(ImVec2(a.x - m.x - 24, a.y + 4), ImVec2(a.x - 6, a.y + kTop - 4), col(kAccentBg), 4);
        dl->AddText(ImVec2(a.x - m.x - 15, a.y + (kTop - m.y) * 0.5f), col(kAccentInk), status_.c_str());
    }
    ImGui::SetCursorScreenPos(rr.next(kTop, kTop, 4));
    if (icon_button("theme", Icon::Theme, prefs_.dark ? "Tema claro (Ctrl+T)" : "Tema escuro (Ctrl+T)", false, false, kTop)) {
        prefs_.dark = !prefs_.dark;
        apply_theme();
    }
    ImGui::SetCursorScreenPos(rr.next(kTop, kTop, 4));
    if (icon_button("console", Icon::Console, "Console do REPL (`)", false, console_open_, kTop)) console_open_ = !console_open_;
    ImGui::SetCursorScreenPos(rr.next(kTop, kTop, 0));
    if (icon_button("settings", Icon::Gear, "Configurações", false, false, kTop)) settings_open_ = true;

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void Viewer::nav_bar() {
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::BeginChild("nav", ImVec2(w, kNavH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::SetCursorPos(ImVec2(4, 2));
    auto label_of = [&](int i) {
        std::string label = kCenterNames[static_cast<std::size_t>(i)];
        if (static_cast<Center>(i) == Center::Compare) label += std::format(" ({})", marked_.size());
        return label;
    };
    const float more_w = ImGui::CalcTextSize("Mais").x + 40;
    float x = 4;
    int shown = 0;
    for (; shown < static_cast<int>(Center::Count); ++shown) {
        const float tw = ImGui::CalcTextSize(label_of(shown).c_str()).x + 18;
        const bool last = shown + 1 == static_cast<int>(Center::Count);
        if (x + tw > w - (last ? 0 : more_w)) break;
        const std::string id = label_of(shown) + "##nav" + std::to_string(shown);
        if (nav_tab(id.c_str(), center_ == static_cast<Center>(shown))) center_ = static_cast<Center>(shown);
        ImGui::SameLine(0, 0);
        x += tw;
    }
    if (shown < static_cast<int>(Center::Count)) {
        const bool hidden_active = static_cast<int>(center_) >= shown;
        const std::string more = (hidden_active ? std::string(kCenterNames[static_cast<std::size_t>(center_)]) : std::string("Mais…")) + "##more";
        if (nav_tab(more.c_str(), hidden_active)) ImGui::OpenPopup("more_views");
        if (ImGui::BeginPopup("more_views")) {
            for (int i = shown; i < static_cast<int>(Center::Count); ++i)
                if (ImGui::Selectable(label_of(i).c_str(), center_ == static_cast<Center>(i))) center_ = static_cast<Center>(i);
            ImGui::EndPopup();
        }
    }
    ImGui::EndChild();
}

void Viewer::center(const view::Frame& f, const view::Summary* s, ImVec2 size) {
    if (center_ == Center::World) {
        stage(f, size);
        return;
    }
    if (center_ == Center::Population) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
        ImGui::BeginChild("center_pop", size, ImGuiChildFlags_AlwaysUseWindowPadding);
        population_table();
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));
    ImGui::BeginChild("center_view", size, ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (center_) {
        case Center::Genealogy: view_genealogy(s); break;
        case Center::Social: view_social(s); break;
        case Center::Cognition: view_cognition(s); break;
        case Center::Culture: view_culture(); break;
        case Center::Politics: view_politics(); break;
        case Center::Institutions: view_institutions(); break;
        case Center::Economy: view_economy(s); break;
        case Center::Technology: view_technology(); break;
        case Center::History: view_history(); break;
        case Center::Experiments: view_experiments(s); break;
        case Center::Performance: view_performance(s); break;
        case Center::Compare: view_compare(); break;
        default: break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}


void Viewer::update_layer(const view::Frame& f) {
    const auto layer = static_cast<Layer>(prefs_.layer);
    const auto result = worker_.result();
    const bool filtering = !(query_.filter == view::PopulationFilter{}) && result && result->census == census_ && result->query == query_;
    if (!filtering && layer <= Layer::Mood) {
        style_.agents = static_cast<AgentColor>(prefs_.layer);
        style_.layer.clear();
        return;
    }
    style_.agents = AgentColor::Layer;
    style_.layer.assign(f.agents.size(), 0xB7BDB9);
    std::vector<std::uint8_t> match;
    if (filtering) {
        match.assign(f.agents.size(), 0);
        for (const auto id : result->ids)
            if (id < match.size()) match[id] = 1;
    }
    const auto* rows = census_ ? &census_->rows : nullptr;
    const auto* focus = detail_of(selected_);
    for (std::size_t i = 0; i < f.agents.size(); ++i) {
        const auto& a = f.agents[i];
        const view::PersonRow* r = rows && i < rows->size() ? &(*rows)[i] : nullptr;
        std::uint32_t c = 0xB7BDB9;
        switch (layer) {
            case Layer::Activity: c = activity_rgb(a.action); break;
            case Layer::Needs: c = mix_rgb(0x5FBF7A, 0xE8743B, std::max({a.hunger, a.thirst, a.fatigue, a.loneliness, a.safety}) / 70.0f); break;
            case Layer::Mood: c = mix_rgb(0xE8743B, 0x4FA3E0, (a.happiness - 0.5f) * 2.0f); break;
            case Layer::Health: c = mix_rgb(0xD9534F, 0x5FBF7A, a.health / 100.0f); break;
            case Layer::Stress: c = mix_rgb(0x5FBF7A, 0xD9534F, a.stress); break;
            case Layer::Household: c = a.home >= 0 ? key_rgb(static_cast<std::uint32_t>(a.home)) : 0xB7BDB9; break;
            case Layer::Generation: c = r ? key_rgb(r->generation + 3u) : 0xB7BDB9; break;
            case Layer::Group: c = r && r->group >= 0 ? key_rgb(static_cast<std::uint32_t>(r->group) + 7u) : 0xC7CCC9; break;
            case Layer::Wealth: c = r ? mix_rgb(0xEDE6D3, 0x8C6A12, std::min(1.0f, static_cast<float>(r->wealth) / 30.0f)) : 0xB7BDB9; break;
            case Layer::Skill: c = r ? mix_rgb(0xE6ECE8, 0x1F6FEB, static_cast<float>(r->best_skill) / 100.0f) : 0xB7BDB9; break;
            case Layer::Relation: {
                c = 0xC7CCC9 | kFaded;
                if (static_cast<std::int32_t>(i) == selected_) {
                    c = 0x1F6FEB;
                } else if (focus) {
                    for (const auto& t : focus->ties)
                        if (t.other == static_cast<std::int32_t>(i))
                            c = t.affinity >= 0.35f ? 0x2F8A57 : t.affinity <= -0.25f ? 0xC0392B : t.affinity < 0 ? 0xE8A33B : 0x9DBFA9;
                    for (const auto& k : focus->family)
                        if (k.id == i) c = 0x6E8FEA;
                }
                break;
            }
            case Layer::Cognition:
                c = r && r->last_source < view::kSourceNames.size() ? source_rgb(view::kSourceNames[r->last_source]) : 0xD5DAD7;
                break;
            case Layer::Age: {
                static constexpr std::uint32_t k[] = {0xF2A7C3, 0xF2C94C, 0x59A14F, 0x8B6BE0};
                c = r ? k[std::min<std::size_t>(r->stage, 3)] : 0xB7BDB9;
                break;
            }
            case Layer::Count: break;
        }
        if (filtering && !match[i]) c |= kFaded;
        style_.layer[i] = c;
    }
}

void Viewer::stage(const view::Frame& f, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kStage));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("stage", size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 area = ImGui::GetContentRegionAvail();

    update_layer(f);
    style_.region_tool = region_tool_;
    const double tps = host_->speed();
    diorama_.draw(f, style_, area, tps > 0 ? 1.0 / tps : 0.05);
    if (zoom_pending_ > 0) {
        diorama_.zoom_to(zoom_pending_);
        zoom_pending_ = 0;
    }

    if (selected_ >= 0 && static_cast<std::size_t>(selected_) < f.agents.size()) {
        const auto& a = f.agents[static_cast<std::size_t>(selected_)];
        if (locate_pending_) {
            diorama_.look_at(a.x, a.y, true);
            locate_pending_ = false;
        } else if (prefs_.follow && a.alive) {
            diorama_.look_at(a.x, a.y);
        }
    }

    int tx = 0, ty = 0;
    const bool on_tile = diorama_.hovered_tile(tx, ty);
    if (region_tool_) {
        if (on_tile && !region_dragging_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            region_dragging_ = true;
            region_x0_ = region_x1_ = tx;
            region_y0_ = region_y1_ = ty;
        }
        if (region_dragging_ && on_tile) {
            region_x1_ = tx;
            region_y1_ = ty;
        }
        if (region_dragging_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            region_dragging_ = false;
            region_tool_ = false;
            query_.filter.region = true;
            query_.filter.x0 = static_cast<std::int16_t>(std::min(region_x0_, region_x1_));
            query_.filter.x1 = static_cast<std::int16_t>(std::max(region_x0_, region_x1_));
            query_.filter.y0 = static_cast<std::int16_t>(std::min(region_y0_, region_y1_));
            query_.filter.y1 = static_cast<std::int16_t>(std::max(region_y0_, region_y1_));
            prefs_.left_open = true;
        }
    } else if (diorama_.clicked()) {
        select(diorama_.hovered_agent());
    }
    if (const auto h = diorama_.hovered_agent(); h >= 0 && static_cast<std::size_t>(h) < f.agents.size() && !region_dragging_) {
        const auto& a = f.agents[static_cast<std::size_t>(h)];
        ImGui::SetTooltip("%s (#%u), %.0f anos\n%s\nSaúde %.0f · fome %.0f · sede %.0f · cansaço %.0f", f.name(a.id).c_str(), a.id, a.age,
                          doing(f, a).c_str(), a.health, a.hunger, a.thirst, a.fatigue);
    } else if (on_tile && !region_dragging_) {
        const auto b = std::ranges::find_if(f.buildings, [&](const view::Building& x) { return x.x == tx && x.y == ty; });
        if (b != f.buildings.end()) {
            const std::string what = pt::place(b->kind, {});
            if (b->complete) {
                const auto town = host_->society();
                const view::EstablishmentInfo* e = nullptr;
                const view::HomeInfo* home = nullptr;
                if (town) {
                    for (const auto& x : town->town.establishments)
                        if (x.building == b->id) e = &x;
                    for (const auto& x : town->town.homes)
                        if (x.building == b->id) home = &x;
                }
                if (home) {
                    ImGui::SetTooltip("%s", pt::home_tooltip(what, home->owner, home->residents, home->capacity, home->flats, home->flats_let, home->rent).c_str());
                } else if (e) {
                    if (e->commerce) {
                        std::string prices, shelf;
                        for (std::size_t g = 0; g < e->prices.size(); ++g) {
                            if (e->prices[g] <= 0 && e->target[g] <= 0) continue;
                            if (e->prices[g] > 0) prices += std::format("{}{} {}", prices.empty() ? "" : " · ", pt::good_name(g), pt::money(e->prices[g]));
                            shelf += std::format("{}{} {}", shelf.empty() ? "" : " · ", pt::good_name(g), e->shelf[g]);
                        }
                        ImGui::SetTooltip("%s", pt::commerce_tooltip(what, e->open, e->owner, e->workers, prices, shelf, e->served_yesterday, e->serves).c_str());
                    } else {
                        const std::size_t made = e->kind == "sawmill" ? 0 : e->kind == "quarry" ? 1 : 2;
                        const std::string held = std::format("{} de {}", e->stock, pt::material_name(made));
                        ImGui::SetTooltip("%s%s\nDono: %s\nTrabalhadores: %d\nEstoque: %s", what.c_str(), e->open ? "" : " (fechada)",
                                          e->owner.empty() ? "ninguém" : e->owner.c_str(), e->workers, held.c_str());
                    }
                } else {
                    ImGui::SetTooltip("%s", what.c_str());
                }
            }
            else ImGui::SetTooltip("%s em obra, %.0f%%", what.c_str(), std::clamp(b->progress, 0.0f, 1.0f) * 100.0f);
        }
    }

    map_overlays(f, origin, area);
    if (prefs_.density) density_overlay(f, origin, area);

    auto banner = [&](std::string& owner, std::uint32_t bg, std::uint32_t ink, float y) {
        ImGui::SetCursorScreenPos(ImVec2(origin.x + 12, origin.y + y));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(bg));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));
        ImGui::BeginChild(&owner == &notice_ ? "notice" : "error", ImVec2(std::min(area.x - 24, 680.0f), 0),
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        const float w = ImGui::GetWindowWidth();
        ImGui::PushTextWrapPos(w - 48);
        wrapped_col(ink, owner);
        ImGui::PopTextWrapPos();
        const ImVec2 wp = ImGui::GetWindowPos();
        ImGui::SetCursorScreenPos(ImVec2(wp.x + w - 34, wp.y + 4));
        if (icon_button("dismiss", Icon::Close, "Fechar", false, false, 28)) owner.clear();
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        return ImGui::GetItemRectSize().y;
    };
    float banner_y = 12;
    if (!notice_.empty()) banner_y += banner(notice_, kWarnBg, kWarnInk, banner_y) + 6;
    if (!error_.empty()) banner(error_, kErrorBg, kError, banner_y);
    if (!diorama_.fallback_reason().empty())
        ImGui::GetWindowDrawList()->AddText(ImVec2(origin.x + area.x - 300, origin.y + area.y - 22), col(kMuted), "Mapa plano: o 3D não abriu nesta máquina");
    else if (world_weather() || diorama_.weather() != Weather::Clear) {
        const std::string label = world_weather() ? weather_line() : "Clima: prévia visual. A simulação não tem clima.";
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        const ImVec2 at(origin.x + 14, origin.y + area.y - ts.y - 22);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 8, at.y - 5), ImVec2(at.x + ts.x + 8, at.y + ts.y + 5), col(kSurface, 0.92f), 8);
        ImGui::GetWindowDrawList()->AddText(at, col(kSoft), label.c_str());
    }

    map_toolbar(origin, area);
    if (prefs_.panorama) panorama_panel(origin, area, 34 + 6 + 18);
    round_corners(origin, area, 12);
    ImGui::EndChild();
}

// The 3D map is a square texture: paint the canvas over its corners so it reads as a rounded panel like the others.
void Viewer::round_corners(ImVec2 o, ImVec2 size, float r) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 e(o.x + size.x, o.y + size.y);
    dl->PushClipRect(o, e, false);
    const ImU32 c = col(kCanvas);
    const ImVec2 corners[] = {o, ImVec2(e.x, o.y), e, ImVec2(o.x, e.y)};
    const ImVec2 centers[] = {ImVec2(o.x + r, o.y + r), ImVec2(e.x - r, o.y + r), ImVec2(e.x - r, e.y - r), ImVec2(o.x + r, e.y - r)};
    for (int i = 0; i < 4; ++i) {
        const float a0 = std::numbers::pi_v<float> * (1.0f + 0.5f * static_cast<float>(i));
        dl->PathLineTo(corners[i]);
        dl->PathArcTo(centers[i], r, a0, a0 + std::numbers::pi_v<float> * 0.5f, 10);
        dl->PathFillConcave(c);
    }
    dl->PopClipRect();
}

void Viewer::map_overlays(const view::Frame& f, ImVec2 origin, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
    if (region_dragging_ || query_.filter.region) {
        const int x0 = region_dragging_ ? std::min(region_x0_, region_x1_) : query_.filter.x0;
        const int x1 = region_dragging_ ? std::max(region_x0_, region_x1_) : query_.filter.x1;
        const int y0 = region_dragging_ ? std::min(region_y0_, region_y1_) : query_.filter.y0;
        const int y1 = region_dragging_ ? std::max(region_y0_, region_y1_) : query_.filter.y1;
        ImVec2 a, b, c, d;
        if (diorama_.project(static_cast<float>(x0) - 0.5f, static_cast<float>(y0) - 0.5f, a) &&
            diorama_.project(static_cast<float>(x1) + 0.5f, static_cast<float>(y0) - 0.5f, b) &&
            diorama_.project(static_cast<float>(x1) + 0.5f, static_cast<float>(y1) + 0.5f, c) &&
            diorama_.project(static_cast<float>(x0) - 0.5f, static_cast<float>(y1) + 0.5f, d)) {
            dl->AddQuadFilled(a, b, c, d, col(kAccent, 0.12f));
            dl->AddQuad(a, b, c, d, col(kAccent), 2);
        }
    }
    const auto* d = detail_of(selected_);
    if (d && d->alive && selected_ >= 0 && static_cast<std::size_t>(selected_) < f.agents.size()) {
        const auto& a = f.agents[static_cast<std::size_t>(selected_)];
        ImVec2 p;
        if (prefs_.show_route && !d->path.empty()) {
            std::vector<ImVec2> pts;
            if (diorama_.project(a.x, a.y, p)) pts.push_back(p);
            for (const auto& s : d->path)
                if (diorama_.project(s.x, s.y, p)) pts.push_back(p);
            if (pts.size() >= 2) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), col(kAccent, 0.85f), 0, 2.5f);
        }
        if (prefs_.show_route && d->approaching && diorama_.project(d->dest_x, d->dest_y, p)) {
            dl->AddCircle(p, 9, col(kAccent), 0, 2.5f);
            dl->AddCircleFilled(p, 3, col(kAccent));
        }
        if (prefs_.show_route && d->home >= 0 && diorama_.project(d->home_x, d->home_y, p)) {
            const ImVec2 pts[] = {ImVec2(p.x, p.y - 22), ImVec2(p.x + 9, p.y - 14), ImVec2(p.x + 6, p.y - 14), ImVec2(p.x + 6, p.y - 6),
                                  ImVec2(p.x - 6, p.y - 6), ImVec2(p.x - 6, p.y - 14), ImVec2(p.x - 9, p.y - 14)};
            dl->AddConcavePolyFilled(pts, 7, col(kSurface, 0.95f));
            dl->AddPolyline(pts, 7, col(kAccentInk), ImDrawFlags_Closed, 1.8f);
            if (ImGui::IsMouseHoveringRect(ImVec2(p.x - 10, p.y - 24), ImVec2(p.x + 10, p.y - 4)))
                ImGui::SetTooltip("Casa de %s (prédio %d)", d->name.c_str(), d->home);
        }
    }
    dl->PopClipRect();
}

void Viewer::density_overlay(const view::Frame& f, ImVec2 origin, ImVec2 size) {
    if (f.width <= 0) return;
    constexpr int kCell = 6;
    const int cw = (f.width + kCell - 1) / kCell, ch = (f.height + kCell - 1) / kCell;
    std::vector<std::uint32_t> n(static_cast<std::size_t>(cw * ch), 0);
    std::uint32_t mx = 1;
    for (const auto& a : f.agents)
        if (a.alive) mx = std::max(mx, ++n[static_cast<std::size_t>((a.y / kCell) * cw + a.x / kCell)]);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
    for (int cy = 0; cy < ch; ++cy)
        for (int cx = 0; cx < cw; ++cx) {
            const auto v = n[static_cast<std::size_t>(cy * cw + cx)];
            if (!v) continue;
            const float x0 = static_cast<float>(cx * kCell) - 0.5f, y0 = static_cast<float>(cy * kCell) - 0.5f;
            const float x1 = x0 + kCell, y1 = y0 + kCell;
            ImVec2 a, b, c, d;
            if (diorama_.project(x0, y0, a) && diorama_.project(x1, y0, b) && diorama_.project(x1, y1, c) && diorama_.project(x0, y1, d))
                dl->AddQuadFilled(a, b, c, d, col(0xD9534F, 0.08f + 0.45f * static_cast<float>(v) / static_cast<float>(mx)));
        }
    dl->PopClipRect();
}

std::string Viewer::weather_line() const {
    if (!world_weather()) return {};
    return std::format("{} · {} · {} °C", pt::season(static_cast<std::size_t>(frame_->season)),
                       pt::sky(static_cast<std::size_t>(frame_->sky)), ui::dec(frame_->temperature_c, 0));
}

void Viewer::map_toolbar(ImVec2 origin, ImVec2 size) {
    constexpr float b = 34;
    constexpr int n = 13;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + size.x - b - 18, origin.y + 12));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface, 0.96f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(3, 3));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 1));
    ImGui::BeginChild("maptools", ImVec2(b + 6, (b + 1) * static_cast<float>(n) + 6), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    if (icon_button("zin", Icon::Plus, "Aproximar (+ ou roda do mouse)", false, false, b)) diorama_.zoom_by(1.2f);
    if (icon_button("zout", Icon::Minus, "Afastar (-)", false, false, b)) diorama_.zoom_by(1 / 1.2f);
    if (icon_button("rot", Icon::Rotate, "Girar a vista (R; Shift+R volta)", false, false, b)) diorama_.rotate(1);
    if (icon_button("fit", Icon::Fit, "Enquadrar o mapa (F)", false, false, b)) diorama_.fit();
    if (icon_button("names", Icon::Names, "Mostrar nomes (N)", false, style_.names, b)) style_.names = !style_.names;
    if (icon_button("locate", Icon::Pin, selected_ >= 0 ? "Centralizar na pessoa selecionada (L)" : "Selecione alguém para localizar", false,
                    false, b))
        locate(selected_);
    if (icon_button("follow", Icon::Target, "Seguir a pessoa selecionada com a câmera (G)", false, prefs_.follow, b)) prefs_.follow = !prefs_.follow;
    if (icon_button("route", Icon::Forward, "Caminho, destino e casa da pessoa selecionada", false, prefs_.show_route, b))
        prefs_.show_route = !prefs_.show_route;
    if (icon_button("region", Icon::Region, "Selecionar região: arraste no mapa para filtrar a população ali (Esc cancela)", false,
                    region_tool_, b))
        region_tool_ = !region_tool_;
    if (icon_button("density", Icon::Grid, "Densidade de população por área", false, prefs_.density, b)) prefs_.density = !prefs_.density;
    const bool colored = prefs_.layer != static_cast<int>(Layer::Activity);
    if (icon_button("layers", Icon::Layers, "Cor das pessoas no mapa: atividade, humor, saúde, riqueza…", false, colored, b))
        ImGui::OpenPopup("layers_menu");
    const ImVec2 at = ImGui::GetItemRectMin();
    if (icon_button("panorama", Icon::Chronicle, "Panorama da sociedade: como ela está e o que mudou a cada ano", false, prefs_.panorama, b))
        prefs_.panorama = !prefs_.panorama;
    if (icon_button("weather", Icon::Weather, world_weather() ? "Clima do mundo" : "Clima no mapa (prévia visual)", false,
                    diorama_.weather() != Weather::Clear, b))
        ImGui::OpenPopup("weather_menu");
    const ImVec2 weather_at = ImGui::GetItemRectMin();
    ImGui::SetNextWindowPos(ImVec2(at.x - 8, at.y), ImGuiCond_Appearing, ImVec2(1, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 5));
    if (ImGui::BeginPopup("layers_menu")) {
        layer_menu();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowPos(ImVec2(weather_at.x - 8, weather_at.y), ImGuiCond_Appearing, ImVec2(1, 0));
    if (ImGui::BeginPopup("weather_menu")) {
        if (world_weather()) {
            text_col(kMuted, "Clima do mundo");
            ImGui::TextUnformatted(weather_line().c_str());
            ImGui::Separator();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 250);
            text_col(kMuted, "Vem da simulação: chuva e neve deixam o passo mais lento, o frio para a rebrota das plantas, "
                             "e quem fica na rua se cansa, perde o ânimo e pode adoecer.");
            ImGui::PopTextWrapPos();
        } else {
            text_col(kMuted, "Clima no mapa");
            static constexpr std::pair<Weather, const char*> kWeathers[] = {
                {Weather::Clear, "Céu limpo"}, {Weather::Cloudy, "Nublado"}, {Weather::Rain, "Chuva"}, {Weather::Snow, "Neve"},
                {Weather::Fog, "Neblina"}};
            for (const auto& [w, label] : kWeathers)
                if (ImGui::Selectable(label, diorama_.weather() == w, ImGuiSelectableFlags_None, ImVec2(250, 0))) diorama_.set_weather(w);
            ImGui::Separator();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 250);
            text_col(kMuted, "Só muda a imagem: este mundo roda sem clima, e ninguém na vila sente a chuva ou o frio.");
            ImGui::PopTextWrapPos();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

void Viewer::layer_menu() {
    text_col(kMuted, "Cor das pessoas no mapa");
    for (int i = 0; i < static_cast<int>(Layer::Count); ++i)
        if (ImGui::Selectable(kLayerNames[static_cast<std::size_t>(i)], prefs_.layer == i, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(250, 0)))
            prefs_.layer = i;
    ImGui::Separator();
    struct Key {
        std::uint32_t c;
        const char* label;
    };
    std::vector<Key> keys;
    switch (static_cast<Layer>(prefs_.layer)) {
        case Layer::Activity:
            keys = {{0xF2B93B, "Coletando"}, {0xF08A3C, "Comendo, bebendo"}, {0x6E8FEA, "Descansando"}, {0xE56FAE, "Convivendo"},
                    {0xC9633D, "Construindo"}, {0x6FA34A, "Plantando"}, {0x2BA3A3, "Trabalhando, estudando"}, {0x9C7BEA, "Grupos, política"},
                    {0xD8D2C0, "Andando"}, {0xB7BDB9, "Parado"}};
            break;
        case Layer::Needs: keys = {{0x5FBF7A, "Confortável"}, {0xE8743B, "Necessidade urgente"}}; break;
        case Layer::Mood: keys = {{0xE8743B, "Infeliz"}, {0x4FA3E0, "Feliz"}}; break;
        case Layer::Health: keys = {{0xD9534F, "Saúde baixa"}, {0x5FBF7A, "Saudável"}}; break;
        case Layer::Stress: keys = {{0x5FBF7A, "Calmo"}, {0xD9534F, "Estressado"}}; break;
        case Layer::Household: keys = {{0x4E79A7, "Uma cor por casa"}, {0xB7BDB9, "Sem casa"}}; break;
        case Layer::Generation: keys = {{key_rgb(3), "Fundadores"}, {key_rgb(4), "1ª geração"}, {key_rgb(5), "2ª geração"}}; break;
        case Layer::Group: keys = {{0x4E79A7, "Uma cor por grupo"}, {0xC7CCC9, "Sem grupo"}}; break;
        case Layer::Wealth: keys = {{0xEDE6D3, "Carrega pouco"}, {0x8C6A12, "30 unidades ou mais"}}; break;
        case Layer::Skill: keys = {{0xE6ECE8, "Iniciante"}, {0x1F6FEB, "Melhor habilidade alta"}}; break;
        case Layer::Relation:
            keys = {{0x1F6FEB, "Selecionado"}, {0x6E8FEA, "Família"}, {0x2F8A57, "Amizade"}, {0x9DBFA9, "Conhecido"},
                    {0xE8A33B, "Afinidade negativa"}, {0xC0392B, "Hostil"}};
            break;
        case Layer::Cognition:
            keys = {{source_rgb("utility"), "Regras"}, {source_rgb("neural"), "Rede neural"}, {source_rgb("llm"), "LLM"},
                    {source_rgb("fallback"), "Reserva"}, {0xD5DAD7, "Sem decisão ainda"}};
            break;
        case Layer::Age: keys = {{0xF2A7C3, "Bebê"}, {0xF2C94C, "Criança"}, {0x59A14F, "Adulto"}, {0x8B6BE0, "Idoso"}}; break;
        case Layer::Count: break;
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (i % 2 != 0) ImGui::SameLine(130, 0);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float lh = ImGui::GetTextLineHeight();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + lh * 0.5f - 5), ImVec2(p.x + 10, p.y + lh * 0.5f + 5), col(keys[i].c), 2);
        ImGui::Dummy(ImVec2(14, lh));
        ImGui::SameLine(0, 2);
        text_col(kSoft, keys[i].label);
    }
    if (static_cast<Layer>(prefs_.layer) == Layer::Relation && selected_ < 0) text_col(kMuted, "Selecione alguém para ver as relações.");
    if (!(query_.filter == view::PopulationFilter{})) text_col(kMuted, "Quem não passa no filtro da população fica apagado.");
}

}  // namespace ase::viewer
