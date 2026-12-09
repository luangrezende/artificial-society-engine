#pragma once

// Drawing helpers and the palette shared by every panel of the viewer. Colours are variables so the theme can
// switch between light and dark at run time.

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include <imgui.h>

#include "ase/host.hpp"
#include "texts_pt.hpp"

namespace ase::viewer::ui {

inline std::uint32_t kInk = 0x111827, kMuted = 0x6B7280, kSoft = 0x374151, kStage = 0xE5E7EB, kPill = 0xF3F4F6,
                        kSheet = 0xF9FAFB, kLine = 0xECEEF1, kAccent = 0x2563EB, kAccentInk = 0x1D4ED8, kAccentBg = 0xEEF3FF,
                        kWarnBg = 0xFFF7E6, kWarnInk = 0x92400E, kChipBg = 0xF3F4F6, kChipInk = 0x374151, kError = 0xDC2626,
                        kErrorBg = 0xFEF2F2, kOk = 0x16A34A;
inline std::uint32_t kSurface = 0xFFFFFF, kHover = 0xE9EBEF, kTrack = 0xECEEF1, kBorder = 0xDDE0E5, kBorderHover = 0xB9BEC7,
                     kCanvas = 0xF1F2F4;
inline constexpr float kCtl = 44;     // control height, also the minimum touch target
inline constexpr float kSmall = 15;   // helper and badge text
inline constexpr double kSpeeds[] = {1.0, 6.0, 36.0, 0.0};

inline ImU32 col(std::uint32_t h, float a = 1.0f) {
    return IM_COL32((h >> 16) & 0xFF, (h >> 8) & 0xFF, h & 0xFF, static_cast<int>(a * 255));
}
inline ImVec4 vec(std::uint32_t h, float a = 1.0f) { return ImGui::ColorConvertU32ToFloat4(col(h, a)); }

inline std::string hhmm(std::uint64_t tick) {
    const auto minute = (tick % 144) * 10;
    return std::format("{:02}:{:02}", minute / 60, minute % 60);
}

inline std::string dec(double v, int digits = 2) {
    auto s = std::format("{:.{}f}", v, digits);
    std::ranges::replace(s, '.', ',');
    return s;
}

inline std::string signed_dec(double v, int digits = 2) { return (v >= 0 ? "+" : "") + dec(v, digits); }

inline std::string thousands(std::int64_t v) {
    auto s = std::to_string(v < 0 ? -v : v);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<std::size_t>(i), ".");
    return v < 0 ? "-" + s : s;
}

inline std::string editable(double v) {
    auto s = std::format("{:g}", v);
    std::ranges::replace(s, '.', ',');
    return s;
}

// For reading, not editing: whole numbers get thousands separators.
inline std::string number(double v) {
    if (std::abs(v) < 1e15 && v == std::floor(v)) return thousands(static_cast<std::int64_t>(v));
    return editable(v);
}

inline void text_col(std::uint32_t c, const std::string& s) {
    ImGui::PushStyleColor(ImGuiCol_Text, vec(c));
    ImGui::TextUnformatted(s.c_str());
    ImGui::PopStyleColor();
}

inline void wrapped_col(std::uint32_t c, const std::string& s) {
    ImGui::PushStyleColor(ImGuiCol_Text, vec(c));
    ImGui::TextWrapped("%s", s.c_str());
    ImGui::PopStyleColor();
}

// Continues the current row so that an item `w` wide ends at the right edge of the content region.
inline void align_right(float w) {
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w));
}

// A null font keeps the current one; a zero size keeps the current size.
inline ImVec2 measure(ImFont* font, float size, const std::string& s) {
    ImGui::PushFont(font, size);
    const ImVec2 v = ImGui::CalcTextSize(s.c_str());
    ImGui::PopFont();
    return v;
}

inline float ascent(ImFont* font, float size) {
    ImGui::PushFont(font, size);
    const float a = ImGui::GetFontBaked()->Ascent;
    ImGui::PopFont();
    return a;
}

// Text as an item of its own at a screen position, so rows of mixed widgets share one vertical centre.
inline void text_at(ImVec2 pos, ImFont* font, float size, std::uint32_t c, const std::string& s, float alpha = 1.0f) {
    ImGui::PushFont(font, size);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImGui::CalcTextSize(s.c_str()));
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, col(c, alpha), s.c_str());
    ImGui::PopFont();
}

struct Row {
    float x, y, h = kCtl;
    // Screen position for the next item `w` by `ih`, centred on the row; moves past it and `gap`.
    ImVec2 next(float w, float ih, float gap = 8) {
        const ImVec2 p(x, std::floor(y + (h - ih) * 0.5f));
        x += w + gap;
        return p;
    }
};

enum class Icon { Play, Pause, Gear, Console, Panel, Plus, Minus, Rotate, Fit, Close, Names, Check, Chevron, ChevronUp,
                  Target, Region, Star, StarFilled, Back, Forward, Expand, Theme, Save, Grid, Pin, More, Layers, Chronicle, Weather };

