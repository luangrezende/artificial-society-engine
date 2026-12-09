#include <algorithm>
#include <format>

#include "texts_pt.hpp"
#include "ui.hpp"
#include "viewer.hpp"

namespace ase::viewer {

using namespace ui;

std::string Viewer::event_text(const view::TimelineItem& it) const {
    auto text = pt::event(it.kind, name(it.a), it.b >= 0 ? name(it.b) : std::string(), it.note);
    if (text.empty()) {
        text = name(it.a) + ": " + it.kind;
        if (!it.resource.empty()) text += std::format(" ({} {})", it.amount, pt::resource(it.resource));
        if (!it.note.empty()) text += " · " + it.note;
    }
    if (it.repeats > 1) text += std::format("  ×{}", it.repeats);
    return text;
}

void Viewer::timeline_item(const view::TimelineItem& it, int today, bool with_people) {
    ImGui::PushID(static_cast<int>(it.seq & 0x7FFFFFFF));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float lh = ImGui::GetTextLineHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(ImVec2(p.x + 5, p.y + lh * 0.5f), 4, col(category_rgb(it.category)));
    ImGui::Dummy(ImVec2(12, lh));
    ImGui::SameLine(0, 4);
    text_col(kMuted, when(it.tick, today));
    ImGui::SameLine(0, 8);
    const std::string text = event_text(it);
    text_col(it.vital ? kInk : kSoft, text);
    if (ImGui::IsItemHovered()) {
        std::string tip = std::format("{} · tick {}", pt::category(view::kCategoryNames[static_cast<std::size_t>(it.category)]), it.tick);
        if (it.repeats > 1) tip += std::format("\n{} vezes seguidas até o tick {}", it.repeats, it.last_tick);
        tip += std::format("\nLocal ({}, {}) · clique para ver no mapa", it.x, it.y);
        ImGui::SetTooltip("%s", tip.c_str());
    }
    if (ImGui::IsItemClicked()) {
        center_ = Center::World;
        if (it.a >= 0) select(it.a);
        diorama_.look_at(it.x, it.y, true);
    }
    if (with_people) {
        for (const auto who : {it.a, it.b}) {
            if (who < 0 || who == selected_) continue;
            ImGui::SameLine(0, 10);
            person_link(who, name(who), kAccentInk);
        }
    }
    ImGui::PopID();
}

void Viewer::timeline_panel(const view::Frame& f, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));
    ImGui::BeginChild("timeline", size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const auto page = host_->timeline();
    auto restart = [this] {
        timeline_query_.before_seq = UINT64_MAX;
        timeline_pages_.clear();
    };
    constexpr auto kCats = static_cast<std::size_t>(view::EventCategory::Count);
    const std::uint32_t all = (1u << kCats) - 1;
    const bool types_changed = (timeline_query_.categories & all) != kTimelineDefault;
    const int n = types_changed + timeline_selected_only_ + !timeline_query_.fold_repeats;
    const std::string ftxt = n ? std::format("Filtros {}", n) : std::string("Filtros");
    const float fw = text_button_width(ftxt.c_str()) - 8;

    headline(fonts_.semibold, 0, "Linha do tempo");
    if (page) {
        ImGui::SameLine(0, 8);
        text_col(kMuted, std::format("{} eventos", thousands(static_cast<std::int64_t>(page->recorded))));
    }
    const float right = ImGui::GetWindowContentRegionMax().x;
    const float search_w = std::clamp(right * 0.35f, 140.0f, 300.0f);
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12, right - 26 - 6 - fw - 6 - search_w));
    ImGui::SetNextItemWidth(search_w);
    if (ImGui::InputTextWithHint("##tlsearch", "Buscar evento ou nome", timeline_search_, sizeof timeline_search_)) restart();
    ImGui::SameLine(0, 6);
    if (text_button(ftxt.c_str(), n > 0 && !timeline_filters_open_, ImGui::GetFrameHeight(), false, fw)) timeline_filters_open_ = !timeline_filters_open_;
    ImGui::SameLine(right - 26);
    if (icon_button("hide_bottom", Icon::Chevron, "Recolher (Ctrl+3)", false, false, 26)) prefs_.bottom_open = false;

    if (timeline_filters_open_) {
        const float x0 = ImGui::GetCursorPosX();
        float x = x0;
        auto flow = [&](float w) {
            if (x > x0 && x + w > right) x = x0;
            else if (x > x0) ImGui::SameLine(x);
            x += w + 6;
        };
        for (std::size_t i = 0; i < kCats; ++i) {
            const auto bit = 1u << i;
            const bool on = timeline_query_.categories & bit;
            std::string label(pt::category(view::kCategoryNames[i]));
            if (page) label += std::format(" {}", thousands(static_cast<std::int64_t>(page->totals[i])));
            const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
            flow(ts.x + 24);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::InvisibleButton("cat", ImVec2(ts.x + 24, ts.y + 6))) {
                timeline_query_.categories ^= bit;
                restart();
            }
            const bool hov = ImGui::IsItemHovered();
            if (hov) ImGui::SetTooltip("%s\nNúmero = eventos registrados no histórico deste mundo.", on ? "Clique para esconder" : "Clique para mostrar");
            ImGui::PopID();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + ts.x + 24, p.y + ts.y + 6), col(on ? kAccentBg : hov ? kHover : kPill), 4);
            dl->AddCircleFilled(ImVec2(p.x + 9, p.y + (ts.y + 6) * 0.5f), 4, col(category_rgb(static_cast<view::EventCategory>(i)), on ? 1.0f : 0.35f));
            dl->AddText(ImVec2(p.x + 17, p.y + 3), col(on ? kInk : kMuted), label.c_str());
        }
        flow(ImGui::CalcTextSize("Só a pessoa selecionada").x + ImGui::GetFrameHeight() + 8);
        if (ImGui::Checkbox("Só a pessoa selecionada", &timeline_selected_only_)) restart();
        flow(ImGui::CalcTextSize("Agrupar repetições").x + ImGui::GetFrameHeight() + 8);
        ImGui::Checkbox("Agrupar repetições", &timeline_query_.fold_repeats);
        text_col(kMuted, "Convívio e Falhas começam escondidos: são a maioria dos eventos.");
    } else if (n > 0) {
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
        if (types_changed)
            removable(std::format("tipos: {} de {}", std::popcount(timeline_query_.categories & all), kCats), [&] {
                timeline_query_.categories = kTimelineDefault;
                restart();
            });
        if (timeline_selected_only_)
            removable(selected_ >= 0 ? "só " + name(selected_) : std::string("só a pessoa selecionada"), [&] {
                timeline_selected_only_ = false;
                restart();
            });
        if (!timeline_query_.fold_repeats) removable("repetições separadas", [&] { timeline_query_.fold_repeats = true; });
    }

    if (!page) {
        text_col(kMuted, "Lendo a crônica");
    } else if (timeline_selected_only_ && selected_ < 0) {
        text_col(kMuted, "Selecione alguém para ver só os eventos dessa pessoa.");
    } else {
        ImGui::Dummy(ImVec2(0, 2));
        ImGui::BeginChild("tl_items", ImVec2(0, 0));
        if (page->items.empty()) text_col(kMuted, "Nenhum evento com esses filtros.");
        std::int64_t shown_day = -1;
        for (const auto& it : page->items) {
            const auto day = static_cast<std::int64_t>(it.tick / 144);
            if (day != shown_day) {
                shown_day = day;
                ImGui::Dummy(ImVec2(0, 2));
                ImGui::PushFont(fonts_.semibold, 0);
                text_col(kSoft, day == f.day ? std::format("Hoje · dia {}", day) : std::format("Dia {}", day));
                ImGui::PopFont();
            }
            timeline_item(it, static_cast<int>(day), true);
        }
        if (page->evicted)
            text_col(kMuted, std::format("A rotina antes do dia {} já saiu da memória; nascimentos, mortes e casais ficam.", page->oldest_kept_tick / 144));
        if (!timeline_pages_.empty()) {
            if (text_button("Mais novos", false, 24)) {
                timeline_query_.before_seq = timeline_pages_.back();
                timeline_pages_.pop_back();
            }
            ImGui::SameLine(0, 4);
        }
        if (page->more && !page->items.empty() && text_button("Mais antigos", false, 24)) {
            timeline_pages_.push_back(timeline_query_.before_seq);
            timeline_query_.before_seq = page->items.back().seq;
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

}  // namespace ase::viewer
