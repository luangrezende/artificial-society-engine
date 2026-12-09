#include "genesis_viewer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <format>

#include <nlohmann/json.hpp>

#include "genesis_colors.hpp"
#include "genesis_pt.hpp"
#include "genesis_scene.hpp"
#include "ui.hpp"

namespace ase::viewer {

using namespace ui;
namespace gv = view::genesis;
namespace gpt = pt::genesis;

namespace {

constexpr float kBarH = 60;
constexpr float kTop = 36;
constexpr float kGap = 10;
constexpr double kSpeedTps[] = {6.0, 36.0, 360.0, 0.0};

std::uint32_t ground_rgb(std::string_view g) { return genesis_colors::ground(g); }
std::uint32_t matter_rgb(std::string_view m) { return genesis_colors::matter(m); }
std::uint32_t person_rgb(std::int32_t id) { return genesis_colors::person(id); }

std::string clock(std::uint64_t tick) {
    const std::uint64_t day = tick / 144, minute = (tick % 144) * 10;
    return std::format("D{} {:02}:{:02}", day, minute / 60, minute % 60);
}

std::string pct(float v) { return std::format("{:.0f}%", std::clamp(v, 0.0f, 1.0f) * 100.0f); }

const gv::Person* find_person(const gv::Frame& f, std::int32_t id) {
    for (const gv::Person& p : f.people)
        if (p.id == id) return &p;
    return nullptr;
}

// A 0..1 scale with the person's belief as a band (mean ± sd) and the engine's truth as a tick.
void belief_bar(const std::string& label, const gv::BeliefCell& b, float label_w) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, lh = ImGui::GetTextLineHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, col(b.n ? kInk : kMuted), label.c_str());
    const float x0 = p.x + label_w, x1 = p.x + w - 56, cy = std::floor(p.y + lh * 0.5f);
    auto at = [&](float v) { return x0 + (x1 - x0) * std::clamp(v, 0.0f, 1.0f); };
    dl->AddRectFilled(ImVec2(x0, cy - 3), ImVec2(x1, cy + 3), col(kTrack), 3);
    if (b.n) {
        dl->AddRectFilled(ImVec2(at(b.mean - b.sd), cy - 5), ImVec2(at(b.mean + b.sd), cy + 5), col(kAccent, 0.22f), 4);
        dl->AddCircleFilled(ImVec2(at(b.mean), cy), 5, col(b.recorded == 2 ? kError : kAccent));
    }
    dl->AddLine(ImVec2(at(b.truth), cy - 8), ImVec2(at(b.truth), cy + 8), col(kInk), 2);
    const std::string num = b.n ? std::format("{} · n {}", dec(b.mean, 2), b.n) : std::string("sem dado");
    const ImVec2 ns = ImGui::CalcTextSize(num.c_str());
    dl->AddText(ImVec2(p.x + w - ns.x, p.y), col(kMuted), num.c_str());
    ImGui::Dummy(ImVec2(w, lh + 4));
    if (ImGui::IsItemHovered()) {
        std::string tip = std::format("Verdade do motor: {}\n", dec(b.truth, 2));
        if (b.n)
            tip += std::format("Crença: {} ± {} com {} leituras\nDiferença: {}", dec(b.mean, 2), dec(b.sd, 2), b.n,
                               signed_dec(b.mean - b.truth, 2));
        else
            tip += "Ainda sem nenhuma leitura: a crença é o palpite sem informação (0,50).";
        static constexpr const char* kProv[] = {"vivido", "contado", "inferido", "imaginado", "refletido"};
        std::string from;
        for (int i = 0; i < 5; ++i)
            if (b.provenance & (1u << i)) from += (from.empty() ? "" : ", ") + std::string(kProv[i]);
        if (!from.empty()) tip += "\nOrigem: " + from;
        if (b.recorded) tip += b.recorded == 1 ? "\nRegistrada como descoberta." : "\nRegistrada como equívoco.";
        ImGui::SetTooltip("%s", tip.c_str());
    }
}

// A weight around zero: left of the centre lowers the prediction, right raises it.
void weight_bar(const std::string& label, float v, float label_w, float range) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, lh = ImGui::GetTextLineHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, col(kSoft), label.c_str());
    const float x0 = p.x + label_w, x1 = p.x + w - 50, cx = (x0 + x1) * 0.5f, cy = std::floor(p.y + lh * 0.5f);
    dl->AddRectFilled(ImVec2(x0, cy - 3), ImVec2(x1, cy + 3), col(kTrack), 3);
    const float end = cx + (x1 - x0) * 0.5f * std::clamp(v / range, -1.0f, 1.0f);
    dl->AddRectFilled(ImVec2(std::min(cx, end), cy - 3), ImVec2(std::max(cx, end), cy + 3), col(v >= 0 ? 0x5B8DEF : 0xE8743B), 3);
    dl->AddLine(ImVec2(cx, cy - 6), ImVec2(cx, cy + 6), col(kMuted), 1);
    const std::string num = signed_dec(v, 2);
    const ImVec2 ns = ImGui::CalcTextSize(num.c_str());
    dl->AddText(ImVec2(p.x + w - ns.x, p.y), col(kMuted), num.c_str());
    ImGui::Dummy(ImVec2(w, lh + 2));
}

void muted_note(const std::string& s) {
    ImGui::PushTextWrapPos(0);
    wrapped_col(kMuted, s);
    ImGui::PopTextWrapPos();
}

}  // namespace

GenesisViewer::GenesisViewer(std::unique_ptr<GenesisHost> host, Fonts fonts, bool dark)
    : host_(std::move(host)), fonts_(fonts), dark_(dark) {
    set_palette(dark_);
    host_->set_speed(kSpeedTps[speed_]);
}

void GenesisViewer::open(const OpenAt& at) {
    if (at.select >= 0) select(at.select);
    static constexpr const char* kTabs[] = {"summary", "beliefs", "evidence", "models", "life", "relations", "personality"};
    for (int i = 0; i < static_cast<int>(Tab::Count); ++i)
        if (at.tab == kTabs[i]) tab_ = static_cast<Tab>(i);
    if (at.map == "2d") map_mode_ = 0;
    if (at.map == "3d") map_mode_ = 1;
    static constexpr const char* kSpeedNames[] = {"slow", "normal", "fast", "max"};
    for (int i = 0; i < 4; ++i)
        if (at.speed == kSpeedNames[i]) {
            speed_ = i;
            host_->set_speed(kSpeedTps[i]);
            host_->play();
        }
}

static std::string env_var(const char* name) {
#ifdef _WIN32
    char* buf = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&buf, &len, name) == 0 && buf) out = buf;
    std::free(buf);
    return out;
#else
    const char* v = std::getenv(name);
    return v ? v : "";
#endif
}

bool GenesisViewer::dark_from_prefs() {
    std::filesystem::path file = env_var("ASE_VIEWER_PREFS");
    if (file.empty()) {
        const std::string base = env_var("LOCALAPPDATA");
        if (base.empty()) return false;
        file = std::filesystem::path(base) / "ArtificialSocietyEngine" / "viewer.json";
    }
    std::ifstream in(file);
    if (!in) return false;
    const auto j = nlohmann::json::parse(in, nullptr, false);
    return j.is_object() && j.value("dark", false);
}

void GenesisViewer::select(std::int32_t id) {
    selected_ = id;
    cell_x_ = cell_y_ = -1;
}

std::string GenesisViewer::name(std::int32_t id) const {
    if (!frame_) return "?";
    const gv::Person* p = find_person(*frame_, id);
    return p ? p->name : std::format("#{}", id);
}

