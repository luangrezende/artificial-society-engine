#include <algorithm>
#include <format>

#include "texts_pt.hpp"
#include "ui.hpp"
#include "viewer.hpp"

namespace ase::viewer {

using namespace ui;
using view::PersonColumn;
using view::PersonRow;

namespace {

constexpr float kRowH = 24;

std::string column_title(PersonColumn c) { return std::string(pt::column(view::kPersonColumnNames[static_cast<std::size_t>(c)])); }

std::string cell(const view::Census& c, const PersonRow& r, PersonColumn col) {
    switch (col) {
        case PersonColumn::Name: return c.name(r.id);
        case PersonColumn::Id: return std::format("#{}", r.id);
        case PersonColumn::Age: return std::format("{:.0f}", r.age);
        case PersonColumn::Generation: return std::to_string(r.generation);
        case PersonColumn::Vital:
            return r.alive() ? std::string("vivo") : std::format("{}, dia {}", r.left() ? "saiu da vila" : "morto", r.died_at / 144);
        case PersonColumn::Household: return r.home >= 0 ? std::format("casa {}", r.home) : std::string("-");
        case PersonColumn::Group:
            return r.group >= 0 && static_cast<std::size_t>(r.group) < c.groups.size() ? c.groups[static_cast<std::size_t>(r.group)] : std::string("-");
        case PersonColumn::Activity:
            return r.alive() && r.action < c.actions.size() ? std::string(pt::action(c.actions[r.action])) : std::string("-");
        case PersonColumn::Location: return std::format("{}, {}", r.x, r.y);
        case PersonColumn::Health: return std::to_string(r.health);
        case PersonColumn::Energy: return std::to_string(100 - r.fatigue);
        case PersonColumn::Hunger: return std::to_string(r.hunger);
        case PersonColumn::Thirst: return std::to_string(r.thirst);
        case PersonColumn::Mood: return std::to_string(r.happiness);
        case PersonColumn::Stress: return std::to_string(r.stress);
        case PersonColumn::Wealth: return std::to_string(r.wealth);
        case PersonColumn::Skill: return std::to_string(r.best_skill);
        case PersonColumn::Ties: return std::to_string(r.ties);
        case PersonColumn::Friends: return std::to_string(r.friends);
        case PersonColumn::Hostile: return std::to_string(r.hostile);
        case PersonColumn::Memories: return std::to_string(r.memories);
        case PersonColumn::Places: return std::to_string(r.places);
        case PersonColumn::Decisions: return std::to_string(r.decisions);
        case PersonColumn::Learning: return r.brain_updates ? std::format("{} passos", r.brain_updates) : std::string("-");
        case PersonColumn::Cognition:
            return r.last_source < view::kSourceNames.size() ? std::string(pt::source(view::kSourceNames[r.last_source])) : std::string("-");
        case PersonColumn::Count: break;
    }
    return {};
}

std::uint32_t cell_ink(const PersonRow& r, PersonColumn col) {
    auto urgent = [](std::uint8_t v) { return v >= 80 ? kError : v >= 60 ? kWarnInk : kInk; };
    switch (col) {
        case PersonColumn::Health: return r.health < 30 ? kError : r.health < 60 ? kWarnInk : kInk;
        case PersonColumn::Hunger: return urgent(r.hunger);
        case PersonColumn::Thirst: return urgent(r.thirst);
        case PersonColumn::Energy: return urgent(r.fatigue);
        case PersonColumn::Stress: return urgent(r.stress);
        case PersonColumn::Vital: return r.alive() ? kInk : kMuted;
        case PersonColumn::Hostile: return r.hostile ? kError : kInk;
        default: return kInk;
    }
}

}  // namespace

void Viewer::refresh_query() {
    if (!census_) return;
    const double now = ImGui::GetTime();
    if (query_dirty_at_ >= 0 && now - query_dirty_at_ > 0.15) {
        query_.filter.text = search_;
        query_dirty_at_ = -1;
    }
    if (census_ == requested_census_ && query_ == requested_query_) return;
    worker_.request(census_, query_);
    requested_census_ = census_;
    requested_query_ = query_;
}

void Viewer::population_filters(bool wide) {
    auto& fl = query_.filter;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 4));
    const float w = wide ? 150.0f : (ImGui::GetContentRegionAvail().x - 6) * 0.5f;

    int vital = fl.vital == view::PopulationFilter::Alive ? 0 : fl.vital == view::PopulationFilter::Dead ? 1 : 2;
    if (segmented("vital", {"Vivos", "Mortos", "Todos"}, vital, 28)) {
        fl.vital = vital == 0 ? view::PopulationFilter::Alive : vital == 1 ? view::PopulationFilter::Dead
                                                                             : static_cast<std::uint8_t>(view::PopulationFilter::Alive | view::PopulationFilter::Dead);
    }
    if (wide) ImGui::SameLine(0, 12);
    ImGui::Checkbox("Necessidade crítica", &fl.critical);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Alguma necessidade em 80 ou mais, ou saúde abaixo de 30.");
    ImGui::SameLine(0, 10);
    ImGui::Checkbox("Grávida", &fl.pregnant);

    auto combo = [&](const char* id, const char* label, std::int32_t& value, const std::vector<std::string>& items, bool same_line) {
        if (same_line) ImGui::SameLine(0, 6);
        ImGui::SetNextItemWidth(w);
        const std::string preview = value >= 0 && static_cast<std::size_t>(value) < items.size() ? items[static_cast<std::size_t>(value)] : label;
        if (ImGui::BeginCombo(id, preview.c_str())) {
            if (ImGui::Selectable(label, value < 0)) value = -1;
            for (std::size_t i = 0; i < items.size(); ++i)
                if (ImGui::Selectable(std::format("{}##{}", items[i], i).c_str(), value == static_cast<std::int32_t>(i))) value = static_cast<std::int32_t>(i);
            ImGui::EndCombo();
        }
    };
    std::vector<std::string> actions, groups, gens, sources;
    if (census_) {
        for (const auto& a : census_->actions) actions.emplace_back(pt::action(a));
        groups = census_->groups;
        std::uint16_t max_gen = 0;
        for (const auto& r : census_->rows) max_gen = std::max(max_gen, r.generation);
        for (int g = 0; g <= max_gen; ++g) gens.push_back(g == 0 ? std::string("Fundadores") : std::format("Geração {}", g));
    }
    for (const auto s : view::kSourceNames) sources.emplace_back(pt::source(s));
    combo("##gen", "Qualquer geração", fl.generation, gens, false);
    combo("##act", "Qualquer atividade", fl.action, actions, true);
    combo("##grp", "Qualquer grupo", fl.group, groups, wide);
    combo("##src", "Qualquer mecanismo", fl.source, sources, true);

    if (wide) ImGui::SameLine(0, 6);
    ImGui::SetNextItemWidth(w);
    std::string stages;
    for (std::size_t i = 0; i < view::kStageNames.size(); ++i)
        if (fl.stages & (1u << i)) stages += (stages.empty() ? "" : ", ") + std::string(pt::stage(view::kStageNames[i]));
    if (ImGui::BeginCombo("##stage", fl.stages == 0x0F ? "Todas as fases" : stages.empty() ? "Nenhuma fase" : stages.c_str())) {
        for (std::size_t i = 0; i < view::kStageNames.size(); ++i) {
            bool on = fl.stages & (1u << i);
            if (ImGui::Checkbox(std::string(pt::stage(view::kStageNames[i])).c_str(), &on)) fl.stages ^= static_cast<std::uint8_t>(1u << i);
        }
        ImGui::EndCombo();
    }

    ImGui::PopStyleVar();
}