inline void draw_icon(ImDrawList* dl, Icon icon, ImVec2 c, ImU32 ink) {
    const float t = 1.7f;
    switch (icon) {
        case Icon::Play: dl->AddTriangleFilled(ImVec2(c.x - 4, c.y - 7), ImVec2(c.x + 7, c.y), ImVec2(c.x - 4, c.y + 7), ink); break;
        case Icon::Pause:
            dl->AddRectFilled(ImVec2(c.x - 6, c.y - 7), ImVec2(c.x - 2, c.y + 7), ink, 1);
            dl->AddRectFilled(ImVec2(c.x + 2, c.y - 7), ImVec2(c.x + 6, c.y + 7), ink, 1);
            break;
        case Icon::Gear:
            dl->AddCircle(c, 3.2f, ink, 0, t);
            for (int i = 0; i < 8; ++i) {
                const float a = 3.14159f / 4 * static_cast<float>(i);
                dl->AddLine(ImVec2(c.x + std::cos(a) * 5.5f, c.y + std::sin(a) * 5.5f), ImVec2(c.x + std::cos(a) * 8, c.y + std::sin(a) * 8), ink, t);
            }
            break;
        case Icon::Console:
            dl->AddRect(ImVec2(c.x - 8, c.y - 7), ImVec2(c.x + 8, c.y + 7), ink, 2, 0, t);
            dl->AddLine(ImVec2(c.x - 4, c.y - 2), ImVec2(c.x - 1, c.y + 0.5f), ink, t);
            dl->AddLine(ImVec2(c.x - 1, c.y + 0.5f), ImVec2(c.x - 4, c.y + 3), ink, t);
            dl->AddLine(ImVec2(c.x + 1, c.y + 3.5f), ImVec2(c.x + 5, c.y + 3.5f), ink, t);
            break;
        case Icon::Panel:
            dl->AddRect(ImVec2(c.x - 8, c.y - 7), ImVec2(c.x + 8, c.y + 7), ink, 2, 0, t);
            dl->AddLine(ImVec2(c.x + 3, c.y - 7), ImVec2(c.x + 3, c.y + 7), ink, t);
            break;
        case Icon::Plus:
            dl->AddLine(ImVec2(c.x - 6, c.y), ImVec2(c.x + 6, c.y), ink, t);
            dl->AddLine(ImVec2(c.x, c.y - 6), ImVec2(c.x, c.y + 6), ink, t);
            break;
        case Icon::Minus: dl->AddLine(ImVec2(c.x - 6, c.y), ImVec2(c.x + 6, c.y), ink, t); break;
        case Icon::Rotate:
            dl->PathArcTo(c, 6.5f, 3.14159f * 0.15f, 3.14159f * 1.75f, 16);
            dl->PathStroke(ink, 0, t);
            dl->AddTriangleFilled(ImVec2(c.x + 6.5f, c.y - 7.5f), ImVec2(c.x + 7.5f, c.y - 1.5f), ImVec2(c.x + 2, c.y - 3), ink);
            break;
        case Icon::Fit:
            for (int sx : {-1, 1})
                for (int sy : {-1, 1}) {
                    const float fx = static_cast<float>(sx), fy = static_cast<float>(sy);
                    const ImVec2 k(c.x + 7.0f * fx, c.y + 7.0f * fy);
                    dl->AddLine(k, ImVec2(k.x - 4.0f * fx, k.y), ink, t);
                    dl->AddLine(k, ImVec2(k.x, k.y - 4.0f * fy), ink, t);
                }
            break;
        case Icon::Close:
            dl->AddLine(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), ink, t);
            dl->AddLine(ImVec2(c.x + 6, c.y - 6), ImVec2(c.x - 6, c.y + 6), ink, t);
            break;
        case Icon::Names:
            dl->AddRect(ImVec2(c.x - 8, c.y - 5), ImVec2(c.x + 8, c.y + 5), ink, 5, 0, t);
            dl->AddLine(ImVec2(c.x - 4, c.y), ImVec2(c.x + 4, c.y), ink, t);
            break;
        case Icon::Check: {
            const ImVec2 pts[] = {ImVec2(c.x - 5, c.y), ImVec2(c.x - 1.5f, c.y + 3.5f), ImVec2(c.x + 5, c.y - 4)};
            dl->AddPolyline(pts, 3, ink, 0, 2.0f);
            break;
        }
        case Icon::Target:
            dl->AddCircle(c, 6.5f, ink, 0, t);
            dl->AddCircleFilled(c, 2.2f, ink);
            for (const float d : {-1.0f, 1.0f}) {
                dl->AddLine(ImVec2(c.x + 6.5f * d, c.y), ImVec2(c.x + 9.5f * d, c.y), ink, t);
                dl->AddLine(ImVec2(c.x, c.y + 6.5f * d), ImVec2(c.x, c.y + 9.5f * d), ink, t);
            }
            break;
        case Icon::Region:
            for (int i = 0; i < 4; ++i) {
                const float o = -7.0f + 4.0f * static_cast<float>(i);
                dl->AddLine(ImVec2(c.x + o, c.y - 7), ImVec2(c.x + o + 2, c.y - 7), ink, t);
                dl->AddLine(ImVec2(c.x + o, c.y + 7), ImVec2(c.x + o + 2, c.y + 7), ink, t);
                dl->AddLine(ImVec2(c.x - 7, c.y + o), ImVec2(c.x - 7, c.y + o + 2), ink, t);
                dl->AddLine(ImVec2(c.x + 7, c.y + o), ImVec2(c.x + 7, c.y + o + 2), ink, t);
            }
            break;
        case Icon::Star:
        case Icon::StarFilled: {
            ImVec2 pts[10];
            for (int i = 0; i < 10; ++i) {
                const float a = -1.5708f + 3.14159f / 5 * static_cast<float>(i), r = i % 2 ? 3.2f : 7.5f;
                pts[i] = ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
            }
            if (icon == Icon::StarFilled) dl->AddConcavePolyFilled(pts, 10, ink);
            else dl->AddPolyline(pts, 10, ink, ImDrawFlags_Closed, t);
            break;
        }
        case Icon::Back:
        case Icon::Forward: {
            const float d = icon == Icon::Back ? 1.0f : -1.0f;
            const ImVec2 pts[] = {ImVec2(c.x + 3 * d, c.y - 6), ImVec2(c.x - 3 * d, c.y), ImVec2(c.x + 3 * d, c.y + 6)};
            dl->AddPolyline(pts, 3, ink, 0, 2.0f);
            break;
        }
        case Icon::Expand:
            dl->AddRect(ImVec2(c.x - 8, c.y - 7), ImVec2(c.x + 8, c.y + 7), ink, 2, 0, t);
            dl->AddLine(ImVec2(c.x - 3, c.y - 7), ImVec2(c.x - 3, c.y + 7), ink, t);
            dl->AddTriangleFilled(ImVec2(c.x + 5, c.y), ImVec2(c.x + 1, c.y - 3), ImVec2(c.x + 1, c.y + 3), ink);
            break;
        case Icon::Theme:
            dl->AddCircle(c, 6.5f, ink, 0, t);
            dl->PathArcTo(c, 6.5f, -1.5708f, 1.5708f, 12);
            dl->PathFillConvex(ink);
            break;
        case Icon::Save:
            dl->AddRect(ImVec2(c.x - 7, c.y - 7), ImVec2(c.x + 7, c.y + 7), ink, 2, 0, t);
            dl->AddRectFilled(ImVec2(c.x - 4, c.y - 7), ImVec2(c.x + 3, c.y - 2), ink);
            dl->AddRect(ImVec2(c.x - 4, c.y + 1), ImVec2(c.x + 4, c.y + 7), ink, 1, 0, t);
            break;
        case Icon::Grid:
            for (int i = -1; i <= 1; ++i)
                for (int j = -1; j <= 1; ++j)
                    dl->AddRectFilled(ImVec2(c.x + 5.0f * static_cast<float>(i) - 1.8f, c.y + 5.0f * static_cast<float>(j) - 1.8f),
                                      ImVec2(c.x + 5.0f * static_cast<float>(i) + 1.8f, c.y + 5.0f * static_cast<float>(j) + 1.8f), ink, 1);
            break;
        case Icon::Pin:
            dl->AddCircle(ImVec2(c.x, c.y - 3), 4.5f, ink, 0, t);
            dl->AddTriangleFilled(ImVec2(c.x - 3.5f, c.y), ImVec2(c.x + 3.5f, c.y), ImVec2(c.x, c.y + 8), ink);
            break;
        case Icon::More:
            for (int i = -1; i <= 1; ++i) dl->AddCircleFilled(ImVec2(c.x + 6.0f * static_cast<float>(i), c.y), 1.8f, ink);
            break;
        case Icon::Layers:
            dl->AddCircleFilled(ImVec2(c.x - 3.5f, c.y - 2.5f), 4.0f, ink);
            dl->AddCircle(ImVec2(c.x + 3.5f, c.y - 2.5f), 4.0f, ink, 0, t);
            dl->AddCircle(ImVec2(c.x, c.y + 3.5f), 4.0f, ink, 0, t);
            break;
        case Icon::Weather:
            dl->AddCircleFilled(ImVec2(c.x - 4, c.y + 1), 3.8f, ink);
            dl->AddCircleFilled(ImVec2(c.x + 1, c.y - 2), 5.0f, ink);
            dl->AddCircleFilled(ImVec2(c.x + 5, c.y + 1.5f), 3.5f, ink);
            dl->AddRectFilled(ImVec2(c.x - 7.5f, c.y + 1), ImVec2(c.x + 8.5f, c.y + 5), ink, 2);
            break;
        case Icon::Chronicle:
            dl->AddRect(ImVec2(c.x - 6, c.y - 8), ImVec2(c.x + 6, c.y + 8), ink, 2, 0, t);
            for (int i = -1; i <= 1; ++i) dl->AddLine(ImVec2(c.x - 3, c.y + 4.0f * static_cast<float>(i)), ImVec2(c.x + 3, c.y + 4.0f * static_cast<float>(i)), ink, t);
            break;
        case Icon::Chevron:
        case Icon::ChevronUp: {
            const float d = icon == Icon::Chevron ? 1.0f : -1.0f;
            const ImVec2 pts[] = {ImVec2(c.x - 5, c.y - 2.5f * d), ImVec2(c.x, c.y + 2.5f * d), ImVec2(c.x + 5, c.y - 2.5f * d)};
            dl->AddPolyline(pts, 3, ink, 0, 1.8f);
            break;
        }
    }
}