void GenesisViewer::person_link(std::int32_t id) {
    const std::string label = name(id);
    ImGui::PushStyleColor(ImGuiCol_Text, vec(kAccentInk));
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemClicked()) select(id);
}

void GenesisViewer::save() {
    if (!frame_) return;
    const std::filesystem::path file = std::filesystem::path("runs") / "genesis" / "viewer" /
                                       std::format("lab-seed{}-day{}.json", frame_->seed, frame_->day);
    try {
        host_->save(file);
        status_ = "Salvo em " + file.string() + ". Para continuar: ase-viewer --genesis --load " + file.string();
    } catch (const std::exception& e) {
        status_ = std::string("Não foi possível salvar: ") + e.what();
    }
    status_until_ = ImGui::GetTime() + 8.0;
}

void GenesisViewer::draw() {
    const ImGuiIO& io = ImGui::GetIO();
    host_->advance(io.DeltaTime);
    frame_ = host_->frame();
    if (selected_ >= 0 && (detail_id_ != selected_ || detail_tick_ != frame_->tick)) {
        detail_ = host_->person(selected_);
        detail_id_ = selected_;
        detail_tick_ = frame_->tick;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space) && !io.WantTextInput) host_->running() ? host_->pause() : host_->play();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 5));
    ImGui::Begin("##genesis", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    top_bar();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 5));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, vec(kPill));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface));

    const ImVec2 body(ImGui::GetCursorScreenPos().x + kGap, ImGui::GetCursorScreenPos().y);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float total_w = avail.x - 2 * kGap, total_h = avail.y - kGap;
    const float left = std::clamp(total_w * 0.18f, 230.0f, 290.0f), right = std::clamp(total_w * 0.30f, 380.0f, 500.0f);
    const float mid_w = total_w - left - right - 2 * kGap;
    const float log_h = std::clamp(total_h * 0.26f, 150.0f, 260.0f), map_h = total_h - log_h - kGap;

    ImGui::SetCursorScreenPos(body);
    people_panel(ImVec2(left, total_h));
    ImGui::SetCursorScreenPos(ImVec2(body.x + left + kGap, body.y));
    map_panel(ImVec2(mid_w, map_h));
    ImGui::SetCursorScreenPos(ImVec2(body.x + left + kGap, body.y + map_h + kGap));
    log_panel(ImVec2(mid_w, log_h));
    ImGui::SetCursorScreenPos(ImVec2(body.x + total_w - right, body.y));
    inspector(ImVec2(right, total_h));

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void GenesisViewer::top_bar() {
    const gv::Frame& f = *frame_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kCanvas));
    ImGui::BeginChild("top", ImVec2(0, kBarH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 wp = ImGui::GetWindowPos();
    const float width = ImGui::GetWindowWidth();
    Row r{wp.x + 18, wp.y + (kBarH - kTop) * 0.5f, kTop};

    const std::string title = "Genesis · Os Dez",
                      sub = std::format("{} · {} · semente {}", gpt::arm(f.arm), f.social ? "com conversa" : "sem conversa", f.seed);
    const ImVec2 ts = measure(fonts_.semibold, 0, title), ss = measure(nullptr, kSmall, sub);
    const ImVec2 brand = r.next(std::max(ts.x, ss.x), ts.y + ss.y, 22);
    text_at(brand, fonts_.semibold, 0, kInk, title);
    text_at(ImVec2(brand.x, brand.y + ts.y), nullptr, kSmall, kMuted, sub);
    if (ImGui::IsMouseHoveringRect(brand, ImVec2(brand.x + std::max(ts.x, ss.x), brand.y + ts.y + ss.y)))
        ImGui::SetTooltip("Laboratório do Genesis (ADR 0016): dez pessoas num mundo natural pequeno, sem modelo de linguagem.\n"
                          "Aprendendo: crenças, modelos e rede mudam com a experiência. Sem aprender: nada muda (controle).\n"
                          "Com receita: sabem a verdade e um projeto de abrigo desde o início (conhecimento prévio).");

    const bool running = host_->running();
    ImGui::SetCursorScreenPos(r.next(kTop, kTop, 8));
    if (icon_button("play", running ? Icon::Pause : Icon::Play, running ? "Pausar (Espaço)" : "Executar (Espaço)", true, false, kTop))
        running ? host_->pause() : host_->play();
    struct Step {
        const char* label;
        std::uint64_t ticks;
    };
    static constexpr Step kSteps[] = {{"10 min", 1}, {"1 h", 6}, {"1 dia", 144}, {"7 dias", 1008}};
    for (const Step& s : kSteps) {
        ImGui::SetCursorScreenPos(r.next(text_button_width(s.label), kTop, 4));
        if (text_button(s.label, false, kTop)) host_->step(s.ticks);
    }
    r.x += 8;
    const std::vector<std::string> speeds = {"Lento", "Normal", "Rápido", "Máximo"};
    ImGui::SetCursorScreenPos(r.next(segmented_width(speeds), kTop, 16));
    if (segmented("speed", speeds, speed_, kTop)) host_->set_speed(kSpeedTps[speed_]);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Lento: 6 ticks por segundo (1 hora). Normal: 36 (6 horas). Rápido: 360 (2,5 dias).\n"
                          "Máximo: quantos couberem no quadro.");

    const std::string time = std::format("Dia {} · {:02}:{:02}", f.day, f.minute / 60, f.minute % 60);
    const std::string season = std::string(gpt::season(f.season));
    const ImVec2 tsz = measure(fonts_.semibold, 0, time), csz = measure(nullptr, kSmall, season);
    const ImVec2 clock_at = r.next(std::max(tsz.x, csz.x), tsz.y + csz.y, 18);
    text_at(clock_at, fonts_.semibold, 0, kInk, time);
    text_at(ImVec2(clock_at.x, clock_at.y + tsz.y), nullptr, kSmall, kMuted, season);

    const std::string sky = std::format("{} · {} °C", gpt::sky(f.sky), dec(f.air_c, 1));
    const std::string wind = std::format("vento {} {}", gpt::wind_from(f.wind_from), pct(f.wind));
    const ImVec2 ks = measure(fonts_.semibold, 0, sky), ws = measure(nullptr, kSmall, wind);
    const ImVec2 sky_at = r.next(std::max(ks.x, ws.x), ks.y + ws.y, 18);
    text_at(sky_at, fonts_.semibold, 0, f.raining ? kAccentInk : kInk, sky);
    text_at(ImVec2(sky_at.x, sky_at.y + ks.y), nullptr, kSmall, kMuted, wind);
    if (ImGui::IsMouseHoveringRect(sky_at, ImVec2(sky_at.x + std::max(ks.x, ws.x), sky_at.y + ks.y + ws.y)))
        ImGui::SetTooltip("Clima do laboratório: o céu muda a cada 6 horas pela semente e pela estação; o vento muda por período.\n"
                          "Vento forte empurra coberturas leves; chuva molha quem está sem cobertura.");

    const float right_x = wp.x + width - 18;
    ImGui::SetCursorScreenPos(ImVec2(right_x - kTop, r.y));
    if (icon_button("theme", Icon::Theme, dark_ ? "Tema claro" : "Tema escuro", false, false, kTop)) {
        dark_ = !dark_;
        set_palette(dark_);
    }
    ImGui::SetCursorScreenPos(ImVec2(right_x - 2 * kTop - 6, r.y));
    if (icon_button("save", Icon::Save, "Salvar o laboratório (continua depois com --load)", false, false, kTop)) save();
    if (!status_.empty() && ImGui::GetTime() < status_until_) {
        const ImVec2 sz = measure(nullptr, kSmall, status_);
        const float x = std::max(r.x, right_x - 2 * kTop - 18 - sz.x);
        if (x + sz.x < right_x - 2 * kTop - 12)
            text_at(ImVec2(x, std::floor(wp.y + (kBarH - sz.y) * 0.5f)), nullptr, kSmall, kMuted, status_);
        else if (ImGui::IsMouseHoveringRect(ImVec2(right_x - 2 * kTop - 6, r.y), ImVec2(right_x - kTop - 6, r.y + kTop)))
            ImGui::SetTooltip("%s", status_.c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void GenesisViewer::people_panel(ImVec2 size) {
    const gv::Frame& f = *frame_;
    ImGui::BeginChild("people", size, ImGuiChildFlags_None, ImGuiWindowFlags_None);
    ImGui::SetCursorPos(ImVec2(16, 14));
    ImGui::BeginGroup();
    page_title(fonts_.semibold, "Os dez");
    int alive = 0, sheltered_homes = 0;
    for (const gv::Person& p : f.people) {
        alive += p.alive;
        sheltered_homes += p.alive && p.home_sheltered;
    }
    muted_note(std::format("{} vivos · {} dormem num lugar abrigado da chuva", alive, sheltered_homes));
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 6));
    const float w = size.x - 16;
    for (const gv::Person& p : f.people) {
        ImGui::PushID(p.id);
        const ImVec2 at(ImGui::GetWindowPos().x + 8, ImGui::GetCursorScreenPos().y);
        ImGui::SetCursorScreenPos(at);
        const float h = 54;
        const bool pressed = ImGui::InvisibleButton("row", ImVec2(w - 8, h));
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (p.id == selected_) dl->AddRectFilled(at, ImVec2(at.x + w - 8, at.y + h), col(kAccentBg), 10);
        else if (hov) dl->AddRectFilled(at, ImVec2(at.x + w - 8, at.y + h), col(kPill), 10);
        dl->AddCircleFilled(ImVec2(at.x + 20, at.y + h * 0.5f), 9, col(p.alive ? person_rgb(p.id) : kMuted));
        const std::string first = p.name.substr(0, 1);
        const ImVec2 fs = ImGui::CalcTextSize(first.c_str());
        dl->AddText(ImVec2(at.x + 20 - fs.x * 0.5f, at.y + h * 0.5f - fs.y * 0.5f), IM_COL32_WHITE, first.c_str());
        text_at(ImVec2(at.x + 38, at.y + 7), fonts_.semibold, 0, p.alive ? kInk : kMuted, p.name);
        const std::string line = p.alive ? std::format("{} · {} descob.", gpt::act(p.act), p.discoveries) : std::string("morreu");
        text_at(ImVec2(at.x + 38, at.y + 29), nullptr, kSmall, kMuted, line);
        if (p.alive) {
            const float bx = at.x + w - 70, by = at.y + 14;
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 50, by + 5), col(kTrack), 2);
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 50 * std::clamp(p.health, 0.0f, 1.0f), by + 5), col(p.health > 0.6f ? kOk : kError), 2);
            dl->AddRectFilled(ImVec2(bx, by + 10), ImVec2(bx + 50, by + 15), col(kTrack), 2);
            dl->AddRectFilled(ImVec2(bx, by + 10), ImVec2(bx + 50 * std::clamp(p.wet, 0.0f, 1.0f), by + 15), col(0x5B8DEF), 2);
        }
        if (hov)
            ImGui::SetTooltip("%s", std::format("{}\nSaúde {} · molhado {} · calor {}\nErro médio das crenças conhecidas: {} ({} pares)",
                                                p.name, pct(p.health), pct(p.wet), pct(p.warmth), dec(p.belief_error, 3), p.known_pairs)
                                        .c_str());
        if (pressed) select(p.id);
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 8));
    ImGui::SetCursorPosX(16);
    ImGui::PushTextWrapPos(size.x - 16);
    wrapped_col(kMuted, "Barras: saúde (verde) e quanto está molhado (azul). Clique numa pessoa para ver a mente dela.");
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