int Viewer::active_filters() const {
    const auto& fl = query_.filter;
    const view::PopulationFilter none;
    return (fl.vital != none.vital) + (fl.stages != none.stages) + (fl.generation >= 0) + (fl.household >= 0) + (fl.group >= 0) +
           (fl.action >= 0) + (fl.source >= 0) + fl.critical + fl.pregnant + fl.region + !fl.text.empty();
}

// Chips for the filters set from elsewhere (map region, a household), each removable, plus one clear-all.
void Viewer::filter_chips() {
    auto& fl = query_.filter;
    bool first = true;
    auto removable = [&](const std::string& label, auto clear) {
        if (!first) ImGui::SameLine(0, 6);
        first = false;
        ImGui::PushID(label.c_str());
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        const float h = ts.y + 6;
        if (ImGui::InvisibleButton("chip", ImVec2(ts.x + 30, h))) clear();
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + ts.x + 30, p.y + h), col(hov ? kHover : kAccentBg), 4);
        dl->AddText(ImVec2(p.x + 8, p.y + 3), col(kAccentInk), label.c_str());
        draw_icon(dl, Icon::Close, ImVec2(p.x + ts.x + 19, p.y + h * 0.5f), col(kAccentInk));
        if (hov) ImGui::SetTooltip("Remover este filtro");
        ImGui::PopID();
    };
    if (fl.household >= 0) removable(std::format("casa {}", fl.household), [&] { fl.household = -1; });
    if (fl.region) removable(std::format("região ({}, {}) a ({}, {})", fl.x0, fl.y0, fl.x1, fl.y1), [&] { fl.region = false; });
    if (active_filters() > 0) {
        if (!first) ImGui::SameLine(0, 8);
        if (text_button("Limpar filtros", false, 24)) {
            fl = {};
            search_[0] = 0;
            query_dirty_at_ = -1;
        }
    }
}