inline void focus_ring(ImDrawList* dl, ImVec2 a, ImVec2 b, float r, std::uint32_t c = kAccent) {
    dl->AddRect(ImVec2(a.x - 3, a.y - 3), ImVec2(b.x + 3, b.y + 3), col(c, 0.22f), r + 3, 0, 3.0f);
    dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), col(c), r + 1, 0, 1.5f);
}

inline bool nav_focused() { return ImGui::IsItemFocused() && ImGui::GetIO().NavVisible; }

inline bool icon_button(const char* id, Icon icon, const char* tip, bool primary = false, bool active = false, float size = kCtl) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + size * 0.5f, p.y + size * 0.5f), q(p.x + size, p.y + size);
    if (primary) dl->AddCircleFilled(c, size * 0.5f, col(hovered || held ? kAccentInk : kAccent));
    else if (active) dl->AddRectFilled(p, q, col(kAccentBg), 12);
    else if (held) dl->AddRectFilled(p, q, col(kBorder), 12);
    else if (hovered) dl->AddRectFilled(p, q, col(kHover), 12);
    draw_icon(dl, icon, c, primary ? IM_COL32_WHITE : col(active ? kAccentInk : kInk));
    if (nav_focused()) focus_ring(dl, p, q, primary ? size * 0.5f : 12);
    if (hovered && tip) ImGui::SetTooltip("%s", tip);
    return pressed;
}