void GenesisViewer::map_panel(ImVec2 size) {
    const gv::Frame& f = *frame_;
    ImGui::BeginChild("map", size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const bool three_d = map_mode_ == 1 && scene_->error().empty();
    ImGui::SetCursorPos(ImVec2(16, 12));
    ImGui::BeginGroup();
    page_title(fonts_.semibold, "Mundo");
    int raised = 0;
    for (const gv::Element& e : f.elements) raised += e.flat && e.z >= 1;
    muted_note(std::format("{}, 1 célula = 1 m. {} peças colocadas, {} coberturas no alto, {} peças soltas, {} descobertas.",
                           three_d ? "Em 3D" : "Vista de cima", f.elements.size(), raised, f.loose.size(), f.discoveries.size()));
    ImGui::EndGroup();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float bx = wp.x + size.x - 14;
    ImGui::PushStyleColor(ImGuiCol_FrameBg, vec(kTrack));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, vec(kHover));
    const float shelter_w = ImGui::CalcTextSize("Abrigo").x + 40, names_w = ImGui::CalcTextSize("Nomes").x + 40;
    const float crowns_w = three_d ? ImGui::CalcTextSize("Copas").x + 40 : 0.0f;
    const std::vector<std::string> modes = {"2D", "3D"};
    const float modes_w = segmented_width(modes);
    float x = bx - kTop - 8 - names_w - shelter_w - crowns_w;
    ImGui::SetCursorScreenPos(ImVec2(x - modes_w - 12, wp.y + 12));
    if (segmented("map_mode", modes, map_mode_, kTop)) fit_pending_ = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("2D: vista de cima. 3D: as mesmas peças em pé e deitadas na altura que o motor guarda.");
    ImGui::SetCursorScreenPos(ImVec2(x, wp.y + 16));
    ImGui::Checkbox("Abrigo", &overlay_shelter_);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pinta cada lugar coberto pela fração de chuva que a cobertura segura (cálculo do motor).");
    ImGui::SameLine(0, 14);
    ImGui::Checkbox("Nomes", &names_);
    if (three_d) {
        ImGui::SameLine(0, 14);
        ImGui::Checkbox("Copas", &crowns_);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Esconde as copas das árvores para ver o que está embaixo; o tronco fica.");
    }
    ImGui::PopStyleColor(2);
    ImGui::SetCursorScreenPos(ImVec2(bx - kTop, wp.y + 12));
    if (icon_button("fit", Icon::Fit, fit_all_ ? "Enquadrar onde as pessoas vivem" : "Ver o mundo inteiro", false, false, kTop)) {
        fit_all_ = !fit_all_;
        fit_pending_ = true;
    }
    const float top = 74, help_h = ImGui::GetTextLineHeight() + 10;
    const ImVec2 origin(wp.x + 12, wp.y + top);
    const ImVec2 area(size.x - 24, size.y - top - 12 - help_h);
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("canvas", area, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    if (!three_d || !draw_map3d(origin, area)) draw_map(origin, area);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + 4, origin.y + area.y + 6));
    if (map_mode_ == 1 && !scene_->error().empty())
        text_col(kMuted, std::format("Mapa 3D indisponível ({}); mostrando a vista de cima.", scene_->error()).c_str());
    else if (three_d)
        text_col(kMuted, "Arraste para girar · botão direito move · roda aproxima · clique numa pessoa ou num lugar");
    else
        text_col(kMuted, "Roda do mouse aproxima · botão direito arrasta · clique numa pessoa ou num lugar");
    ImGui::EndChild();
}