void Viewer::population_panel(const view::Frame& f, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
    ImGui::BeginChild("population", size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const auto result = worker_.result();
    headline(fonts_.semibold, 0, "População");
    ImGui::SameLine(0, 8);
    if (result) text_col(kMuted, std::format("{} de {}", thousands(static_cast<std::int64_t>(result->ids.size())),
                                             thousands(static_cast<std::int64_t>(result->census->rows.size()))));
    const float right = ImGui::GetWindowContentRegionMax().x;
    ImGui::SameLine(right - 58);
    if (icon_button("table", Icon::Grid, "Abrir a tabela completa", false, center_ == Center::Population, 28)) center_ = Center::Population;
    ImGui::SameLine(0, 2);
    if (icon_button("hide_left", Icon::Back, "Recolher (Ctrl+1)", false, false, 28)) prefs_.left_open = false;

    if (focus_search_) {
        ImGui::SetKeyboardFocusHere();
        focus_search_ = false;
    }
    const int n = active_filters() - !query_.filter.text.empty();
    const std::string ftxt = n ? std::format("Filtros {}", n) : std::string("Filtros");
    const float fw = text_button_width(ftxt.c_str()) - 8;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - fw - 6);
    if (ImGui::InputTextWithHint("##search", "Nome ou #id  (Ctrl+F)", search_, sizeof search_)) query_dirty_at_ = ImGui::GetTime();
    ImGui::SameLine(0, 6);
    if (text_button(ftxt.c_str(), n > 0 && !filters_open_, ImGui::GetFrameHeight(), false, fw)) filters_open_ = !filters_open_;
    if (filters_open_) {
        ImGui::Dummy(ImVec2(0, 2));
        population_filters(false);
    }
    filter_chips();

    ImGui::Dummy(ImVec2(0, 2));
    ImGui::AlignTextToFramePadding();
    text_col(kMuted, "Ordem");
    ImGui::SameLine(0, 8);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 6);
    if (ImGui::BeginCombo("##sort", column_title(query_.sort).c_str())) {
        for (std::size_t i = 0; i < view::kPersonColumnCount; ++i)
            if (ImGui::Selectable(column_title(static_cast<PersonColumn>(i)).c_str(), query_.sort == static_cast<PersonColumn>(i)))
                query_.sort = static_cast<PersonColumn>(i);
        ImGui::EndCombo();
    }
    ImGui::SameLine(0, 6);
    if (icon_button("dir", query_.descending ? Icon::Chevron : Icon::ChevronUp, query_.descending ? "Decrescente" : "Crescente", false, false,
                    ImGui::GetFrameHeight()))
        query_.descending = !query_.descending;
    const ImVec2 lp = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(lp.x, lp.y + 2), ImVec2(lp.x + ImGui::GetContentRegionAvail().x, lp.y + 2), col(kLine));
    ImGui::Dummy(ImVec2(0, 6));
    population_list(f);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void Viewer::population_list(const view::Frame& f) {
    const auto result = worker_.result();
    if (!census_ || !result) {
        text_col(kMuted, "Lendo a população");
        return;
    }
    const view::Census& c = *result->census;
    ImGui::BeginChild("plist", ImVec2(0, 0));
    auto row = [&](std::uint32_t id, const char* scope) {
        if (id >= c.rows.size()) return;
        const PersonRow& r = c.rows[id];
        ImGui::PushID(scope);
        ImGui::PushID(static_cast<int>(id));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const bool sel = static_cast<std::int32_t>(id) == selected_;
        const bool marked = std::ranges::find(marked_, static_cast<std::int32_t>(id)) != marked_.end();
        if (ImGui::InvisibleButton("row", ImVec2(w, kRowH))) {
            if (ImGui::GetIO().KeyCtrl) toggle_mark(static_cast<std::int32_t>(id));
            else select(static_cast<std::int32_t>(id));
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) locate(static_cast<std::int32_t>(id));
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (sel) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH), col(kAccentBg), 4);
        else if (hov) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kRowH), col(kPill), 4);
        if (marked) dl->AddRectFilled(ImVec2(p.x, p.y + 4), ImVec2(p.x + 3, p.y + kRowH - 4), col(kAccent), 1);
        const std::uint32_t dot = !r.alive() ? 0xB7BDB9
                                  : static_cast<std::size_t>(id) < style_.layer.size() && style_.agents == AgentColor::Layer
                                      ? style_.layer[id] & 0xFFFFFF
                                      : activity_rgb(r.action < c.actions.size() ? c.actions[r.action] : std::string());
        dl->AddCircleFilled(ImVec2(p.x + 12, p.y + kRowH * 0.5f), 4.5f, col(dot));
        const float ty = p.y + (kRowH - ImGui::GetTextLineHeight()) * 0.5f;
        const std::string nm = c.name(id);
        dl->AddText(ImVec2(p.x + 24, ty), col(r.alive() ? kInk : kMuted), nm.c_str());
        float x = p.x + 28 + ImGui::CalcTextSize(nm.c_str()).x;
        const std::string age = std::format("{:.0f}", r.age);
        dl->AddText(ImVec2(x, ty), col(kMuted), age.c_str());
        x += ImGui::CalcTextSize(age.c_str()).x + 6;
        if (is_favorite(static_cast<std::int32_t>(id))) {
            draw_icon(dl, Icon::StarFilled, ImVec2(x + 6, p.y + kRowH * 0.5f), col(0xD99A1E));
            x += 16;
        }
        if (r.flags & PersonRow::Critical) dl->AddCircleFilled(ImVec2(x + 4, p.y + kRowH * 0.5f), 3.5f, col(kError));
        const std::string act = r.alive() ? (r.action < c.actions.size() ? std::string(pt::action(c.actions[r.action])) : std::string())
                                          : std::format("{}, dia {}", r.left() ? "saiu da vila" : "morto", r.died_at / 144);
        const float aw = ImGui::CalcTextSize(act.c_str()).x;
        if (p.x + w - aw - 6 > x + 20) dl->AddText(ImVec2(p.x + w - aw - 6, ty), col(kMuted), act.c_str());
        if (hov) {
            ImGui::SetTooltip("%s (#%u), %.0f anos\nSaúde %u · fome %u · sede %u · cansaço %u\nLaços %u · amizades %u · decisões %u\n"
                              "Clique: inspecionar · Ctrl+clique: comparar · duplo clique: localizar no mapa",
                              nm.c_str(), id, r.age, r.health, r.hunger, r.thirst, r.fatigue, r.ties, r.friends, r.decisions);
        }
        if (ImGui::BeginPopupContextItem("ctx")) {
            const auto aid = static_cast<std::int32_t>(id);
            if (ImGui::MenuItem("Inspecionar")) select(aid);
            if (ImGui::MenuItem("Localizar no mapa")) locate(aid);
            if (ImGui::MenuItem(marked ? "Tirar da comparação" : "Comparar")) toggle_mark(aid);
            if (ImGui::MenuItem(std::ranges::find(pinned_, aid) != pinned_.end() ? "Desafixar" : "Fixar no topo")) toggle_pin(aid);
            if (ImGui::MenuItem(is_favorite(aid) ? "Tirar dos favoritos" : "Favoritar")) toggle_favorite(aid);
            if (r.home >= 0 && ImGui::MenuItem("Mostrar a mesma casa")) query_.filter.household = r.home;
            ImGui::EndPopup();
        }
        ImGui::PopID();
        ImGui::PopID();
    };
    auto group = [&](const char* title, const std::vector<std::uint32_t>& ids, const char* scope) {
        if (ids.empty()) return;
        text_col(kMuted, std::format("{} ({})", title, ids.size()));
        for (const auto id : ids) row(id, scope);
        ImGui::Dummy(ImVec2(0, 4));
    };
    std::vector<std::uint32_t> pinned(pinned_.begin(), pinned_.end());
    group("Fixados", pinned, "pin");
    std::vector<std::uint32_t> favorites;
    for (const auto id : prefs_.favorites)
        if (std::ranges::find(pinned_, static_cast<std::int32_t>(id)) == pinned_.end()) favorites.push_back(id);
    group("Favoritos", favorites, "fav");

    const auto& ids = result->ids;
    if (!pinned.empty() || !favorites.empty()) text_col(kMuted, std::format("Resultado ({})", thousands(static_cast<std::int64_t>(ids.size()))));
    if (ids.empty()) text_col(kMuted, "Ninguém passa nos filtros.");
    const float start = ImGui::GetCursorPosY();
    if (scroll_to_selected_ && selected_ >= 0) {
        if (const auto it = std::ranges::find(ids, static_cast<std::uint32_t>(selected_)); it != ids.end()) {
            const float y = start + static_cast<float>(it - ids.begin()) * (kRowH + ImGui::GetStyle().ItemSpacing.y);
            if (y < ImGui::GetScrollY() || y > ImGui::GetScrollY() + ImGui::GetWindowHeight() - kRowH) ImGui::SetScrollY(y - ImGui::GetWindowHeight() * 0.4f);
        }
        scroll_to_selected_ = false;
    }
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(ids.size()), kRowH + ImGui::GetStyle().ItemSpacing.y);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) row(ids[static_cast<std::size_t>(i)], "all");
    ImGui::EndChild();
    (void)f;
}