inline float text_button_width(const char* label) { return ImGui::CalcTextSize(label, nullptr, true).x + 32; }

inline bool text_button(const char* label, bool primary = false, float h = kCtl, bool disabled = false, float width = 0) {
    ImGui::PushStyleColor(ImGuiCol_Button, vec(primary ? kAccent : kPill));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(primary ? kAccentInk : kHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, vec(primary ? kAccentInk : kBorder));
    ImGui::PushStyleColor(ImGuiCol_Text, primary ? ImVec4(1, 1, 1, 1) : vec(kInk));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12);
    ImGui::BeginDisabled(disabled);
    const bool pressed = ImGui::Button(label, ImVec2(width > 0 ? width : text_button_width(label), h));
    if (nav_focused()) focus_ring(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), 12);
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return pressed;
}

inline float segmented_width(const std::vector<std::string>& labels) {
    float total = 6 + 2.0f * static_cast<float>(labels.size() - 1);
    for (const auto& l : labels) total += ImGui::CalcTextSize(l.c_str()).x + 28;
    return total;
}

// A row of options in a pill, `h` tall in total; `fill` > 0 splits that width evenly. True when the selection changed.
inline bool segmented(const char* id, const std::vector<std::string>& labels, int& sel, float h = kCtl, bool dark = false, float fill = 0) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float n = static_cast<float>(labels.size());
    std::vector<float> widths;
    for (const auto& l : labels) widths.push_back(fill > 0 ? (fill - 6 - 2 * (n - 1)) / n : ImGui::CalcTextSize(l.c_str()).x + 28);
    const float total = fill > 0 ? fill : segmented_width(labels), ih = h - 6;
    const float r = dark ? h * 0.5f : 12;
    dl->AddRectFilled(p, ImVec2(p.x + total, p.y + h), col(kPill), r);
    bool changed = false;
    float x = p.x + 3;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + 3));
        if (ImGui::InvisibleButton(labels[i].c_str(), ImVec2(widths[i], ih)) && sel != static_cast<int>(i)) {
            sel = static_cast<int>(i);
            changed = true;
        }
        const bool on = sel == static_cast<int>(i), hov = ImGui::IsItemHovered();
        const ImVec2 a(x, p.y + 3), b(x + widths[i], p.y + 3 + ih);
        if (on) dl->AddRectFilled(a, b, dark ? col(kInk) : col(kSurface), r - 3);
        else if (hov) dl->AddRectFilled(a, b, col(kHover), r - 3);
        if (nav_focused()) focus_ring(dl, a, b, r - 3);
        const ImVec2 ts = ImGui::CalcTextSize(labels[i].c_str());
        dl->AddText(ImVec2(std::floor(x + (widths[i] - ts.x) * 0.5f), std::floor(p.y + 3 + (ih - ts.y) * 0.5f)),
                    on ? (dark ? IM_COL32_WHITE : col(kInk)) : col(kSoft), labels[i].c_str());
        x += widths[i] + 2;
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(total, h));
    ImGui::PopID();
    return changed;
}

inline bool toggle(const char* id, bool& v) {
    const float tw = 44, th = 24;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(tw, kCtl));
    if (pressed) v = !v;
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a(p.x, p.y + (kCtl - th) * 0.5f), b(p.x + tw, a.y + th);
    dl->AddRectFilled(a, b, col(v ? (hov ? kAccentInk : kAccent) : (hov ? kBorderHover : kBorder)), th * 0.5f);
    dl->AddCircleFilled(ImVec2(v ? b.x - th * 0.5f : a.x + th * 0.5f, a.y + th * 0.5f), th * 0.5f - 3, IM_COL32_WHITE);
    if (nav_focused()) focus_ring(dl, a, b, th * 0.5f);
    return pressed;
}