namespace {

void rain_overlay(ImDrawList* dl, ImVec2 origin, ImVec2 area) {
    const float t = static_cast<float>(std::fmod(ImGui::GetTime() * 80.0, 40.0));
    for (float x = -area.y; x < area.x; x += 40)
        dl->AddLine(ImVec2(origin.x + x + t, origin.y), ImVec2(origin.x + x + t + area.y * 0.25f, origin.y + area.y), col(0x9CC3F5, 0.18f), 1);
}

}  // namespace

bool GenesisViewer::draw_map3d(ImVec2 origin, ImVec2 area) {
    const gv::Frame& f = *frame_;
    if (fit_pending_) {
        scene_->fit(f, fit_all_);
        fit_pending_ = false;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(origin, ImVec2(origin.x + area.x, origin.y + area.y), true);
    if (!scene_->draw(f, {overlay_shelter_, crowns_, selected_, col(kAccent)}, origin, area)) {
        dl->PopClipRect();
        fit_pending_ = true;
        return false;
    }
    int x = -1, y = -1;
    const bool on_cell = scene_->hovered_cell(x, y);
    if (on_cell && scene_->hovered_person() < 0) {
        ImVec2 q[4];
        if (scene_->project(static_cast<float>(x), static_cast<float>(y), 0.01f, q[0]) && scene_->project(x + 1.0f, static_cast<float>(y), 0.01f, q[1]) &&
            scene_->project(x + 1.0f, y + 1.0f, 0.01f, q[2]) && scene_->project(static_cast<float>(x), y + 1.0f, 0.01f, q[3]))
            dl->AddPolyline(q, 4, col(0xFFFFFF, 0.85f), ImDrawFlags_Closed, 1.5f);
    }
    draw_labels(dl, true, 0.0f, [&](const gv::Person& p, ImVec2& at) {
        const float head = !p.alive || p.act == "sleep" ? 0.45f : p.act == "rest" ? 1.1f : 1.62f;
        return scene_->project(p.x + 0.5f, p.y + 0.5f, head, at);
    });
    if (f.raining) rain_overlay(dl, origin, area);
    dl->PopClipRect();
    if (ImGui::IsItemHovered()) map_pointer(on_cell ? x : -1, on_cell ? y : -1, scene_->hovered_person(), scene_->clicked());
    return true;
}

void GenesisViewer::draw_labels(ImDrawList* dl, bool above, float r, const std::function<bool(const gv::Person&, ImVec2&)>& anchor) {
    // Labels go on top of every marker; when people crowd together the selected name wins and the others that
    // would overlap it are left out rather than stacked into an unreadable pile.
    std::vector<ImVec4> taken;
    auto label = [&](const gv::Person& p) {
        ImVec2 c;
        if (!anchor(p, c)) return;
        const ImVec2 ns = ImGui::CalcTextSize(p.name.c_str());
        const float top = above ? c.y - r - ns.y - 3 : c.y + r + 1;
        const ImVec4 box(c.x - ns.x * 0.5f - 4, top, c.x + ns.x * 0.5f + 4, top + ns.y + 2);
        const ImVec2 lo = dl->GetClipRectMin(), hi = dl->GetClipRectMax();
        if (box.x < lo.x || box.y < lo.y || box.z > hi.x || box.w > hi.y) return;
        for (const ImVec4& t : taken)
            if (box.x < t.z && t.x < box.z && box.y < t.w && t.y < box.w) return;
        taken.push_back(box);
        dl->AddRectFilled(ImVec2(box.x, box.y), ImVec2(box.z, box.w), col(kSurface, 0.85f), 4);
        dl->AddText(ImVec2(box.x + 4, box.y + 1), col(kInk), p.name.c_str());
    };
    for (const gv::Person& p : frame_->people)
        if (p.alive && p.id == selected_) label(p);
    if (names_)
        for (const gv::Person& p : frame_->people)
            if (p.alive && p.id != selected_) label(p);
}

void GenesisViewer::map_pointer(int x, int y, std::int32_t person, bool click) {
    if (person >= 0) ImGui::SetTooltip("%s · %s", name(person).c_str(), "clique para ver a mente");
    else if (x >= 0) map_tooltip(x, y);
    if (!click) return;
    if (person >= 0) select(person);
    else if (x >= 0) {
        selected_ = -1;
        cell_x_ = x;
        cell_y_ = y;
    }
}

void GenesisViewer::draw_map(ImVec2 origin, ImVec2 area) {
    const gv::Frame& f = *frame_;
    if (f.size <= 0) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool hovered = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();
    const float base = std::min(area.x, area.y) / static_cast<float>(f.size);
    if (hovered && io.MouseWheel != 0.0f) {
        const float old = zoom_;
        zoom_ = std::clamp(zoom_ * (io.MouseWheel > 0 ? 1.15f : 1 / 1.15f), 1.0f, 6.0f);
        // Keep the cell under the pointer where it is.
        const float c_old = base * old, c_new = base * zoom_;
        const float mx = (io.MousePos.x - origin.x) / c_old - pan_.x, my = (io.MousePos.y - origin.y) / c_old - pan_.y;
        pan_.x = (io.MousePos.x - origin.x) / c_new - mx;
        pan_.y = (io.MousePos.y - origin.y) / c_new - my;
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
        pan_.x += io.MouseDelta.x / (base * zoom_);
        pan_.y += io.MouseDelta.y / (base * zoom_);
    }
    if (fit_pending_) {
        fit_pending_ = false;
        // Frame where people live and build: their positions, sleeping spots and every placed piece.
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        auto grow = [&](float x, float y) {
            x0 = std::min(x0, x);
            y0 = std::min(y0, y);
            x1 = std::max(x1, x + 1);
            y1 = std::max(y1, y + 1);
        };
        if (!fit_all_) {
            for (const gv::Person& p : f.people)
                if (p.alive) {
                    grow(p.x, p.y);
                    if (p.home_x >= 0) grow(p.home_x, p.home_y);
                }
            for (const gv::Element& e : f.elements) grow(e.x, e.y);
        }
        if (x1 <= x0) {
            x0 = y0 = 0;
            x1 = y1 = static_cast<float>(f.size);
        }
        const float margin = fit_all_ ? 0.0f : 3.0f;
        x0 -= margin, y0 -= margin, x1 += margin, y1 += margin;
        zoom_ = std::clamp(std::min(area.x / (x1 - x0), area.y / (y1 - y0)) / base, 1.0f, 6.0f);
        const float c = base * zoom_;
        pan_ = ImVec2(area.x / (2 * c) - (x0 + x1) * 0.5f, area.y / (2 * c) - (y0 + y1) * 0.5f);
    }
    const float cs = base * zoom_;
    if (zoom_ <= 1.0f) pan_ = ImVec2((area.x / cs - static_cast<float>(f.size)) * 0.5f, (area.y / cs - static_cast<float>(f.size)) * 0.5f);
    auto P = [&](float x, float y) { return ImVec2(origin.x + (x + pan_.x) * cs, origin.y + (y + pan_.y) * cs); };

    dl->PushClipRect(origin, ImVec2(origin.x + area.x, origin.y + area.y), true);
    dl->AddRectFilled(origin, ImVec2(origin.x + area.x, origin.y + area.y), col(kStage), 10);
    for (int y = 0; y < f.size; ++y)
        for (int x = 0; x < f.size; ++x) {
            const gv::Ground& g = f.cells[static_cast<std::size_t>(y) * f.size + x];
            const std::string_view kind = g.kind < f.grounds.size() ? std::string_view(f.grounds[g.kind]) : std::string_view();
            std::uint32_t c = ground_rgb(kind);
            if ((kind == "forest" || kind == "bush") && g.stock_max > 0 && g.stock == 0) c = mix_rgb(c, ground_rgb("bare"), 0.45f);
            dl->AddRectFilled(P(static_cast<float>(x), static_cast<float>(y)), P(x + 1.0f, y + 1.0f), col(c));
            if (kind == "forest" && cs >= 6)
                dl->AddCircleFilled(P(x + 0.5f, y + 0.5f), cs * 0.38f, col(mix_rgb(c, 0x1F3D1C, 0.35f), 0.9f));
            if (kind == "bush" && cs >= 8 && g.stock > 0)
                for (int i = 0; i < std::min<int>(g.stock, 3); ++i)
                    dl->AddCircleFilled(P(x + 0.3f + 0.2f * i, y + 0.65f), cs * 0.07f, col(0xB5463F));
        }
    if (overlay_shelter_)
        for (const gv::Shelter& s : f.shelters)
            if (s.rain > 0)
                dl->AddRectFilled(P(s.x, s.y), P(s.x + 1.0f, s.y + 1.0f), col(0x2563EB, 0.15f + 0.55f * s.rain));

    for (const gv::Person& p : f.people)
        if (p.home_x >= 0) {
            const ImVec2 a = P(p.home_x + 0.08f, p.home_y + 0.08f), b = P(p.home_x + 0.92f, p.home_y + 0.92f);
            dl->AddRect(a, b, col(person_rgb(p.id), 0.9f), cs * 0.12f, 0, std::max(1.5f, cs * 0.06f));
        }

    std::vector<const gv::Element*> order;
    for (const gv::Element& e : f.elements) order.push_back(&e);
    std::sort(order.begin(), order.end(), [](const gv::Element* a, const gv::Element* b) {
        return a->z != b->z ? a->z < b->z : a->flat != b->flat ? !a->flat : a->layer < b->layer;
    });
    for (const gv::Element* e : order) {
        const std::uint32_t c = matter_rgb(e->matter < f.matters.size() ? f.matters[e->matter] : "");
        const float alpha = 1.0f - 0.5f * std::clamp(e->wear, 0.0f, 1.0f);
        if (e->flat) {
            const float in = 0.04f + 0.03f * e->layer;
            dl->AddRectFilled(P(e->x + in, e->y + in), P(e->x + 1 - in, e->y + 1 - in), col(c, 0.82f * alpha), cs * 0.08f);
            dl->AddRect(P(e->x + in, e->y + in), P(e->x + 1 - in, e->y + 1 - in), col(mix_rgb(c, 0x000000, 0.35f)), cs * 0.08f, 0, 1.2f);
            if (e->z >= 1 && cs >= 14) {
                const std::string z = std::to_string(e->z);
                dl->AddText(P(e->x + 0.08f, e->y + 0.04f), col(0xFFFFFF, 0.9f), z.c_str());
            }
        } else {
            const float in = e->z == 0 ? 0.3f : 0.36f;
            dl->AddRectFilled(P(e->x + in, e->y + in), P(e->x + 1 - in, e->y + 1 - in), col(c, alpha), cs * 0.05f);
            dl->AddRect(P(e->x + in, e->y + in), P(e->x + 1 - in, e->y + 1 - in), col(0x000000, 0.45f), cs * 0.05f, 0, 1.2f);
        }
        if (e->tied && cs >= 8) {
            dl->AddLine(P(e->x + 0.2f, e->y + 0.2f), P(e->x + 0.8f, e->y + 0.8f), col(matter_rgb("fiber")), 2);
            dl->AddLine(P(e->x + 0.8f, e->y + 0.2f), P(e->x + 0.2f, e->y + 0.8f), col(matter_rgb("fiber")), 2);
        }
    }

    std::vector<std::uint8_t> on_cell(static_cast<std::size_t>(f.size) * f.size, 0);
    for (const gv::Piece& pc : f.loose) {
        if (pc.holder != gv::kNobody || pc.x < 0 || pc.y < 0 || pc.x >= f.size || pc.y >= f.size) continue;
        std::uint8_t& k = on_cell[static_cast<std::size_t>(pc.y) * f.size + pc.x];
        if (k >= 4) continue;
        const float ox = 0.18f + 0.38f * (k % 2), oy = 0.18f + 0.38f * (k / 2);
        ++k;
        dl->AddRectFilled(P(pc.x + ox, pc.y + oy), P(pc.x + ox + 0.24f, pc.y + oy + 0.24f), col(matter_rgb(f.matters[pc.matter])), 1.5f);
    }
    for (const gv::Fire& fire : f.fires) {
        const float r = cs * (0.25f + 0.05f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.0f));
        dl->AddCircleFilled(P(fire.x + 0.5f, fire.y + 0.5f), r * 1.8f, col(0xF59E0B, 0.25f));
        dl->AddCircleFilled(P(fire.x + 0.5f, fire.y + 0.5f), r, col(0xEA580C));
    }

    std::int32_t hovered_person = -1;
    for (const gv::Person& p : f.people) {
        const ImVec2 c = P(p.x + 0.5f, p.y + 0.5f);
        const float r = std::max(5.0f, cs * 0.32f);
        if (!p.alive) {
            dl->AddLine(ImVec2(c.x - r * 0.6f, c.y - r * 0.6f), ImVec2(c.x + r * 0.6f, c.y + r * 0.6f), col(kMuted), 2);
            dl->AddLine(ImVec2(c.x + r * 0.6f, c.y - r * 0.6f), ImVec2(c.x - r * 0.6f, c.y + r * 0.6f), col(kMuted), 2);
            continue;
        }
        if (p.id == selected_) dl->AddCircle(c, r + 4, col(kAccent), 0, 2.5f);
        dl->AddCircleFilled(c, r, col(person_rgb(p.id)));
        dl->AddCircle(c, r, IM_COL32_WHITE, 0, 1.5f);
        for (std::uint8_t i = 0; i < p.carrying; ++i)
            dl->AddCircleFilled(ImVec2(c.x + r * 0.9f, c.y - r * 0.6f + i * r * 0.7f), std::max(2.0f, r * 0.25f), col(kInk));
        if (hovered && std::hypot(io.MousePos.x - c.x, io.MousePos.y - c.y) <= r + 2) hovered_person = p.id;
    }

    draw_labels(dl, false, std::max(5.0f, cs * 0.32f), [&](const gv::Person& p, ImVec2& at) {
        at = P(p.x + 0.5f, p.y + 0.5f);
        return true;
    });

    // Night and rain only tint the picture; the engine's numbers are elsewhere.
    const float hour = static_cast<float>(f.minute) / 60.0f;
    const float night = std::clamp((std::abs(hour - 12.0f) - 6.0f) / 2.0f, 0.0f, 1.0f) * 0.28f;
    if (night > 0) dl->AddRectFilled(origin, ImVec2(origin.x + area.x, origin.y + area.y), col(0x0B1530, night), 10);
    if (f.raining) rain_overlay(dl, origin, area);
    dl->PopClipRect();

    if (hovered) {
        const float fx = (io.MousePos.x - origin.x) / cs - pan_.x, fy = (io.MousePos.y - origin.y) / cs - pan_.y;
        const int x = static_cast<int>(std::floor(fx)), y = static_cast<int>(std::floor(fy));
        if (x >= 0 && y >= 0 && x < f.size && y < f.size) {
            dl->AddRect(P(static_cast<float>(x), static_cast<float>(y)), P(x + 1.0f, y + 1.0f), col(kInk, 0.7f), 2, 0, 1.5f);
            map_pointer(x, y, hovered_person, ImGui::IsMouseClicked(ImGuiMouseButton_Left));
        }
    }
}

