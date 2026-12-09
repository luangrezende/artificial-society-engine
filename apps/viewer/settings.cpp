#include <sstream>

#include "ui.hpp"
#include "viewer.hpp"

namespace ase::viewer {

using namespace ui;

void Viewer::console(ImVec2 origin, ImVec2 size) {
    ImGui::SetCursorScreenPos(origin);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(0xFFFFFF, 0.98f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 16);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 12));
    ImGui::BeginChild("console", size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 wp = ImGui::GetWindowPos();
    const float w = ImGui::GetWindowWidth();
    const ImVec2 hs = measure(fonts_.semibold, 0, "Console");
    text_at(ImVec2(wp.x + 16, std::floor(wp.y + 6 + (36 - hs.y) * 0.5f)), fonts_.semibold, 0, kInk, "Console");
    ImGui::SetCursorScreenPos(ImVec2(wp.x + w - 10 - 36, wp.y + 6));
    if (icon_button("close", Icon::Close, "Fechar (`)", false, false, 36)) console_open_ = false;
    ImGui::SetCursorScreenPos(ImVec2(wp.x + 16, wp.y + 48));
    ImGui::BeginChild("lines", ImVec2(w - 32, -kCtl - 12), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    if (console_lines_.empty()) text_col(kMuted, "Comandos do REPL, em inglês: help, stats, inspect agent 3, events 20, save.");
    for (const auto& l : console_lines_) ImGui::TextUnformatted(l.c_str());
    if (console_scroll_) {
        ImGui::SetScrollHereY(1.0f);
        console_scroll_ = false;
    }
    ImGui::EndChild();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!console_focus_) {
        ImGui::SetKeyboardFocusHere();
        console_focus_ = true;
    }
    const bool entered = ImGui::InputTextWithHint("##cmd", "Comando", console_input_, sizeof(console_input_), ImGuiInputTextFlags_EnterReturnsTrue);
    frame_outline();
    if (entered) {
        const std::string line = console_input_;
        console_input_[0] = 0;
        console_lines_.push_back("> " + line);
        std::istringstream out(line == "exit" || line == "quit" ? std::string("Feche a janela para sair.\n") : host_->execute(line));
        for (std::string l; std::getline(out, l);) console_lines_.push_back(l);
        if (console_lines_.size() > 2000) console_lines_.erase(console_lines_.begin(), console_lines_.end() - 2000);
        console_scroll_ = true;
        ImGui::SetKeyboardFocusHere(-1);
        run_info_time_ = -1;
    }
    if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) console_open_ = false;
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    if (!console_open_) console_focus_ = false;
}