// Border of the last frame item: hairline at rest, darker on hover, accent ring while editing, red on error.
inline void frame_outline(bool error = false) {
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float r = ImGui::GetStyle().FrameRounding;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemActive() || nav_focused()) focus_ring(dl, a, b, r, error ? kError : kAccent);
    else dl->AddRect(a, b, col(error ? kError : ImGui::IsItemHovered() ? kBorderHover : kBorder), r, 0, 1.0f);
}

inline float badge_width(const std::string& s) { return measure(nullptr, kSmall, s).x + 18; }

inline void badge(ImVec2 p, const std::string& s, std::uint32_t bg, std::uint32_t ink) {
    const ImVec2 ts = measure(nullptr, kSmall, s);
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + ts.x + 18, p.y + 22), col(bg), 11);
    text_at(ImVec2(p.x + 9, std::floor(p.y + (22 - ts.y) * 0.5f)), nullptr, kSmall, ink, s);
}

inline void need_bar(const char* label, float v, float label_w) {
    const float frac = std::clamp(v / 100.0f, 0.0f, 1.0f);
    const std::uint32_t c = frac >= 0.6f ? 0xE8743B : frac >= 0.35f ? 0xD9A62E : 0x4E9F6B;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, lh = ImGui::GetTextLineHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, col(kSoft), label);
    const float bx0 = p.x + label_w, bx1 = p.x + w - 34, by = std::floor(p.y + lh * 0.5f - 3);
    dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx1, by + 6), col(kTrack), 3);
    dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx0 + std::max(6.0f, (bx1 - bx0) * frac), by + 6), col(c), 3);
    const auto num = std::format("{:.0f}", v);
    const ImVec2 ns = ImGui::CalcTextSize(num.c_str());
    dl->AddText(ImVec2(p.x + w - ns.x, p.y), col(kMuted), num.c_str());
    ImGui::Dummy(ImVec2(w, lh));
}

// A labelled 0..1 bar in a neutral colour, for traits and skills where high is neither good nor bad.
inline void score_bar(const std::string& label, float frac, float label_w, const std::string& num, std::uint32_t c = 0x5B8DEF) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, lh = ImGui::GetTextLineHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, col(kSoft), label.c_str());
    const float bx0 = p.x + label_w, bx1 = p.x + w - 40, by = std::floor(p.y + lh * 0.5f - 3);
    dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx1, by + 6), col(kTrack), 3);
    dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx0 + std::max(6.0f, (bx1 - bx0) * std::clamp(frac, 0.0f, 1.0f)), by + 6), col(c), 3);
    const ImVec2 ns = ImGui::CalcTextSize(num.c_str());
    dl->AddText(ImVec2(p.x + w - ns.x, p.y), col(kMuted), num.c_str());
    ImGui::Dummy(ImVec2(w, lh));
}

// Muted label on the left, wrapped value in its own column.
inline void field(const char* label, const std::string& value, float label_w) {
    const float x = ImGui::GetCursorPosX();
    text_col(kMuted, label);
    ImGui::SameLine(x + label_w);
    ImGui::PushTextWrapPos(0);
    wrapped_col(kInk, value);
    ImGui::PopTextWrapPos();
}

// A dot in the line's colour before a wrapped sentence, for outcome and memory rows.
inline void dot_line(std::uint32_t dot, std::uint32_t ink, const std::string& text) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float lh = ImGui::GetTextLineHeight();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 4, p.y + lh * 0.5f), 3.5f, col(dot));
    ImGui::SetCursorScreenPos(ImVec2(p.x + 14, p.y));
    ImGui::PushTextWrapPos(0);
    wrapped_col(ink, text);
    ImGui::PopTextWrapPos();
}

// Time in a fixed muted column, then a wrapped line; `right` is a muted tag at the end of the first line.
inline void timed_line(const std::string& time, const std::string& text, std::uint32_t ink, const std::string& right = {}) {
    const float tw = std::max(50.0f, ImGui::CalcTextSize(time.c_str()).x + 10);
    const float x = ImGui::GetCursorPosX();
    const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    text_col(kMuted, time);
    ImGui::SameLine(x + tw);
    const float rw = right.empty() ? 0 : ImGui::CalcTextSize(right.c_str()).x + 12;
    const float wrap = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - rw;
    ImGui::PushTextWrapPos(wrap);
    ImGui::PushStyleColor(ImGuiCol_Text, vec(ink));
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    if (!right.empty()) {
        const ImVec2 lo = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText(ImVec2(edge - rw + 12, lo.y), col(kMuted), right.c_str());
    }
}

inline std::string plural(int n, const char* one, const char* many) { return std::format("{} {}", n, n == 1 ? one : many); }