void GenesisViewer::map_tooltip(int x, int y) {
    const auto c = host_->cell(x, y);
    if (!c || !frame_) return;
    const gv::Frame& f = *frame_;
    std::string tip = std::format("{} ({}, {})", gpt::ground(f.grounds[c->ground.kind]), x, y);
    if (c->ground.stock_max > 0) tip += std::format(" · ainda tem {} de {}", c->ground.stock, c->ground.stock_max);
    for (const gv::Element& e : c->elements)
        tip += std::format("\n{} {} na altura {}{} · por {}", gpt::matter(f.matters[e.matter]), e.flat ? "deitada" : "em pé", e.z,
                           e.tied ? ", amarrada" : "", name(e.builder));
    if (!c->loose.empty()) {
        tip += "\nNo chão:";
        for (const gv::Piece& pc : c->loose) tip += std::format(" {}", gpt::matter(f.matters[pc.matter]));
    }
    if (c->shelter.covers > 0)
        tip += std::format("\nAbrigo: segura {} da chuva, {} do vento{}", pct(c->shelter.rain), pct(c->shelter.wind),
                           c->shelter.canopy ? " (copa de árvore conta)" : "");
    for (std::int32_t h : c->homes) tip += "\nLugar de dormir de " + name(h);
    ImGui::SetTooltip("%s", tip.c_str());
}