void Viewer::settings_drawer() {
    if (settings_open_ && !ImGui::IsPopupOpen("##settings")) ImGui::OpenPopup("##settings");
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float dw = std::min(500.0f, vp->WorkSize.x);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - dw, vp->WorkPos.y));
    ImGui::SetNextWindowSize(ImVec2(dw, vp->WorkSize.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, vec(kSheet));
    const bool open = ImGui::BeginPopupModal("##settings", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                                                                        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                                                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (!open) {
        settings_open_ = false;
        return;
    }
    const ImVec2 wp = ImGui::GetWindowPos();
    const float ww = ImGui::GetWindowWidth(), wh = ImGui::GetWindowHeight(), pad = 20;
    bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::GetMousePos().x < wp.x) close = true;

    // Header
    const float head = 72;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + head), IM_COL32_WHITE);
    dl->AddLine(ImVec2(wp.x, wp.y + head - 1), ImVec2(wp.x + ww, wp.y + head - 1), col(kLine));
    const ImVec2 ts = measure(fonts_.semibold, 22, "Configurações");
    text_at(ImVec2(wp.x + pad, std::floor(wp.y + (head - ts.y) * 0.5f)), fonts_.semibold, 22, kInk, "Configurações");
    ImGui::SetCursorScreenPos(ImVec2(wp.x + ww - pad - kCtl + 8, wp.y + (head - kCtl) * 0.5f));
    if (icon_button("close", Icon::Close, "Fechar (Esc)")) close = true;

    const auto all = host_->settings();
    int pending = 0;
    bool limited = false;
    std::string backend, model;
    for (const auto& s : all) {
        if (s.apply == SettingApply::Restart && s.value != s.running) ++pending;
        if (s.key == "communication.mode") limited = std::get<std::string>(s.value) == "limited";
        if (s.key == "cognition.inference.backend") backend = std::get<std::string>(s.value);
        if (s.key == "cognition.inference.model") model = std::get<std::string>(s.value);
    }
    const double now = ImGui::GetTime();

    auto field = [&](const Setting& s) {
        if (s.key == "communication.max_messages_per_day" && !limited) return;
        ImGui::PushID(s.key.c_str());
        const std::string label(pt::setting_label(s.key));
        const bool changed = s.apply == SettingApply::Restart && s.value != s.running;
        const auto err_it = field_errors_.find(s.key);
        const bool has_error = err_it != field_errors_.end();
        const auto applied_it = applied_at_.find(s.key);
        const float applied_alpha =
            applied_it == applied_at_.end() ? 0.0f : std::clamp(static_cast<float>(2.0 - (now - applied_it->second)) / 0.5f, 0.0f, 1.0f);
        const bool numeric = std::holds_alternative<std::int64_t>(s.value) || std::holds_alternative<double>(s.value);

        auto apply = [&](const SettingValue& v) {
            if (const auto e = host_->set(s.key, v); !e.empty()) {
                field_errors_[s.key] = e;
                return false;
            }
            field_errors_.erase(s.key);
            edits_.erase(s.key);
            if (s.apply == SettingApply::Live) applied_at_[s.key] = ImGui::GetTime();
            return true;
        };
        // Status on the right of a row whose vertical centre is `cy`; returns its width.
        auto status = [&](float right, float cy) {
            if (changed) {
                const float bw = badge_width("Pendente");
                badge(ImVec2(right - bw, std::floor(cy - 11)), "Pendente", kAccentBg, kAccentInk);
                return bw;
            }
            if (applied_alpha > 0) {
                const ImVec2 as = measure(nullptr, kSmall, "Aplicado");
                const float bw = as.x + 20;
                draw_icon(ImGui::GetWindowDrawList(), Icon::Check, ImVec2(right - bw + 6, cy), col(kOk, applied_alpha));
                text_at(ImVec2(right - as.x, std::floor(cy - as.y * 0.5f)), nullptr, kSmall, kOk, "Aplicado", applied_alpha);
                return bw;
            }
            return 0.0f;
        };

        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float cw = ImGui::GetContentRegionAvail().x;
        if (const auto b = std::get_if<bool>(&s.value)) {
            const ImVec2 ls = measure(nullptr, 0, label);
            text_at(ImVec2(p.x, std::floor(p.y + (kCtl - ls.y) * 0.5f)), nullptr, 0, kInk, label);
            status(p.x + cw - 44 - 12, p.y + kCtl * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(p.x + cw - 44, p.y));
            bool v = *b;
            if (toggle("##v", v)) apply(v);
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + kCtl));
        } else {
            const ImVec2 ls = measure(nullptr, 0, label);
            text_at(p, nullptr, 0, kInk, label);
            status(p.x + cw, p.y + ls.y * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + ls.y + 8));
            if (!s.options.empty()) {
                const auto& cur = std::get<std::string>(s.value);
                std::vector<std::string> labels;
                bool fits = s.options.size() <= 3;
                int sel = 0;
                for (std::size_t i = 0; i < s.options.size(); ++i) {
                    labels.emplace_back(pt::option(s.options[i]));
                    if (labels.back().size() > 14) fits = false;
                    if (s.options[i] == cur) sel = static_cast<int>(i);
                }
                if (fits) {
                    if (segmented("seg", labels, sel, kCtl, false, cw)) apply(s.options[static_cast<std::size_t>(sel)]);
                } else {
                    const ImVec2 lo = ImGui::GetCursorScreenPos(), hi(lo.x + cw, lo.y + kCtl);
                    ImDrawList* wdl = ImGui::GetWindowDrawList();
                    const bool hov = ImGui::IsMouseHoveringRect(lo, hi);
                    ImGui::SetNextItemWidth(cw);
                    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 12);
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
                    ImGui::PushStyleColor(ImGuiCol_PopupBg, vec(0xFFFFFF));
                    const bool combo = ImGui::BeginCombo("##v", labels[static_cast<std::size_t>(sel)].c_str(), ImGuiComboFlags_NoArrowButton);
                    ImGui::PopStyleColor();
                    ImGui::PopStyleVar(2);
                    const float r = ImGui::GetStyle().FrameRounding;
                    if (combo) focus_ring(wdl, lo, hi, r);
                    else wdl->AddRect(lo, hi, col(hov ? 0xAEBAB3 : 0xD3DBD6), r, 0, 1.0f);
                    draw_icon(wdl, combo ? Icon::ChevronUp : Icon::Chevron, ImVec2(hi.x - 22, lo.y + kCtl * 0.5f), col(kSoft));
                    if (combo) {
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2));
                        for (std::size_t i = 0; i < labels.size(); ++i) {
                            const bool on = static_cast<int>(i) == sel;
                            if (ImGui::Selectable(("  " + labels[i]).c_str(), on, 0, ImVec2(0, 38))) apply(s.options[i]);
                            if (on) draw_icon(ImGui::GetWindowDrawList(), Icon::Check, ImVec2(ImGui::GetItemRectMax().x - 18, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f), col(kAccent));
                        }
                        ImGui::PopStyleVar();
                        ImGui::EndCombo();
                    }
                }
            } else {
                const auto it = edits_.find(s.key);
                const std::string text = it != edits_.end() ? it->second : setting_text(s.value);
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%s", text.c_str());
                ImGui::SetNextItemWidth(cw);
                if (ImGui::InputText("##v", buf, sizeof(buf), numeric ? ImGuiInputTextFlags_CharsDecimal : 0)) {
                    edits_[s.key] = buf;
                    field_errors_.erase(s.key);
                }
                frame_outline(has_error);
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    std::string typed = buf;
                    std::ranges::replace(typed, ',', '.');
                    try {
                        std::size_t used = 0;
                        if (std::holds_alternative<std::int64_t>(s.value)) {
                            const auto v = std::stoll(typed, &used);
                            if (used != typed.size()) throw std::invalid_argument("trailing");
                            if (s.min != s.max && (static_cast<double>(v) < s.min || static_cast<double>(v) > s.max))
                                field_errors_[s.key] = std::format("Use um valor entre {} e {}.", number(s.min), number(s.max));
                            else apply(static_cast<std::int64_t>(v));
                        } else if (std::holds_alternative<double>(s.value)) {
                            const auto v = std::stod(typed, &used);
                            if (used != typed.size()) throw std::invalid_argument("trailing");
                            if (s.min != s.max && (v < s.min || v > s.max))
                                field_errors_[s.key] = std::format("Use um valor entre {} e {}.", number(s.min), number(s.max));
                            else apply(v);
                        } else {
                            apply(std::string(buf));
                        }
                    } catch (const std::exception&) {
                        field_errors_[s.key] = s.min != s.max ? std::format("Digite um número entre {} e {}.", number(s.min), number(s.max))
                                                              : std::string("Digite um número.");
                    }
                }
            }
            const auto err = field_errors_.find(s.key);
            const std::string help = err != field_errors_.end()             ? err->second
                                     : numeric && s.min != s.max          ? std::format("Entre {} e {}", number(s.min), number(s.max))
                                                                          : std::string();
            if (!help.empty()) {
                const ImVec2 hp = ImGui::GetCursorScreenPos();
                const bool is_err = err != field_errors_.end();
                if (is_err) {
                    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(hp.x + 7, hp.y + 9), 7, col(kError));
                    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(hp.x + 6.2f, hp.y + 5), ImVec2(hp.x + 7.8f, hp.y + 10), IM_COL32_WHITE);
                    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(hp.x + 6.2f, hp.y + 11.5f), ImVec2(hp.x + 7.8f, hp.y + 13), IM_COL32_WHITE);
                }
                text_at(ImVec2(hp.x + (is_err ? 20.0f : 0.0f), hp.y), nullptr, kSmall, is_err ? kError : kMuted, help);
            }
        }
        ImGui::Dummy(ImVec2(0, 14));
        ImGui::PopID();
    };

    auto section = [&](const char* id, const char* title, const char* desc, auto&& body) {
        card_begin(id, ImGui::GetContentRegionAvail().x, 1.0f, ImVec2(20, 18));
        headline(fonts_.semibold, 18, title);
        ImGui::PushTextWrapPos(0);
        ImGui::PushFont(nullptr, kSmall);
        wrapped_col(kMuted, desc);
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 10));
        body();
        card_end();
        ImGui::Dummy(ImVec2(0, 6));
    };

    const auto foot_it = overlay_size_.find("settings_footer");
    const float foot = foot_it != overlay_size_.end() ? foot_it->second.y : 116;
    ImGui::SetCursorScreenPos(ImVec2(wp.x, wp.y + head));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 8);
    ImGui::BeginChild("body", ImVec2(ww, wh - head - foot), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(2);
    const float body_cw = ImGui::GetContentRegionAvail().x;
    section("live", "Vale agora", "A vila passa a usar no próximo tick, sem perder nada.", [&] {
        for (const auto& s : all)
            if (s.apply == SettingApply::Live) field(s);
    });
    section("restart", "Mundo novo", "Valem quando você constrói um mundo novo, que substitui o atual.", [&] {
        for (const auto& s : all)
            if (s.apply == SettingApply::Restart && s.group != "Inference") field(s);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float cw = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y), ImVec2(p.x + cw, p.y), col(kLine));
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 6));
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("server", ImVec2(cw, kCtl))) server_open_ = !server_open_;
        if (ImGui::IsItemHovered()) ImGui::GetWindowDrawList()->AddRectFilled(rp, ImVec2(rp.x + cw, rp.y + kCtl), col(kPill), 10);
        if (nav_focused()) focus_ring(ImGui::GetWindowDrawList(), rp, ImVec2(rp.x + cw, rp.y + kCtl), 10);
        const std::string t = "Servidor do modelo", d = std::format("{}, {}", backend == "ollama" ? "Ollama" : backend, model);
        const ImVec2 tsz = measure(nullptr, 0, t), dsz = measure(nullptr, kSmall, d);
        text_at(ImVec2(rp.x + 8, std::floor(rp.y + (kCtl - tsz.y) * 0.5f)), nullptr, 0, kInk, t);
        text_at(ImVec2(rp.x + cw - 36 - dsz.x, std::floor(rp.y + (kCtl - dsz.y) * 0.5f)), nullptr, kSmall, kMuted, d);
        draw_icon(ImGui::GetWindowDrawList(), server_open_ ? Icon::ChevronUp : Icon::Chevron, ImVec2(rp.x + cw - 16, rp.y + kCtl * 0.5f), col(kSoft));
        ImGui::SetCursorScreenPos(ImVec2(p.x, rp.y + kCtl + 12));
        if (server_open_)
            for (const auto& s : all)
                if (s.group == "Inference") field(s);
        ImGui::Dummy(ImVec2(0, 0));
    });
    ImGui::EndChild();

    // Footer
    ImGui::SetCursorScreenPos(ImVec2(wp.x, wp.y + wh - foot));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(0xFFFFFF));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, 16));
    ImGui::BeginChild("foot", ImVec2(ww, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        const ImVec2 fp = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddLine(fp, ImVec2(fp.x + ww, fp.y), col(kLine));
        const float cw = body_cw;
        if (!settings_error_.empty()) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kErrorBg));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
            ImGui::BeginChild("error", ImVec2(cw, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
            ImGui::PushTextWrapPos(0);
            wrapped_col(kError, settings_error_);
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor();
            ImGui::Dummy(ImVec2(0, 4));
        }
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        if (pending > 0) {
            const std::string msg = pending == 1 ? std::string("1 mudança espera um mundo novo") : std::format("{} mudanças esperam um mundo novo", pending);
            const ImVec2 ms = measure(nullptr, kSmall, msg);
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(sp.x + 4, sp.y + ms.y * 0.5f), 4, col(kAccent));
            text_at(ImVec2(sp.x + 14, sp.y), nullptr, kSmall, kSoft, msg);
        } else {
            text_at(sp, nullptr, kSmall, kMuted, "Nenhuma mudança esperando um mundo novo");
        }
        const float by = ImGui::GetCursorScreenPos().y + 6, gap = 10, w1 = std::floor((cw - gap) * 0.4f), w2 = cw - gap - w1;
        ImGui::SetCursorScreenPos(ImVec2(sp.x, by));
        if (text_button("Descartar", false, kCtl, pending == 0, w1)) {
            host_->discard_staged();
            field_errors_.clear();
            edits_.clear();
        }
        ImGui::SetCursorScreenPos(ImVec2(sp.x + w1 + gap, by));
        if (text_button("Construir mundo novo", true, kCtl, false, w2)) {
            try {
                host_->restart();
                settings_error_.clear();
                field_errors_.clear();
                reset_after_restart();
                close = true;
            } catch (const std::exception& e) {
                settings_error_ = std::string("Não deu para construir o mundo novo: ") + e.what();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    overlay_size_["settings_footer"] = ImGui::GetItemRectSize();

    if (close) {
        settings_open_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

}  // namespace ase::viewer