inline std::string family_line(const view::AgentDetail& d) {
    auto kin_word = [](const view::KinRecord& k) -> std::string {
        if (k.relation == "partner") return "par";
        if (k.relation == "mother") return "mãe";
        if (k.relation == "father") return "pai";
        if (k.relation == "sibling") return "irmão";
        return "filho";
    };
    std::string out;
    std::vector<std::string> kids;
    for (const auto& k : d.family) {
        std::string who = std::format("{}{}", k.name, k.alive ? "" : " †");
        if (k.relation == "child") kids.push_back(std::format("{} ({})", who, k.age));
        else out += std::format("{}{} {}", out.empty() ? "" : " · ", kin_word(k), who);
    }
    if (!kids.empty()) {
        std::string list;
        for (const auto& k : kids) list += (list.empty() ? "" : ", ") + k;
        out += std::format("{}{}: {}", out.empty() ? "" : " · ", kids.size() == 1 ? "filho" : "filhos", list);
    }
    if (d.pregnancy >= 0) out += std::format("{}esperando bebê ({}%)", out.empty() ? "" : " · ", static_cast<int>(d.pregnancy * 100));
    return out.empty() ? std::string("sozinho") : out;
}

inline std::string when(std::uint64_t tick, int today) {
    const int day = static_cast<int>(tick / 144);
    return day == today ? hhmm(tick) : std::format("Dia {}, {}", day, hhmm(tick));
}

inline void card_begin(const char* id, float width, float alpha = 1.0f, ImVec2 pad = ImVec2(18, 16), bool auto_x = false) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface, alpha));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 16);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGuiChildFlags flags = ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding;
    if (auto_x) flags |= ImGuiChildFlags_AutoResizeX;
    ImGui::BeginChild(id, ImVec2(auto_x ? 0 : width, 0), flags, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
}

inline void card_end() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

inline void headline(ImFont* font, float size, const std::string& text) {
    ImGui::PushFont(font, size);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopFont();
}

// Title of a whole view: one step above section titles.
inline void page_title(ImFont* font, const std::string& text) {
    ImGui::PushFont(font, 24);
    text_col(kInk, text);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 6));
}

inline const std::string& name_of(const view::Frame& f, std::int32_t id) {
    static const std::string none = "alguém";
    if (id < 0 || static_cast<std::size_t>(id) >= f.agents.size()) return none;
    return f.name(static_cast<std::uint32_t>(id));
}

struct Notable {
    std::uint64_t tick;
    std::string text;
    std::int32_t who;
    bool warning;
};

inline std::vector<Notable> notable_events(const view::Frame& f, std::size_t limit) {
    std::vector<Notable> out;
    for (auto it = f.events.rbegin(); it != f.events.rend() && out.size() < limit; ++it) {
        if (it->kind.starts_with("action_") && it->kind != "action_failed") continue;
        auto text = pt::event(it->kind, name_of(f, it->a), name_of(f, it->b), it->note);
        if (!text.empty()) out.push_back({it->tick, std::move(text), it->a, it->kind == "action_failed" || it->kind == "death"});
    }
    return out;
}

// Positions the next overlay inside `area` from its size in the previous frame.
inline void place(std::unordered_map<std::string, ImVec2>& sizes, const std::string& id, ImVec2 origin, ImVec2 area, float ax, float ay,
           float margin = 16) {
    const auto it = sizes.find(id);
    const ImVec2 sz = it != sizes.end() ? it->second : ImVec2(0, 0);
    const float x = origin.x + margin + (area.x - 2 * margin - sz.x) * ax;
    const float y = origin.y + margin + (area.y - 2 * margin - sz.y) * ay;
    ImGui::SetCursorScreenPos(ImVec2(std::floor(x), std::floor(y)));
}

inline std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string setting_text(const SettingValue& v) {
    return std::visit([](const auto& x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, std::string>) return x;
        else if constexpr (std::is_same_v<T, double>) return editable(x);
        else if constexpr (std::is_same_v<T, bool>) return x ? "true" : "false";
        else return std::to_string(x);
    }, v);
}



inline std::uint32_t mix_rgb(std::uint32_t a, std::uint32_t b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto ch = [&](int sh) {
        const float x = static_cast<float>((a >> sh) & 0xFF), y = static_cast<float>((b >> sh) & 0xFF);
        return static_cast<std::uint32_t>(std::lround(x + (y - x) * t)) << sh;
    };
    return ch(16) | ch(8) | ch(0);
}

// Distinguishable hues for categorical keys (households, groups, generations).
inline std::uint32_t key_rgb(std::uint32_t key) {
    static constexpr std::uint32_t k[] = {0x4E79A7, 0xF28E2B, 0x59A14F, 0xE15759, 0x76B7B2, 0xEDC948,
                                          0xB07AA1, 0xFF9DA7, 0x9C755F, 0x2F8A57, 0x6E8FEA, 0xC9633D};
    return k[(key * 2654435761u >> 7) % std::size(k)];
}

// Semantic colours of decision sources: the same everywhere a source is shown.
inline std::uint32_t source_rgb(std::string_view s) {
    if (s == "utility") return 0x7F8C85;
    if (s == "neural") return 0x8B6BE0;
    if (s == "llm") return 0xD99A1E;
    if (s == "fallback") return 0xE8743B;
    if (s == "replay") return 0x2BA3A3;
    return 0xB7BDB9;
}