void GenesisViewer::log_panel(ImVec2 size) {
    const gv::Frame& f = *frame_;
    ImGui::BeginChild("log", size, ImGuiChildFlags_None, ImGuiWindowFlags_None);
    ImGui::SetCursorPos(ImVec2(12, 10));
    if (nav_tab("Acontecimentos", log_tab_ == 0)) log_tab_ = 0;
    ImGui::SameLine();
    if (nav_tab(std::format("Descobertas ({})##disc", f.discoveries.size()).c_str(), log_tab_ == 1)) log_tab_ = 1;
    ImGui::SameLine(0, 18);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3);
    ImGui::BeginDisabled(selected_ < 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, vec(kTrack));
    ImGui::Checkbox("Só a pessoa escolhida", &log_selected_only_);
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    const bool only = log_selected_only_ && selected_ >= 0;
    ImGui::SetCursorPosX(16);
    ImGui::BeginChild("log_list", ImVec2(size.x - 24, 0), ImGuiChildFlags_None, ImGuiWindowFlags_None);
    if (log_tab_ == 0) {
        int shown = 0;
        for (auto it = f.events.rbegin(); it != f.events.rend() && shown < 200; ++it) {
            if (only && it->who != selected_) continue;
            ++shown;
            timed_line(clock(it->tick), name(it->who) + " " + gpt::event(it->what), it->ok ? kInk : kMuted);
        }
        if (shown == 0) muted_note("Nada ainda.");
    } else {
        muted_note("Só o motor registra uma descoberta, por consequência verificável: uma crença que chegou perto da verdade, "
                   "uma cobertura que segurou chuva sobre quem a fez, um vão que ficou em pé um dia, fogo, mistura. Palavras nunca contam.");
        int shown = 0;
        for (auto it = f.discoveries.rbegin(); it != f.discoveries.rend(); ++it) {
            if (only && it->author != selected_) continue;
            ++shown;
            std::string text = std::format("{} · {}", name(it->author), gpt::discovery(it->kind));
            if (it->kind == "property" || it->kind == "misconception")
                text += std::format(": {} de {} ≈ {} (verdade {})", gpt::property(it->property), gpt::matter(it->matter), dec(it->believed, 2),
                                    dec(it->truth, 2));
            else if (it->kind == "cover")
                text += std::format(": {} segura {} da chuva", gpt::matter(it->matter), pct(it->consequence));
            else if (!it->matter.empty())
                text += std::format(": {}", gpt::matter(it->matter));
            if (it->provenance == "told") text += " · mais ouvido que vivido";
            timed_line(clock(it->tick), text, it->kind == "misconception" ? kError : kInk);
        }
        if (shown == 0) muted_note("Nenhuma descoberta ainda.");
    }
    ImGui::EndChild();
    ImGui::EndChild();
}

void GenesisViewer::inspector(ImVec2 size) {
    ImGui::BeginChild("inspector", size, ImGuiChildFlags_None, ImGuiWindowFlags_None);
    ImGui::SetCursorPos(ImVec2(18, 14));
    ImGui::BeginGroup();
    ImGui::PushItemWidth(-1);
    if (selected_ < 0 || !detail_) {
        if (cell_x_ >= 0) cell_inspector();
        else {
            page_title(fonts_.semibold, "Pessoa");
            muted_note("Escolha uma pessoa na lista ou no mapa para ver o corpo, as crenças ao lado da verdade do motor, "
                       "as evidências de onde elas vieram, os modelos que aprendeu, a vida e em quem confia.");
        }
        ImGui::PopItemWidth();
        ImGui::EndGroup();
        ImGui::EndChild();
        return;
    }
    const gv::PersonDetail& d = *detail_;
    const gv::Person& p = d.person;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    dl->AddCircleFilled(ImVec2(at.x + 14, at.y + 16), 14, col(p.alive ? person_rgb(p.id) : kMuted));
    ImGui::SetCursorScreenPos(ImVec2(at.x + 36, at.y));
    ImGui::BeginGroup();
    page_title(fonts_.semibold, p.name);
    text_col(kMuted, p.alive ? std::format("{} · {}", gpt::act(p.act), p.busy ? "em andamento" : "decidindo") : std::string("Morreu"));
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 4));
    static constexpr const char* kTabs[] = {"Resumo", "Crenças", "Evidências", "Modelos", "Vida", "Confiança", "Personalidade"};
    const float avail = size.x - 36;
    float x = 0;
    for (int i = 0; i < static_cast<int>(Tab::Count); ++i) {
        const float w = ImGui::CalcTextSize(kTabs[i]).x + 22;
        if (x > 0 && x + w > avail) x = 0;
        else if (x > 0) ImGui::SameLine(0, 2);
        if (nav_tab(kTabs[i], tab_ == static_cast<Tab>(i))) tab_ = static_cast<Tab>(i);
        x += w + 2;
    }
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::EndGroup();
    ImGui::SetCursorPosX(18);
    ImGui::BeginChild("tab", ImVec2(size.x - 30, 0), ImGuiChildFlags_None, ImGuiWindowFlags_None);
    switch (tab_) {
        case Tab::Summary: tab_summary(d); break;
        case Tab::Beliefs: tab_beliefs(d); break;
        case Tab::Evidence: tab_evidence(d); break;
        case Tab::Models: tab_models(d); break;
        case Tab::Life: tab_life(d); break;
        case Tab::Relations: tab_relations(d); break;
        case Tab::Personality: tab_personality(d); break;
        case Tab::Count: break;
    }
    ImGui::Dummy(ImVec2(0, 12));
    ImGui::EndChild();
    ImGui::PopItemWidth();
    ImGui::EndChild();
}