void Viewer::population_table() {
    ImGui::SetCursorPos(ImVec2(12, 8));
    const auto result = worker_.result();
    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(280);
    if (ImGui::InputTextWithHint("##tsearch", "Buscar por nome ou #id", search_, sizeof search_)) query_dirty_at_ = ImGui::GetTime();
    ImGui::SameLine(0, 8);
    if (text_button("Colunas", false, 28)) ImGui::OpenPopup("columns");
    if (ImGui::BeginPopup("columns")) {
        for (std::size_t i = 0; i < view::kPersonColumnCount; ++i) {
            if (i == 0) continue;
            bool on = prefs_.columns[i];
            if (ImGui::Checkbox(column_title(static_cast<PersonColumn>(i)).c_str(), &on)) prefs_.columns[i] = on;
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine(0, 12);
    if (result) {
        text_col(kMuted, std::format("{} de {} pessoas · consulta {} ms", thousands(static_cast<std::int64_t>(result->ids.size())),
                                     thousands(static_cast<std::int64_t>(result->census->rows.size())), dec(result->ms, 1)));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Filtro e ordenação rodam numa thread do viewer sobre o censo publicado; a simulação não espera.");
    }
    population_filters(true);
    filter_chips();
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 4));
    if (!census_ || !result) {
        ImGui::SetCursorPosX(12);
        text_col(kMuted, "Lendo a população");
        return;
    }
    const view::Census& c = *result->census;
    std::vector<PersonColumn> cols{PersonColumn::Name};
    for (std::size_t i = 1; i < view::kPersonColumnCount; ++i)
        if (prefs_.columns[i]) cols.push_back(static_cast<PersonColumn>(i));
    const ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable | ImGuiTableFlags_ScrollX |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, vec(kPill, 0.6f));
    if (ImGui::BeginTable("people", static_cast<int>(cols.size()), flags, ImGui::GetContentRegionAvail())) {
        ImGui::TableSetupScrollFreeze(1, 1);
        for (const auto cc : cols) {
            ImGuiTableColumnFlags cf = cc == PersonColumn::Name ? ImGuiTableColumnFlags_NoHide : 0;
            if (cc == query_.sort) cf |= ImGuiTableColumnFlags_DefaultSort | (query_.descending ? ImGuiTableColumnFlags_PreferSortDescending : 0);
            ImGui::TableSetupColumn(column_title(cc).c_str(), cf, cc == PersonColumn::Name ? 170.0f : 0.0f, static_cast<ImGuiID>(cc));
        }
        ImGui::TableHeadersRow();
        if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsDirty) {
            if (specs->SpecsCount > 0) {
                query_.sort = static_cast<PersonColumn>(specs->Specs[0].ColumnUserID);
                query_.descending = specs->Specs[0].SortDirection == ImGuiSortDirection_Descending;
            }
            specs->SpecsDirty = false;
        }
        const auto& ids = result->ids;
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(ids.size()));
        while (clip.Step()) {
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto id = ids[static_cast<std::size_t>(i)];
                const PersonRow& r = c.rows[id];
                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(id));
                for (std::size_t k = 0; k < cols.size(); ++k) {
                    ImGui::TableSetColumnIndex(static_cast<int>(k));
                    const std::string t = cell(c, r, cols[k]);
                    if (k == 0) {
                        const bool sel = static_cast<std::int32_t>(id) == selected_ ||
                                         std::ranges::find(marked_, static_cast<std::int32_t>(id)) != marked_.end();
                        ImGui::PushStyleColor(ImGuiCol_Text, vec(r.alive() ? kInk : kMuted));
                        if (ImGui::Selectable(t.c_str(), sel, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                            if (ImGui::GetIO().KeyCtrl) toggle_mark(static_cast<std::int32_t>(id));
                            else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) locate(static_cast<std::int32_t>(id));
                            else select(static_cast<std::int32_t>(id));
                        }
                        ImGui::PopStyleColor();
                        if (ImGui::BeginPopupContextItem("ctx")) {
                            const auto aid = static_cast<std::int32_t>(id);
                            if (ImGui::MenuItem("Localizar no mapa")) locate(aid);
                            if (ImGui::MenuItem("Comparar")) toggle_mark(aid);
                            if (ImGui::MenuItem("Fixar no topo")) toggle_pin(aid);
                            if (ImGui::MenuItem(is_favorite(aid) ? "Tirar dos favoritos" : "Favoritar")) toggle_favorite(aid);
                            ImGui::EndPopup();
                        }
                    } else {
                        text_col(cell_ink(r, cols[k]), t);
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleColor();
}

}  // namespace ase::viewer