inline std::uint32_t activity_rgb(std::string_view a) {
    if (a == "idle") return 0xB7BDB9;
    if (a == "move_to" || a == "explore") return 0xD8D2C0;
    if (a == "gather" || a == "deposit" || a == "take") return 0xF2B93B;
    if (a == "eat" || a == "drink") return 0xF08A3C;
    if (a == "rest" || a == "sleep") return 0x6E8FEA;
    if (a == "build" || a == "build_road") return 0xC9633D;
    if (a == "plant") return 0x6FA34A;
    if (a == "form_group" || a == "join_group" || a == "leave_group" || a == "vote" || a == "vote_law" || a == "run_for_office" ||
        a == "propose_law")
        return 0x9C7BEA;
    if (a == "work" || a == "buy" || a == "sell" || a == "study") return 0x2BA3A3;
    return 0xE56FAE;
}

inline std::uint32_t category_rgb(view::EventCategory c) {
    static constexpr std::uint32_t k[] = {0xE56FAE, 0x4FA3E0, 0x9C7BEA, 0xC9633D, 0xD99A1E, 0x2BA3A3, 0xC0392B};
    const auto i = static_cast<std::size_t>(c);
    return i < std::size(k) ? k[i] : 0xB7BDB9;
}

// Small pill drawn inline; returns its width.
inline float chip(const std::string& s, std::uint32_t bg, std::uint32_t ink, const char* tip = nullptr) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 ts = ImGui::CalcTextSize(s.c_str());
    const float h = ImGui::GetTextLineHeight() + 4;
    ImGui::Dummy(ImVec2(ts.x + 14, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + ts.x + 14, p.y + h), col(bg), 4);
    dl->AddText(ImVec2(p.x + 7, p.y + 2), col(ink), s.c_str());
    if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    return ts.x + 14;
}

inline void section(ImFont* font, const std::string& title, bool first = false) {
    if (!first) ImGui::Dummy(ImVec2(0, 10));
    ImGui::PushFont(font, 0);
    text_col(kInk, title);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2));
}

// Key on the left, value right-aligned: one line per fact, no card around it.
inline void kv(const std::string& key, const std::string& value, std::uint32_t ink = 0, const char* tip = nullptr) {
    text_col(kMuted, key);
    if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    align_right(ImGui::CalcTextSize(value.c_str()).x);
    text_col(ink ? ink : kInk, value);
    if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
}

// What the engine does not model or measure: said plainly, never filled with a made-up value.
inline void unavailable(const std::string& what, const std::string& why) {
    ImGui::PushTextWrapPos(0);
    wrapped_col(kMuted, what + ": indisponível. " + why);
    ImGui::PopTextWrapPos();
}

inline const char* kNA = "N/D";

inline void sparkline(const char* id, const std::vector<float>& v, float w, float h, std::uint32_t c, float lo = FLT_MAX, float hi = FLT_MAX) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), col(kPill), 3);
    if (v.size() >= 2) {
        float mn = lo, mx = hi;
        if (mn == FLT_MAX) mn = *std::min_element(v.begin(), v.end());
        if (mx == FLT_MAX) mx = *std::max_element(v.begin(), v.end());
        if (mx - mn < 1e-6f) mx = mn + 1;
        std::vector<ImVec2> pts;
        pts.reserve(v.size());
        for (std::size_t i = 0; i < v.size(); ++i)
            pts.emplace_back(p.x + 2 + (w - 4) * static_cast<float>(i) / static_cast<float>(v.size() - 1),
                             p.y + h - 2 - (h - 4) * std::clamp((v[i] - mn) / (mx - mn), 0.0f, 1.0f));
        dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), col(c), 0, 1.5f);
    }
    if (ImGui::IsItemHovered() && !v.empty()) ImGui::SetTooltip("primeiro %.3f · último %.3f · %zu pontos", v.front(), v.back(), v.size());
    ImGui::PopID();
}

// Vertical bars of a histogram with its range under it.
inline void histogram_bars(const char* id, const view::Histogram& hgm, float w, float h, std::uint32_t c, const char* lo_label = nullptr,
                           const char* hi_label = nullptr) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), col(kPill), 3);
    std::uint32_t mx = 1;
    for (auto b : hgm.bins) mx = std::max(mx, b);
    const float n = static_cast<float>(std::max<std::size_t>(hgm.bins.size(), 1)), bw = (w - 4) / n;
    for (std::size_t i = 0; i < hgm.bins.size(); ++i) {
        const float bh = (h - 4) * static_cast<float>(hgm.bins[i]) / static_cast<float>(mx);
        const float x0 = p.x + 2 + bw * static_cast<float>(i);
        if (hgm.bins[i]) dl->AddRectFilled(ImVec2(x0 + 0.5f, p.y + h - 2 - std::max(bh, 1.0f)), ImVec2(x0 + bw - 0.5f, p.y + h - 2), col(c));
        if (hovered && ImGui::GetMousePos().x >= x0 && ImGui::GetMousePos().x < x0 + bw) {
            const float a = hgm.lo + (hgm.hi - hgm.lo) * static_cast<float>(i) / n, b = hgm.lo + (hgm.hi - hgm.lo) * static_cast<float>(i + 1) / n;
            ImGui::SetTooltip("%.2f a %.2f: %u", a, b, hgm.bins[i]);
        }
    }
    const std::string l = lo_label ? lo_label : std::format("{:.2g}", hgm.lo), r = hi_label ? hi_label : std::format("{:.2g}", hgm.hi);
    text_col(kMuted, l);
    align_right(ImGui::CalcTextSize(r.c_str()).x);
    text_col(kMuted, r);
    ImGui::PopID();
}