void GenesisViewer::cell_inspector() {
    const auto c = host_->cell(cell_x_, cell_y_);
    if (!c || !frame_) return;
    const gv::Frame& f = *frame_;
    page_title(fonts_.semibold, std::format("Lugar ({}, {})", cell_x_, cell_y_));
    muted_note("O que há neste metro quadrado e o abrigo que o motor calcula a partir das peças que estão aqui.");
    section(fonts_.semibold, "Em resumo");
    kv("Chão", std::string(gpt::ground(f.grounds[c->ground.kind])));
    if (c->ground.stock_max > 0) kv("Ainda dá para tirar", std::format("{} de {}", c->ground.stock, c->ground.stock_max));
    kv("Chuva segurada", pct(c->shelter.rain));
    kv("Vento segurado", pct(c->shelter.wind));
    kv("Isolamento", dec(c->shelter.insulation, 2));
    kv("Lados fechados", std::to_string(c->shelter.sides));
    if (c->shelter.capacity > 0) kv("Área coberta ligada", std::format("{} m²", c->shelter.capacity));
    if (c->shelter.canopy) muted_note("A copa das árvores conta como cobertura que ninguém construiu: segura metade da chuva.");
    section(fonts_.semibold, "Peças colocadas");
    if (c->elements.empty()) muted_note("Nenhuma.");
    for (const gv::Element& e : c->elements)
        dot_line(matter_rgb(f.matters[e.matter]), kInk,
                 std::format("{} {} na altura {}{}{} · por {} em {}", gpt::matter(f.matters[e.matter]), e.flat ? "deitada" : "em pé", e.z,
                             e.flat ? std::format(", camada {}", e.layer) : std::string(), e.tied ? ", amarrada" : "", name(e.builder),
                             clock(e.placed)));
    section(fonts_.semibold, "No chão");
    if (c->loose.empty()) muted_note("Nada.");
    for (const gv::Piece& pc : c->loose)
        dot_line(matter_rgb(f.matters[pc.matter]), kInk,
                 std::format("{} · molhada {} · desgaste {}", gpt::matter(f.matters[pc.matter]), pct(pc.wet), pct(pc.wear)));
    if (!c->homes.empty() || !c->people.empty()) section(fonts_.semibold, "Pessoas");
    for (std::int32_t h : c->homes) {
        text_col(kMuted, "Dorme aqui:");
        ImGui::SameLine();
        person_link(h);
    }
    for (std::int32_t h : c->people) {
        text_col(kMuted, "Está aqui:");
        ImGui::SameLine();
        person_link(h);
    }
}

void GenesisViewer::tab_summary(const gv::PersonDetail& d) {
    const gv::Person& p = d.person;
    const float lw = 130;
    section(fonts_.semibold, "Em resumo", true);
    kv("Descobertas", std::format("{} ({} equívocos)", p.discoveries, p.misconceptions));
    kv("Pares matéria × propriedade conhecidos", std::to_string(p.known_pairs));
    kv("Erro médio dessas crenças", dec(p.belief_error, 3), 0, "Distância média entre a crença e a verdade do motor, só nos pares com leitura.");
    kv("Horas de chuva sob cobertura", pct(d.rain_sheltered_share));
    section(fonts_.semibold, "Corpo");
    muted_note("De 0 a 100%. Calor abaixo de 20% e sede ou fome no máximo fazem mal à saúde.");
    score_bar("Fome", p.hunger, lw, pct(p.hunger), 0xE8743B);
    score_bar("Sede", p.thirst, lw, pct(p.thirst), 0xE8743B);
    score_bar("Energia", p.energy, lw, pct(p.energy), 0x4E9F6B);
    score_bar("Calor", p.warmth, lw, pct(p.warmth), 0xD9A62E);
    score_bar("Molhado", p.wet, lw, pct(p.wet), 0x5B8DEF);
    score_bar("Saúde", p.health, lw, pct(p.health), 0x4E9F6B);
    section(fonts_.semibold, "Emoção");
    score_bar("Ânimo", (p.valence + 1) * 0.5f, lw, signed_dec(p.valence, 2));
    score_bar("Alegria", p.joy, lw, dec(p.joy, 2));
    score_bar("Medo", p.fear, lw, dec(p.fear, 2));
    score_bar("Frustração", p.frustration, lw, dec(p.frustration, 2));
    section(fonts_.semibold, "Lugar de dormir");
    if (!d.has_home) muted_note("Ainda não escolheu um.");
    else {
        kv("Onde", std::format("({}, {})", d.home.x, d.home.y));
        kv("Chuva segurada", pct(d.home.rain));
        kv("Vento segurado", pct(d.home.wind));
        kv("Isolamento", dec(d.home.insulation, 2));
        if (d.home.canopy) muted_note("Tem copa de árvore em cima; parte da proteção vem dela.");
        if (ImGui::SmallButton("Ver o lugar")) {
            cell_x_ = d.home.x;
            cell_y_ = d.home.y;
            selected_ = -1;
        }
    }
    section(fonts_.semibold, "O que fez");
    kv("Decisões", std::to_string(d.decisions));
    kv("Experimentos", std::to_string(d.experiments));
    kv("Peças colocadas", std::format("{} ({} caíram)", d.placements, d.collapses_own));
    kv("Amarrações", std::to_string(d.binds));
    kv("Fogos acesos", std::to_string(d.fires));
    kv("Misturas", std::to_string(d.mixes));
    kv("Contou / ouviu", std::format("{} / {}", d.told, d.heard));
    kv("Ensinou / mostrou / viu", std::format("{} / {} / {}", d.taught, d.demonstrated, d.watched));
    kv("Atos que o mundo recusou", std::to_string(d.failed_acts));
    if (!d.goals.empty()) {
        section(fonts_.semibold, "Metas");
        muted_note("Progresso como a própria pessoa o avalia, pelo modelo de abrigo que aprendeu.");
        for (const auto& [goal, progress] : d.goals) score_bar(std::string(gpt::goal(goal)), progress, lw, pct(progress));
    }
}

void GenesisViewer::tab_beliefs(const gv::PersonDetail& d) {
    const gv::Frame& f = *frame_;
    section(fonts_.semibold, "Crença ao lado da verdade", true);
    muted_note("Faixa azul: o que a pessoa acha (média ± desvio). Traço escuro: a verdade do motor, que ela nunca lê. "
               "Ponto vermelho: concluiu errado e registrou como equívoco.");
    std::vector<std::string> labels;
    for (std::size_t m = 0; m < f.matters.size(); ++m) {
        std::string s(gpt::matter(f.matters[m]));
        if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
        labels.push_back(s);
    }
    belief_matter_ = std::clamp(belief_matter_, 0, static_cast<int>(labels.size()) - 1);
    ImGui::Dummy(ImVec2(0, 4));
    const float avail = ImGui::GetContentRegionAvail().x;
    float x = 0;
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        const float w = ImGui::CalcTextSize(labels[i].c_str()).x + 22;
        if (x > 0 && x + w > avail) x = 0;
        else if (x > 0) ImGui::SameLine(0, 2);
        if (nav_tab((labels[i] + "##m").c_str(), belief_matter_ == i)) belief_matter_ = i;
        x += w + 2;
    }
    ImGui::Dummy(ImVec2(0, 6));
    if (static_cast<std::size_t>(belief_matter_) >= d.beliefs.size()) return;
    const auto& row = d.beliefs[static_cast<std::size_t>(belief_matter_)];
    for (std::size_t q = 0; q < row.size() && q < f.properties.size(); ++q) belief_bar(std::string(gpt::property(f.properties[q])), row[q], 150);
    if (f.matters[static_cast<std::size_t>(belief_matter_)] == "composite")
        muted_note("Cada mistura é diferente; a verdade mostrada é a de uma mistura típica e não entra na conta de descobertas.");
}