// Text tab for compact navigation rows: the active one sits in a soft accent pill.
inline bool nav_tab(const char* label, bool active, float h = 30) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const char* end = std::strstr(label, "##");
    const ImVec2 ts = ImGui::CalcTextSize(label, end);
    const float w = ts.x + 22, ih = h - 4;
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a(p.x + 1, p.y + 2), b(p.x + w - 1, p.y + 2 + ih);
    if (active) dl->AddRectFilled(a, b, col(kAccentBg), ih * 0.5f);
    else if (hov) dl->AddRectFilled(a, b, col(kPill), ih * 0.5f);
    dl->AddText(ImVec2(p.x + 11, std::floor(p.y + (h - ts.y) * 0.5f)), col(active ? kAccentInk : hov ? kInk : kMuted), label, end);
    if (nav_focused()) focus_ring(dl, a, b, ih * 0.5f);
    return pressed;
}

// Light and dark palettes; the ImGui style follows them.
inline void set_palette(bool dark) {
    if (dark) {
        kInk = 0xE7E9EC; kMuted = 0x8E95A0; kSoft = 0xC5CAD2; kStage = 0x15181C; kPill = 0x1F232A; kSheet = 0x14171B;
        kLine = 0x242830; kAccent = 0x4F8CFF; kAccentInk = 0x8AB0FF; kAccentBg = 0x1A2540; kWarnBg = 0x33260F; kWarnInk = 0xF5C77E;
        kChipBg = 0x1F232A; kChipInk = 0xC5CAD2; kError = 0xF87171; kErrorBg = 0x3A1A1A; kOk = 0x4ADE80;
        kSurface = 0x171A1F; kHover = 0x2A2F37; kTrack = 0x262A31; kBorder = 0x30353E; kBorderHover = 0x4B525E; kCanvas = 0x0D0F12;
    } else {
        kInk = 0x111827; kMuted = 0x6B7280; kSoft = 0x374151; kStage = 0xE5E7EB; kPill = 0xF3F4F6; kSheet = 0xF9FAFB;
        kLine = 0xECEEF1; kAccent = 0x2563EB; kAccentInk = 0x1D4ED8; kAccentBg = 0xEEF3FF; kWarnBg = 0xFFF7E6; kWarnInk = 0x92400E;
        kChipBg = 0xF3F4F6; kChipInk = 0x374151; kError = 0xDC2626; kErrorBg = 0xFEF2F2; kOk = 0x16A34A;
        kSurface = 0xFFFFFF; kHover = 0xE9EBEF; kTrack = 0xECEEF1; kBorder = 0xDDE0E5; kBorderHover = 0xB9BEC7; kCanvas = 0xF1F2F4;
    }
    ImVec4* c = ImGui::GetStyle().Colors;
    c[ImGuiCol_Text] = vec(kInk);
    c[ImGuiCol_TextDisabled] = vec(kMuted);
    c[ImGuiCol_WindowBg] = vec(kCanvas);
    c[ImGuiCol_Border] = vec(kBorder);
    c[ImGuiCol_ModalWindowDimBg] = vec(0x000000, dark ? 0.5f : 0.25f);
    c[ImGuiCol_NavCursor] = vec(kAccent);
    c[ImGuiCol_TextSelectedBg] = vec(kAccent, 0.25f);
    c[ImGuiCol_PopupBg] = vec(kSurface);
    c[ImGuiCol_FrameBg] = c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = vec(kSurface);
    c[ImGuiCol_Button] = vec(kPill);
    c[ImGuiCol_ButtonHovered] = vec(kHover);
    c[ImGuiCol_ButtonActive] = vec(kBorder);
    c[ImGuiCol_Header] = vec(kAccentBg);
    c[ImGuiCol_HeaderHovered] = vec(kPill);
    c[ImGuiCol_HeaderActive] = vec(kAccentBg);
    c[ImGuiCol_Separator] = vec(kLine);
    c[ImGuiCol_ScrollbarGrab] = vec(kBorder);
    c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = vec(kBorderHover);
    c[ImGuiCol_TableHeaderBg] = vec(kPill);
    c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = vec(kLine);
    c[ImGuiCol_TableRowBgAlt] = vec(kPill, 0.45f);
    c[ImGuiCol_CheckMark] = vec(kAccent);
    c[ImGuiCol_CheckboxSelectedBg] = vec(kAccentBg);
    c[ImGuiCol_PlotLines] = c[ImGuiCol_PlotHistogram] = vec(kAccent);
}

}  // namespace ase::viewer::ui