void GenesisViewer::tab_evidence(const gv::PersonDetail& d) {
    section(fonts_.semibold, "De onde vêm as crenças", true);
    muted_note(std::format("As {} leituras mais recentes. Cada uma tem o método, a origem e o ruído que a pessoa atribui a ela; "
                           "o que outra pessoa contou entra como contado, com a desconfiança somada.",
                           d.evidence.size()));
    ImGui::Dummy(ImVec2(0, 4));
    for (const gv::EvidenceRow& e : d.evidence) {
        std::string text = std::format("{} de {}: {} · {} · {}", gpt::property(e.property), gpt::matter(e.matter), dec(e.value, 2),
                                       gpt::method(e.method), gpt::provenance(e.provenance));
        if (e.source != gv::kNobody) text += " · de " + name(e.source);
        timed_line(clock(e.tick), text, e.provenance == "told" ? kSoft : kInk, std::format("± {}", dec(std::sqrt(e.noise), 2)));
    }
    if (d.evidence.empty()) muted_note("Nenhuma leitura ainda.");
}

void GenesisViewer::tab_models(const gv::PersonDetail& d) {
    section(fonts_.semibold, "Em resumo", true);
    kv("Atualizações do modelo de estabilidade", std::to_string(d.stability_updates));
    kv("Perda do modelo de estabilidade", dec(d.stability_loss, 3), 0, "Log loss das próprias previsões antes de cada atualização; 0,693 é chutar.");
    kv("Atualizações do modelo de abrigo", std::to_string(d.shelter_updates));
    kv("Rede de valor: atualizações", std::to_string(d.brain_updates));
    kv("Rede de valor: deriva dos pesos", dec(d.brain_drift, 3), 0, "Quanto os pesos da rede da pessoa se afastaram dos pesos com que nasceu.");
    section(fonts_.semibold, "\"O que eu coloco fica em pé?\"");
    muted_note("Regressão logística aprendida só com o que a pessoa colocou, viu cair ou foi ensinada. À direita aumenta a chance "
               "prevista de ficar em pé; à esquerda diminui.");
    for (const gv::Weight& w : d.stability) weight_bar(std::string(gpt::feature(w.feature)), w.value, 170, 3.0f);
    section(fonts_.semibold, "\"Quanto me molho aqui?\"");
    muted_note(std::format("Modelo linear do quanto se molha descansando num lugar, pelo que se vê dele. Erro médio {}.",
                           dec(d.shelter_wet_error, 3)));
    for (const gv::Weight& w : d.shelter_wet) weight_bar(std::string(gpt::feature(w.feature)), w.value, 170, 1.5f);
    section(fonts_.semibold, "\"Quanto frio passo aqui?\"");
    muted_note(std::format("Mesmo modelo para o frio. Erro médio {}.", dec(d.shelter_cold_error, 3)));
    for (const gv::Weight& w : d.shelter_cold) weight_bar(std::string(gpt::feature(w.feature)), w.value, 170, 1.5f);
    section(fonts_.semibold, "Hipóteses");
    muted_note("Antes de um teste a pessoa prevê o valor pela crença atual; o resultado confirma ou refuta.");
    if (d.hypotheses.empty()) muted_note("Nenhuma ainda.");
    for (const gv::HypothesisRow& h : d.hypotheses) {
        std::string text = std::format("{} de {}: previu {} ± {}", gpt::property(h.property), gpt::matter(h.matter), dec(h.predicted, 2),
                                       dec(h.predicted_sd, 2));
        if (h.state != "open") text += std::format(", viu {}", dec(h.observed, 2));
        timed_line(clock(h.formed), text, h.state == "refuted" ? kError : kInk, std::string(gpt::hypothesis_state(h.state)));
    }
}

void GenesisViewer::tab_life(const gv::PersonDetail& d) {
    section(fonts_.semibold, "Ao longo dos dias", true);
    if (d.history.size() < 2) muted_note("A série começa depois do primeiro dia completo.");
    else {
        std::vector<float> err, drift;
        for (const gv::DaySample& s : d.history) {
            err.push_back(s.belief_error);
            drift.push_back(s.brain_drift);
        }
        const float w = ImGui::GetContentRegionAvail().x;
        text_col(kMuted, "Erro médio das crenças conhecidas, por dia");
        sparkline("err", err, w, 40, kAccent, 0.0f);
        text_col(kMuted, "Deriva da rede de valor, por dia");
        sparkline("drift", drift, w, 40, 0x9C7BEA, 0.0f);
    }
    section(fonts_.semibold, "Lembranças");
    muted_note("O que marcou a pessoa, mais recente primeiro. Nada aqui foi escrito por um modelo de linguagem.");
    for (const gv::EpisodeRow& e : d.life) {
        std::string text(gpt::episode(e.kind));
        if (!e.property.empty()) text += std::format(": {} de {}", gpt::property(e.property), gpt::matter(e.matter));
        else if (!e.matter.empty()) text += std::format(": {}", gpt::matter(e.matter));
        if (e.other != gv::kNobody) text += " · " + name(e.other);
        timed_line(clock(e.tick), text, e.valence < -0.1f ? kError : kInk, std::string(gpt::provenance(e.provenance)));
    }
    if (d.life.empty()) muted_note("Nada ainda.");
}

void GenesisViewer::tab_relations(const gv::PersonDetail& d) {
    section(fonts_.semibold, "Em quem confia", true);
    muted_note("Confiança = acertos / (acertos + erros) do que cada um contou, conferido depois com o que a pessoa viveu. "
               "Começa em 50%.");
    if (d.trust.empty()) muted_note(frame_ && !frame_->social ? "Conversa desligada neste laboratório." : "Ainda não ouviu ninguém.");
    for (const gv::TrustRow& t : d.trust) {
        ImGui::PushID(t.other);
        person_link(t.other);
        score_bar("confiança", t.trust, 110, pct(t.trust), 0x5B8DEF);
        text_col(kMuted, std::format("contou a ela {} pares · ensinou {} vezes · acertos {} · erros {}", t.told_pairs, t.taught,
                                     dec(t.good - 1.0f, 0), dec(t.bad - 1.0f, 0)));
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::PopID();
    }
}

void GenesisViewer::tab_personality(const gv::PersonDetail& d) {
    section(fonts_.semibold, "Personalidade", true);
    muted_note("Barra: como está agora. Marca: o temperamento com que nasceu. A experiência move a personalidade até 0,30 em "
               "torno do temperamento; isso é desenvolvimento, não aprendizado.");
    struct T {
        const char* label;
        float now, born;
    };
    const T traits[] = {{"Abertura", d.personality.openness, d.temperament.openness},
                        {"Conscienciosidade", d.personality.conscientiousness, d.temperament.conscientiousness},
                        {"Extroversão", d.personality.extraversion, d.temperament.extraversion},
                        {"Amabilidade", d.personality.agreeableness, d.temperament.agreeableness},
                        {"Neuroticismo", d.personality.neuroticism, d.temperament.neuroticism}};
    for (const T& t : traits) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        score_bar(t.label, t.now, 150, dec(t.now, 2));
        const float w = ImGui::GetContentRegionAvail().x, x0 = p.x + 150, x1 = p.x + w - 40, cy = p.y + ImGui::GetTextLineHeight() * 0.5f;
        const float mx = x0 + (x1 - x0) * std::clamp(t.born, 0.0f, 1.0f);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(mx, cy - 7), ImVec2(mx, cy + 7), col(kInk), 2);
    }
    section(fonts_.semibold, "O que valoriza");
    muted_note("Pesos sorteados ao nascer; valoram cada resultado e não mudam.");
    score_bar("Segurança", d.safety, 150, dec(d.safety, 2));
    score_bar("Conforto", d.comfort, 150, dec(d.comfort, 2));
    score_bar("Conhecimento", d.knowledge, 150, dec(d.knowledge, 2));
    score_bar("Pertencimento", d.belonging, 150, dec(d.belonging, 2));
}

}  // namespace ase::viewer
