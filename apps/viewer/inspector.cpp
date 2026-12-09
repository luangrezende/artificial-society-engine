#include <algorithm>
#include <cmath>
#include <format>

#include "mind_panel.hpp"
#include "texts_pt.hpp"
#include "ui.hpp"
#include "viewer.hpp"

namespace ase::viewer {

using namespace ui;

namespace {

constexpr std::array<const char*, static_cast<std::size_t>(Tab::Count)> kTabNames = {
    "Resumo", "Cérebro", "Mente", "Personalidade", "Crenças e ética", "Memórias", "Relações", "Família", "Objetivos", "Conhecimento",
    "Economia", "Decisões", "História de vida", "Técnico"};

std::uint32_t affinity_rgb(float a) { return a >= 0.35f ? 0x2F8A57 : a <= -0.25f ? 0xC0392B : a < 0 ? 0xE8A33B : 0x9DBFA9; }

std::vector<float> series(const auto& v, auto get) {
    std::vector<float> out;
    out.reserve(v.size());
    for (const auto& x : v) out.push_back(static_cast<float>(get(x)));
    return out;
}

std::string lower_first(std::string_view s) {
    std::string out(s);
    if (!out.empty() && out[0] >= 'A' && out[0] <= 'Z') out[0] = static_cast<char>(out[0] - 'A' + 'a');
    return out;
}

std::string who_paragraph(const view::AgentDetail& d, const view::Agent* a) {
    const std::string first = d.name.substr(0, d.name.find(' '));
    std::string out;
    if (d.citizen.on) {
        out = first + " " + pt::work_phrase(d.citizen.job, d.female);
        if (d.citizen.mayor) out += d.female ? " e prefeita da vila" : " e prefeito da vila";
        else if (d.citizen.candidate) out += d.female ? " e candidata a prefeita" : " e candidato a prefeito";
        out += ". ";
    }
    const view::KinRecord* partner = nullptr;
    int children = 0;
    for (const auto& k : d.family) {
        if (k.relation == "partner" && k.alive) partner = &k;
        children += k.relation == "child" && k.alive;
    }
    const std::string kids = children == 1 ? "1 filho" : std::format("{} filhos", children);
    if (partner && children) out += std::format("Tem par, {}, e {}. ", partner->name, kids);
    else if (partner) out += std::format("Tem par, {}. ", partner->name);
    else if (children) out += std::format("Sem par, com {}. ", kids);
    else out += "Sem par nem filhos. ";
    if (a && d.alive) {
        const std::pair<const char*, float> needs[] = {{"fome", a->hunger}, {"sede", a->thirst}, {"cansaço", a->fatigue},
                                                       {"solidão", a->loneliness}, {"insegurança", a->safety}};
        const auto top = std::ranges::max_element(needs, {}, &std::pair<const char*, float>::second);
        out += std::format("O que mais pesa agora: {} ({:.0f} de 100). ", top->first, top->second);
    }
    if (!d.personality.empty()) {
        const auto t = std::ranges::max_element(d.personality, {}, [](const view::Score& v) { return std::abs(v.value - 50.0f); });
        out += std::format("Traço mais marcante: {}, {:.0f} de 100. ", lower_first(pt::trait(t->name)), t->value);
    }
    if (!d.motives.empty()) {
        const auto m = std::ranges::max_element(d.motives, {}, &view::DriveRecord::weight);
        out += std::format("O que mais busca: {}.", lower_first(pt::drive(m->drive)));
    }
    return out;
}

}  // namespace

void Viewer::inspector(const view::Frame& f, const view::Summary* s, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
    ImGui::BeginChild("inspector", size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const view::AgentDetail* d = detail_of(selected_);
    if (selected_ < 0 || !d) {
        headline(fonts_.semibold, 0, "Indivíduo");
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 28);
        if (icon_button("hide_right", Icon::Forward, "Recolher (Ctrl+2)", false, false, 28)) prefs_.right_open = false;
        ImGui::PushTextWrapPos(0);
        wrapped_col(kMuted, selected_ < 0 ? "Selecione uma pessoa no mapa, na lista da população ou num evento da linha do tempo."
                                          : "Carregando a pessoa selecionada.");
        ImGui::PopTextWrapPos();
        if (!pinned_.empty()) {
            section(fonts_.semibold, "Fixados");
            for (const auto id : pinned_) person_link(id, name(id));
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }
    inspector_header(f, *d);

    ImGui::BeginChild("tabs", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
    const float avail = ImGui::GetContentRegionAvail().x;
    const float more_w = ImGui::CalcTextSize("Personalidade").x + 22;
    float used = 0;
    int shown = 0;
    for (; shown < static_cast<int>(Tab::Count); ++shown) {
        const float w = ImGui::CalcTextSize(kTabNames[static_cast<std::size_t>(shown)]).x + 22;
        const bool last = shown + 1 == static_cast<int>(Tab::Count);
        if (used + w > avail - (last ? 0 : more_w)) break;
        if (shown > 0) ImGui::SameLine(0, 0);
        used += w;
        if (nav_tab(kTabNames[static_cast<std::size_t>(shown)], tab_ == static_cast<Tab>(shown), 32)) tab_ = static_cast<Tab>(shown);
    }
    if (shown < static_cast<int>(Tab::Count)) {
        const bool hidden_active = static_cast<int>(tab_) >= shown;
        const std::string more = (hidden_active ? std::string(kTabNames[static_cast<std::size_t>(tab_)]) : std::string("Mais…")) + "##tabmore";
        if (shown > 0) ImGui::SameLine(0, 0);
        if (nav_tab(more.c_str(), hidden_active, 32)) ImGui::OpenPopup("more_tabs");
        if (ImGui::BeginPopup("more_tabs")) {
            for (int i = shown; i < static_cast<int>(Tab::Count); ++i)
                if (ImGui::Selectable(kTabNames[static_cast<std::size_t>(i)], tab_ == static_cast<Tab>(i))) tab_ = static_cast<Tab>(i);
            ImGui::EndPopup();
        }
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, 6));

    ImGui::BeginChild("tab_body", ImVec2(0, 0));
    ImGui::PushTextWrapPos(0);
    switch (tab_) {
        case Tab::Summary: tab_summary(f, *d); break;
        case Tab::Brain: tab_brain(*d, s); break;
        case Tab::Mind: tab_mind(); break;
        case Tab::Personality: tab_personality(*d); break;
        case Tab::Beliefs: tab_beliefs(*d); break;
        case Tab::Memory: tab_memory(f, *d); break;
        case Tab::Relations: tab_relations(*d); break;
        case Tab::Family: tab_family(*d); break;
        case Tab::Goals: tab_goals(*d); break;
        case Tab::Knowledge: tab_knowledge(*d); break;
        case Tab::Economy: tab_economy(*d); break;
        case Tab::Decisions: tab_decisions(f, *d, s); break;
        case Tab::Life: tab_life(*d); break;
        case Tab::Technical: tab_technical(*d); break;
        case Tab::Count: break;
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void Viewer::inspector_header(const view::Frame& f, const view::AgentDetail& d) {
    const auto id = static_cast<std::int32_t>(d.id);
    constexpr float kAvatar = 48;
    const ImVec2 top = ImGui::GetCursorScreenPos();
    {
        std::string initials;
        bool next = true;
        for (std::size_t i = 0; i < d.name.size() && initials.size() < 8; ++i) {
            const unsigned char ch = static_cast<unsigned char>(d.name[i]);
            if (d.name[i] == ' ') next = true;
            else if (next && (ch & 0xC0) != 0x80) {
                std::size_t len = ch < 0x80 ? 1 : (ch & 0xE0) == 0xC0 ? 2 : (ch & 0xF0) == 0xE0 ? 3 : 4;
                if (initials.empty() || d.name.find(' ', i) == std::string::npos) initials += d.name.substr(i, len);
                next = false;
            }
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 c(top.x + kAvatar * 0.5f, top.y + kAvatar * 0.5f);
        dl->AddCircleFilled(c, kAvatar * 0.5f, col(d.alive ? kAccentBg : kPill));
        const ImVec2 is = measure(fonts_.semibold, 18, initials);
        text_at(ImVec2(std::floor(c.x - is.x * 0.5f), std::floor(c.y - is.y * 0.5f)), fonts_.semibold, 18, d.alive ? kAccentInk : kMuted, initials);
    }
    ImGui::SetCursorScreenPos(ImVec2(top.x + kAvatar + 12, top.y + 1));
    ImGui::BeginGroup();
    ImGui::PushFont(fonts_.semibold, 21);
    text_col(d.alive ? kInk : kMuted, d.name);
    ImGui::PopFont();
    std::string line = std::format("{} anos, {}, {}", d.age, pt::stage(d.stage), d.female ? "mulher" : "homem");
    line += d.generation == 0 ? std::string(", fundador") : std::format(", geração {}", d.generation);
    if (!d.alive) line += std::format(", {} no dia {}", d.left ? "saiu da vila" : "morreu", d.died_at / 144);
    else if (d.pregnancy >= 0) line += std::format(", grávida ({:.0f}%)", d.pregnancy * 100);
    text_col(kMuted, line);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pessoa #%u", d.id);
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos(ImVec2(top.x, std::max(ImGui::GetCursorScreenPos().y, top.y + kAvatar) + 6));
    if (d.alive) {
        std::string now(pt::action(d.action));
        if (d.approaching) {
            const view::Building* target = nullptr;
            for (const auto& bld : f.buildings)
                if (bld.x == d.dest_x && bld.y == d.dest_y) target = &bld;
            if (target && static_cast<std::int32_t>(target->id) == d.home) now += ", voltando para casa";
            else now += std::format(", indo para ({}, {})", d.dest_x, d.dest_y);
        }
        if (d.deciding) now += ". Decidindo o próximo passo";
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ImGui::CalcTextSize(now.c_str());
        const float h = ts.y + 10, maxw = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + std::min(ts.x + 30, maxw), p.y + h), col(kPill), h * 0.5f);
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 12, p.y + h * 0.5f), 4, col(activity_rgb(d.action)));
        ImGui::GetWindowDrawList()->PushClipRect(p, ImVec2(p.x + maxw - 8, p.y + h), true);
        ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 22, p.y + 5), col(kSoft), now.c_str());
        ImGui::GetWindowDrawList()->PopClipRect();
        ImGui::Dummy(ImVec2(std::min(ts.x + 30, maxw), h));
        if (ImGui::IsItemHovered() && ts.x + 30 > maxw) ImGui::SetTooltip("%s", now.c_str());
        ImGui::Dummy(ImVec2(0, 2));
    }

    constexpr float b = 30;
    const bool marked = std::ranges::find(marked_, id) != marked_.end();
    const bool pinned = std::ranges::find(pinned_, id) != pinned_.end();
    if (icon_button("back", Icon::Back, "Pessoa anterior (Alt+←)", false, false, b) ) go_back();
    ImGui::SameLine(0, 2);
    if (icon_button("fwd", Icon::Forward, "Próxima pessoa (Alt+→)", false, false, b)) go_forward();
    ImGui::SameLine(0, 10);
    if (icon_button("loc", Icon::Pin, "Localizar no mapa (L)", false, false, b)) locate(id);
    ImGui::SameLine(0, 2);
    if (icon_button("follow", Icon::Target, "Seguir com a câmera (G)", false, prefs_.follow, b)) prefs_.follow = !prefs_.follow;
    ImGui::SameLine(0, 2);
    if (icon_button("cmp", Icon::Check, marked ? "Tirar da comparação (C)" : "Comparar (C)", false, marked, b)) toggle_mark(id);
    ImGui::SameLine(0, 2);
    if (icon_button("fav", is_favorite(id) ? Icon::StarFilled : Icon::Star, is_favorite(id) ? "Tirar dos favoritos" : "Favoritar", false,
                    is_favorite(id), b))
        toggle_favorite(id);
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - 2 * b - 2));
    if (icon_button("more", Icon::More, "Mais ações", false, pinned || prefs_.right_wide, b)) ImGui::OpenPopup("person_more");
    if (ImGui::BeginPopup("person_more")) {
        if (ImGui::MenuItem(pinned ? "Desafixar" : "Fixar no topo da lista", "P")) toggle_pin(id);
        if (ImGui::MenuItem(prefs_.right_wide ? "Voltar ao tamanho normal" : "Expandir o inspetor", "Ctrl+E")) prefs_.right_wide = !prefs_.right_wide;
        if (ImGui::MenuItem("Fechar a pessoa", "Esc")) select(-1);
        ImGui::EndPopup();
    }
    ImGui::SameLine(0, 2);
    if (icon_button("hide_right", Icon::Forward, "Recolher o painel (Ctrl+2)", false, false, b)) prefs_.right_open = false;
    if (pinned_.size() > 1 || (pinned_.size() == 1 && !pinned)) {
        text_col(kMuted, "Fixados:");
        for (const auto p : pinned_) {
            if (p == id) continue;
            ImGui::SameLine(0, 8);
            person_link(p, name(p));
        }
    }
    ImGui::Dummy(ImVec2(0, 2));
}

void Viewer::tab_summary(const view::Frame& f, const view::AgentDetail& d) {
    const auto id = static_cast<std::size_t>(d.id);
    constexpr float lw = 92;
    section(fonts_.semibold, "Quem é", true);
    ImGui::PushTextWrapPos(0);
    wrapped_col(kSoft, who_paragraph(d, d.alive && id < f.agents.size() ? &f.agents[id] : nullptr));
    ImGui::PopTextWrapPos();
    if (d.alive && id < f.agents.size()) {
        const auto& a = f.agents[id];
        section(fonts_.semibold, "Necessidades");
        text_col(kMuted, "De 0 a 100; quanto maior, mais urgente.");
        if (a.health < 99.5f) need_bar("Ferimento", 100 - a.health, lw);
        need_bar("Fome", a.hunger, lw);
        need_bar("Sede", a.thirst, lw);
        need_bar("Cansaço", a.fatigue, lw);
        need_bar("Solidão", a.loneliness, lw);
        need_bar("Insegurança", a.safety, lw);
    }
    section(fonts_.semibold, "Emoções");
    for (const auto& e : d.emotions) score_bar(std::string(pt::emotion(e.name)), e.value, 110, dec(e.value));

    section(fonts_.semibold, "Situação");
    std::string bag;
    int carried = 0;
    for (const auto& it : d.inventory) {
        bag += std::format("{}{} {}", bag.empty() ? "" : " · ", pt::resource(it.resource), it.count);
        carried += it.count;
    }
    field("Carrega", bag.empty() ? std::string("nada") : std::format("{}  ({} de {})", bag, carried, d.carry_capacity), lw);
    field("Casa", d.home >= 0 ? std::format("casa {} em ({}, {})", d.home, d.home_x, d.home_y) : std::string("sem casa"), lw);
    field("Local", std::format("({}, {})", d.x, d.y), lw);
    field("Família", family_line(d), lw);
    std::string groups;
    for (const auto& g : d.groups) groups += (groups.empty() ? "" : ", ") + pt::group_name(g.name);
    field("Grupos", groups.empty() ? std::string("nenhum") : groups, lw);

    section(fonts_.semibold, "Em números");
    std::size_t friends = 0, hostile = 0;
    for (const auto& t : d.ties) {
        friends += t.affinity >= 0.35f;
        hostile += t.affinity <= -0.25f && t.interactions >= 2;
    }
    kv("Laços", std::format("{} ({} amizades, {} hostis)", d.ties.size(), friends, hostile));
    kv("Memórias · lugares conhecidos", std::format("{} · {}", d.memories.size(), d.places.size()));
    const auto decided = d.decided_utility + d.decided_neural + d.decided_llm + d.decided_fallback + d.decided_replay;
    kv("Decisões recebidas", std::to_string(decided), 0, "Desde o começo do mundo; um mundo carregado de snapshot traz a contagem do histórico ao lado dele.");
    kv("Rede neural", d.brain.active ? std::format("{} passos de aprendizado", d.brain.updates) : std::string("desligada"));

    const pt::NameOf who = [this](std::int32_t i) { return name(i); };
    section(fonts_.semibold, "Últimas decisões");
    if (d.decisions.empty()) text_col(kMuted, "Nenhuma decisão ainda.");
    int shown = 0;
    for (auto it = d.decisions.rbegin(); it != d.decisions.rend() && shown < 4; ++it, ++shown)
        timed_line(when(it->tick, f.day), pt::decision(it->action, it->resource, it->amount, it->has_place, it->x, it->y, it->target, who), kInk,
                   std::string(pt::source(it->source)));
}

void Viewer::tab_brain(const view::AgentDetail& d, const view::Summary* s) {
    const auto& b = d.brain;
    section(fonts_.semibold, "Rede neural individual", true);
    if (!b.active) {
        unavailable("Rede neural", "Desligada nesta configuração (brain.enabled = false): só instintos e, no modo híbrido, o LLM decidem.");
    } else {
        kv("Parâmetros próprios", thousands(static_cast<std::int64_t>(b.params)));
        kv("Passos de aprendizado", thousands(b.updates));
        kv("Decisões tomadas pela rede", thousands(b.decisions));
        kv("Aprendendo", s && s->brain_learning ? "sim" : s ? "não (pesos congelados)" : kNA);
        kv("Norma dos pesos", dec(b.norm, 3));
        kv("Deriva desde o nascimento", dec(b.drift, 4), 0, "Distância L2 entre os pesos de agora e os iniciais, que saem da semente.");
        kv("Erro de previsão (TD)", dec(b.td_error, 4));
        kv("Recompensa média", dec(b.reward, 4));
        if (d.brain_history.size() >= 2) {
            section(fonts_.semibold, "Evolução por dia");
            const float w = ImGui::GetContentRegionAvail().x;
            text_col(kMuted, "Deriva dos pesos");
            sparkline("drift", series(d.brain_history, [](const auto& x) { return x.drift; }), w, 34, 0x8B6BE0);
            text_col(kMuted, "Recompensa média");
            sparkline("reward", series(d.brain_history, [](const auto& x) { return x.reward; }), w, 34, kOk);
            text_col(kMuted, "Erro de previsão");
            sparkline("td", series(d.brain_history, [](const auto& x) { return x.td_error; }), w, 34, 0xE8743B);
        } else {
            text_col(kMuted, "A evolução aparece depois do primeiro dia simulado.");
        }
        brain_neurons(b);
    }
    section(fonts_.semibold, "Quem decidiu as ações desta pessoa");
    const std::uint32_t counts[] = {d.decided_utility, d.decided_neural, d.decided_llm, d.decided_fallback, d.decided_replay};
    const char* keys[] = {"utility", "neural", "llm", "fallback", "replay"};
    std::uint32_t total = 0;
    for (auto c : counts) total += c;
    for (std::size_t i = 0; i < std::size(keys); ++i)
        score_bar(std::string(pt::source(keys[i])), total ? static_cast<float>(counts[i]) / static_cast<float>(total) : 0, 110,
                  std::to_string(counts[i]), source_rgb(keys[i]));
    kv("Recusadas pelo mundo", std::to_string(d.decided_invalid));
    section(fonts_.semibold, "Predisposições herdadas (genoma)");
    for (const auto& g : d.genome) score_bar(std::string(pt::genome(g.name)), g.value / 100.0f, 170, std::format("{:.0f}", g.value), 0x2BA3A3);
}

void Viewer::brain_neurons(const view::BrainRecord& b) {
    section(fonts_.semibold, "Última escolha, neurônio a neurônio");
    if (b.neurons.empty()) {
        text_col(kMuted, "A rede ainda não avaliou nenhuma escolha desta pessoa.");
        return;
    }
    kv("Ação avaliada", std::string(pt::action(b.last_action)));
    kv("Valor previsto", dec(b.last_value, 3), 0, "Viés de saída + soma de ativação × peso de saída de cada neurônio.");
    std::vector<std::size_t> order(b.neurons.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    const auto part = [&](std::size_t i) { return b.neurons[i].activation * b.neurons[i].out_weight; };
    std::ranges::sort(order, [&](std::size_t x, std::size_t y) { return std::abs(part(x)) > std::abs(part(y)); });
    const float rows = static_cast<float>(std::min<std::size_t>(order.size(), 12) + 1);
    if (ImGui::BeginTable("neurons", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                          ImVec2(0, rows * (ImGui::GetTextLineHeightWithSpacing() + 4)))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        for (const char* h : {"Neurônio", "Ativação", "Peso de saída", "Contribuição", "Entrada (L2)"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (auto i : order) {
            const auto& n = b.neurons[i];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            text_col(kInk, std::to_string(i + 1));
            ImGui::TableSetColumnIndex(1);
            text_col(n.activation > 0 ? kInk : kMuted, dec(n.activation, 3));
            ImGui::TableSetColumnIndex(2);
            text_col(kInk, signed_dec(n.out_weight, 3));
            ImGui::TableSetColumnIndex(3);
            text_col(part(i) > 0 ? kOk : part(i) < 0 ? kError : kMuted, part(i) == 0 ? std::string("0") : signed_dec(part(i), 4));
            ImGui::TableSetColumnIndex(4);
            text_col(kInk, dec(n.in_norm, 3));
        }
        ImGui::EndTable();
    }
    if (b.inputs == 0 || b.input_weights.size() != b.inputs * b.neurons.size()) return;
    section(fonts_.semibold, "Pesos de entrada");
    text_col(kMuted, std::format("Uma linha por neurônio, uma coluna por entrada ({}). Azul positivo, vermelho negativo.", b.inputs));
    float peak = 0;
    for (float w : b.input_weights) peak = std::max(peak, std::abs(w));
    const float width = ImGui::GetContentRegionAvail().x;
    const float cw = width / static_cast<float>(b.inputs), ch = std::clamp(160.0f / static_cast<float>(b.neurons.size()), 3.0f, 10.0f);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    auto* dl = ImGui::GetWindowDrawList();
    for (std::size_t h = 0; h < b.neurons.size(); ++h)
        for (std::size_t i = 0; i < b.inputs; ++i) {
            const float w = b.input_weights[h * b.inputs + i];
            if (w == 0 || peak == 0) continue;
            const ImVec2 p0(o.x + cw * static_cast<float>(i), o.y + ch * static_cast<float>(h));
            dl->AddRectFilled(p0, ImVec2(p0.x + cw, p0.y + ch), col(w > 0 ? kAccent : kError, std::min(1.0f, std::abs(w) / peak)));
        }
    ImGui::Dummy(ImVec2(width, ch * static_cast<float>(b.neurons.size())));
    if (ImGui::IsItemHovered() && cw > 0 && ch > 0) {
        const auto m = ImGui::GetMousePos();
        const auto i = static_cast<std::size_t>((m.x - o.x) / cw), h = static_cast<std::size_t>((m.y - o.y) / ch);
        if (i < b.inputs && h < b.neurons.size()) ImGui::SetTooltip("neurônio %zu, entrada %zu: %+.4f", h + 1, i + 1, b.input_weights[h * b.inputs + i]);
    }
    text_col(kMuted, std::format("Maior peso em módulo: {}", dec(peak, 3)));
}

void Viewer::tab_mind() {
    if (const auto m = host_->mind_detail()) draw_mind_panel(*m, fonts_.semibold);
    else unavailable("Mente", "Psyche desligado nesta configuração (psyche.enabled), ou ainda carregando a pessoa.");
}

void Viewer::tab_personality(const view::AgentDetail& d) {
    section(fonts_.semibold, "Traços de personalidade", true);
    text_col(kMuted, "Barra = hoje. Entre parênteses, quando mudou: temperamento herdado ao nascer e a diferença.");
    for (const auto& t : d.personality) {
        float base = t.value;
        for (const auto& m : d.temperament)
            if (m.name == t.name) base = m.value;
        const float delta = t.value - base;
        score_bar(std::string(pt::trait(t.name)), t.value / 100.0f, 130,
                  std::abs(delta) >= 0.5f ? std::format("{:.0f} ({:.0f}, {:+.0f})", t.value, base, delta) : std::format("{:.0f}", t.value));
    }
    section(fonts_.semibold, "Motivações");
    text_col(kMuted, "Peso atual, ponto de equilíbrio (temperamento) e recompensa recebida em cada motivação.");
    for (std::size_t i = 0; i < d.motives.size(); ++i) {
        const auto& m = d.motives[i];
        score_bar(std::string(pt::drive(m.drive)), m.weight, 130, dec(m.weight), 0xD99A1E);
        ImGui::Indent(130);
        text_col(kMuted, std::format("equilíbrio {} · recompensa {}", dec(m.set_point), signed_dec(m.received)));
        if (d.motive_history.size() >= 2) {
            std::vector<float> v;
            for (const auto& h : d.motive_history) v.push_back(i < h.weights.size() ? h.weights[i] : 0.0f);
            ImGui::SameLine(0, 10);
            sparkline(std::format("mot{}", i).c_str(), v, std::max(40.0f, ImGui::GetContentRegionAvail().x), ImGui::GetTextLineHeight(), 0xD99A1E, 0, 1);
        }
        ImGui::Unindent(130);
    }
    section(fonts_.semibold, "Predisposições herdadas");
    for (const auto& g : d.genome) score_bar(std::string(pt::genome(g.name)), g.value / 100.0f, 170, std::format("{:.0f}", g.value), 0x2BA3A3);
}

void Viewer::tab_beliefs(const view::AgentDetail& d) {
    section(fonts_.semibold, "Crenças, valores e ética", true);
    text_col(kInk, "Crenças sobre a própria competência, sobre os outros e hipóteses sobre o mundo ficam na aba Mente.");
    text_col(kMuted, "Elas só existem com a psique ligada (psyche.enabled).");
    if (text_button("Abrir a aba Mente", false, 26)) tab_ = Tab::Mind;
    if (!d.citizen.on)
        unavailable("Valores morais e ética", "Não há estado de valores; o comportamento social vem de personalidade, motivações e laços.");
    if (d.citizen.on) {
        section(fonts_.semibold, "Valores");
        for (const auto& c : d.citizen.culture) score_bar(std::string(pt::culture(c.name)), c.value, 170, dec(c.value), 0x9C7BEA);
        text_col(kMuted, "Mudam nas conversas e ligações com quem a pessoa confia.");
        unavailable("Ética, ideologia e normas", "Não modeladas.");
    } else {
        unavailable("Religião, ideologia, normas", "Não modeladas.");
    }
    text_col(kMuted, "O que existe hoje e mais se aproxima: traços (aba Personalidade), motivação de altruísmo e confiança nos laços (aba Relações).");
}

void Viewer::tab_memory(const view::Frame& f, const view::AgentDetail& d) {
    const pt::NameOf who = [this](std::int32_t i) { return name(i); };
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 190);
    ImGui::InputTextWithHint("##msearch", "Buscar nas memórias", memory_search_, sizeof memory_search_);
    ImGui::SameLine(0, 6);
    segmented("msort", {"Recentes", "Relevância", "Emoção"}, memory_sort_, 28);
    std::vector<const view::MemoryRecord*> list;
    const std::string q = lower(memory_search_);
    std::vector<std::string> texts;
    for (const auto& m : d.memories) {
        auto t = pt::memory(m.kind, m.other, m.resource, m.amount, m.x, m.y, m.repeats, who);
        if (!q.empty() && lower(t).find(q) == std::string::npos) continue;
        list.push_back(&m);
    }
    if (memory_sort_ == 1) std::ranges::stable_sort(list, [](auto a, auto b) { return a->score > b->score; });
    if (memory_sort_ == 2) std::ranges::stable_sort(list, [](auto a, auto b) { return std::abs(a->valence) > std::abs(b->valence); });
    section(fonts_.semibold, std::format("Memórias ({} de {})", list.size(), d.memories.size()), true);
    if (list.empty()) text_col(kMuted, d.memories.empty() ? "Nenhuma memória ainda." : "Nenhuma memória com essa busca.");
    for (const auto* m : list) {
        const std::uint32_t ink = m->valence > 0.2f ? kOk : m->valence < -0.2f ? kError : kInk;
        timed_line(when(m->tick, f.day), pt::memory(m->kind, m->other, m->resource, m->amount, m->x, m->y, m->repeats, who), ink,
                   std::format("{:.2f}", m->score));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Relevância agora %.2f · emoção %+.2f", m->score, m->valence);
    }
    section(fonts_.semibold, std::format("Lugares conhecidos ({})", d.places.size()));
    for (const auto& p : d.places) {
        std::string src = p.told_by >= 0 ? "contado por " + name(p.told_by) : std::string("visto");
        timed_line(when(p.seen, f.day), std::format("{} em ({}, {})", pt::place(p.kind, p.resource), p.x, p.y), kInk,
                   std::format("{:.0f}% · {}", p.confidence * 100, src));
    }
    text_col(kMuted, "Memória é o que a pessoa lembra; não é aprendizado da rede neural.");
}

void Viewer::ego_graph(const view::AgentDetail& d, float height) {
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("ego", ImVec2(w, height));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + height), col(kSheet), 6);
    const ImVec2 c(p.x + w * 0.5f, p.y + height * 0.5f);
    const float r = std::min(w, height) * 0.5f - 22;
    const std::size_t n = std::min<std::size_t>(d.ties.size(), 40);
    std::int32_t hovered = -1;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& t = d.ties[i];
        // Golden-angle spacing keeps the closest ties, which come first, spread around the centre.
        const float ang = 2.39996323f * static_cast<float>(i);
        const float dist = r * (1.0f - 0.6f * std::clamp(t.familiarity, 0.0f, 1.0f));
        const ImVec2 q(c.x + std::cos(ang) * dist, c.y + std::sin(ang) * dist);
        const float thick = 1.0f + std::min(4.0f, static_cast<float>(t.interactions) / 10.0f);
        dl->AddLine(c, q, col(affinity_rgb(t.affinity), 0.7f), thick);
        const bool kin = std::ranges::any_of(d.family, [&](const auto& k) { return static_cast<std::int32_t>(k.id) == t.other; });
        dl->AddCircleFilled(q, 7, col(affinity_rgb(t.affinity)));
        if (kin) dl->AddCircle(q, 10, col(0x6E8FEA), 0, 2);
        const ImVec2 m = ImGui::GetMousePos();
        if ((m.x - q.x) * (m.x - q.x) + (m.y - q.y) * (m.y - q.y) < 100) hovered = static_cast<std::int32_t>(i);
        if (n <= 16) dl->AddText(ImVec2(q.x + 9, q.y - 7), col(kSoft), t.name.c_str());
    }
    dl->AddCircleFilled(c, 10, col(kAccent));
    dl->AddText(ImVec2(c.x + 12, c.y - 7), col(kInk), d.name.c_str());
    if (hovered >= 0 && ImGui::IsItemHovered()) {
        const auto& t = d.ties[static_cast<std::size_t>(hovered)];
        ImGui::SetTooltip("%s\nAfinidade %+.2f · confiança %+.2f · familiaridade %.2f\n%d interações · %d cooperações · %d conflitos\nClique para abrir",
                          t.name.c_str(), t.affinity, t.trust, t.familiarity, t.interactions, t.cooperations, t.conflicts);
        if (ImGui::IsItemClicked()) select(t.other);
    }
    if (d.ties.size() > n) text_col(kMuted, std::format("Mostrando os {} laços mais próximos de {}.", n, d.ties.size()));
    text_col(kMuted, "Mais perto do centro = mais familiar. Cor = afinidade. Espessura = interações. Anel azul = família.");
}

void Viewer::tab_relations(const view::AgentDetail& d) {
    int view_mode = relation_graph_ ? 0 : 1;
    if (segmented("rview", {"Grafo", "Lista"}, view_mode, 28)) relation_graph_ = view_mode == 0;
    ImGui::SameLine(0, 8);
    ImGui::SetNextItemWidth(170);
    const char* sorts[] = {"Mais próximos", "Afinidade", "Confiança", "Interações", "Conflitos", "Mais recentes"};
    ImGui::Combo("##rsort", &relation_sort_, sorts, IM_ARRAYSIZE(sorts));
    std::size_t friends = 0, hostile = 0, negative = 0;
    float lo = 1;
    for (const auto& t : d.ties) {
        friends += t.affinity >= 0.35f;
        hostile += t.affinity <= -0.25f && t.interactions >= 2;
        negative += t.affinity < 0;
        lo = std::min(lo, t.affinity);
    }
    text_col(kMuted, std::format("{} laços · {} amizades (afinidade ≥ 0,35) · {} hostis (≤ -0,25 com 2+ interações) · {} negativos{}", d.ties.size(),
                                 friends, hostile, negative, d.ties.empty() ? std::string() : std::format(" · menor afinidade {:+.2f}", lo)));
    if (relation_graph_) {
        ego_graph(d, std::min(360.0f, ImGui::GetContentRegionAvail().x));
        return;
    }
    std::vector<const view::TieRecord*> ties;
    for (const auto& t : d.ties) ties.push_back(&t);
    auto by = [&](auto key) { std::ranges::stable_sort(ties, [&](auto a, auto b) { return key(a) > key(b); }); };
    switch (relation_sort_) {
        case 1: by([](auto t) { return t->affinity; }); break;
        case 2: by([](auto t) { return t->trust; }); break;
        case 3: by([](auto t) { return t->interactions; }); break;
        case 4: by([](auto t) { return t->conflicts; }); break;
        case 5: by([](auto t) { return t->last; }); break;
        default: break;
    }
    if (ImGui::BeginTable("ties", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Pessoa", 0, 3);
        ImGui::TableSetupColumn("Afinidade", 0, 1.3f);
        ImGui::TableSetupColumn("Confiança", 0, 1.3f);
        ImGui::TableSetupColumn("Familiar", 0, 1.2f);
        ImGui::TableSetupColumn("Inter.", 0, 1);
        ImGui::TableSetupColumn("Coop./confl.", 0, 1.4f);
        ImGui::TableHeadersRow();
        for (const auto* t : ties) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const bool kin = std::ranges::any_of(d.family, [&](const auto& k) { return static_cast<std::int32_t>(k.id) == t->other; });
            person_link(t->other, kin ? t->name + " (família)" : t->name);
            ImGui::TableSetColumnIndex(1);
            text_col(affinity_rgb(t->affinity), std::format("{:+.2f}", t->affinity));
            ImGui::TableSetColumnIndex(2);
            text_col(kInk, std::format("{:+.2f}", t->trust));
            ImGui::TableSetColumnIndex(3);
            text_col(kInk, dec(t->familiarity));
            ImGui::TableSetColumnIndex(4);
            text_col(kInk, std::to_string(t->interactions));
            ImGui::TableSetColumnIndex(5);
            text_col(t->conflicts ? kError : kInk, std::format("{} / {}", t->cooperations, t->conflicts));
        }
        ImGui::EndTable();
    }
    unavailable("Reputação", "A engine não guarda reputação pública; só o laço de cada pessoa com cada outra.");
}

void Viewer::family_tree(const view::AgentDetail& d) {
    if (!census_) {
        text_col(kMuted, "Lendo o censo para montar a árvore.");
        return;
    }
    const auto& rows = census_->rows;
    if (children_built_for_ != census_) {
        children_offsets_.assign(rows.size() + 1, 0);
        for (const auto& r : rows) {
            if (r.mother >= 0 && static_cast<std::size_t>(r.mother) < rows.size()) ++children_offsets_[static_cast<std::size_t>(r.mother) + 1];
            if (r.father >= 0 && static_cast<std::size_t>(r.father) < rows.size()) ++children_offsets_[static_cast<std::size_t>(r.father) + 1];
        }
        for (std::size_t i = 1; i < children_offsets_.size(); ++i) children_offsets_[i] += children_offsets_[i - 1];
        children_.assign(children_offsets_.back(), 0);
        auto fill = children_offsets_;
        for (const auto& r : rows) {
            if (r.mother >= 0 && static_cast<std::size_t>(r.mother) < rows.size()) children_[fill[static_cast<std::size_t>(r.mother)]++] = r.id;
            if (r.father >= 0 && static_cast<std::size_t>(r.father) < rows.size()) children_[fill[static_cast<std::size_t>(r.father)]++] = r.id;
        }
        children_built_for_ = census_;
    }
    auto kids = [&](std::uint32_t id) {
        return std::span<const std::uint32_t>(children_.data() + children_offsets_[id], children_offsets_[id + 1] - children_offsets_[id]);
    };
    auto person = [&](std::int32_t id) {
        if (id < 0 || static_cast<std::size_t>(id) >= rows.size()) return;
        const auto& r = rows[static_cast<std::size_t>(id)];
        person_link(id, std::format("{}{}", census_->name(r.id), r.alive() ? "" : " †"), r.alive() ? 0 : kMuted);
        ImGui::SameLine(0, 4);
        text_col(kMuted, std::format("{:.0f}", r.age));
    };
    auto parents = [&](std::int32_t id) -> std::pair<std::int32_t, std::int32_t> {
        if (id < 0 || static_cast<std::size_t>(id) >= rows.size()) return {-1, -1};
        return {rows[static_cast<std::size_t>(id)].mother, rows[static_cast<std::size_t>(id)].father};
    };
    const auto me = static_cast<std::int32_t>(d.id);
    const auto [mo, fa] = parents(me);
    section(fonts_.semibold, "Avós");
    bool any = false;
    for (const auto p : {mo, fa}) {
        const auto [g1, g2] = parents(p);
        for (const auto g : {g1, g2})
            if (g >= 0) {
                person(g);
                any = true;
            }
    }
    if (!any) text_col(kMuted, "Não registrados (fundadores não têm pais no mundo).");
    section(fonts_.semibold, "Pais");
    if (mo < 0 && fa < 0) text_col(kMuted, "Fundador: chegou ao mundo sem pais.");
    for (const auto p : {mo, fa})
        if (p >= 0) person(p);
    section(fonts_.semibold, "Irmãos");
    std::vector<std::uint32_t> sibs;
    for (const auto p : {mo, fa})
        if (p >= 0)
            for (const auto k : kids(static_cast<std::uint32_t>(p)))
                if (k != d.id && std::ranges::find(sibs, k) == sibs.end()) sibs.push_back(k);
    if (sibs.empty()) text_col(kMuted, "Nenhum.");
    for (const auto k : sibs) person(static_cast<std::int32_t>(k));
    section(fonts_.semibold, "Descendentes");
    std::size_t total = 0;
    std::vector<std::uint32_t> level(kids(d.id).begin(), kids(d.id).end());
    for (int gen = 1; !level.empty() && gen <= 6; ++gen) {
        text_col(kMuted, gen == 1 ? std::string("Filhos") : gen == 2 ? std::string("Netos") : std::format("Geração +{}", gen));
        std::vector<std::uint32_t> next;
        for (const auto k : level) {
            ImGui::Indent(12);
            person(static_cast<std::int32_t>(k));
            ImGui::Unindent(12);
            for (const auto g : kids(k))
                if (std::ranges::find(next, g) == next.end()) next.push_back(g);
        }
        total += level.size();
        level = std::move(next);
    }
    if (total == 0) text_col(kMuted, "Nenhum.");
}

void Viewer::tab_family(const view::AgentDetail& d) {
    section(fonts_.semibold, "Família próxima", true);
    if (d.family.empty()) text_col(kMuted, "Ninguém da família vivo ou registrado.");
    for (const auto& k : d.family) {
        text_col(kMuted, std::string(pt::relation(k.relation)));
        ImGui::SameLine(110);
        person_link(static_cast<std::int32_t>(k.id), k.alive ? k.name : k.name + " †", k.alive ? 0 : kMuted);
        ImGui::SameLine(0, 6);
        text_col(kMuted, std::format("{} anos", k.age));
    }
    if (d.home >= 0) {
        ImGui::Dummy(ImVec2(0, 2));
        if (text_button("Mostrar quem mora na mesma casa", false, 28)) {
            query_.filter = {};
            query_.filter.household = d.home;
            prefs_.left_open = true;
        }
    }
    family_tree(d);
}

void Viewer::tab_goals(const view::AgentDetail& d) {
    section(fonts_.semibold, "Objetivo imediato", true);
    if (!d.alive) text_col(kMuted, "Morreu.");
    else {
        std::string g(pt::action(d.action));
        if (d.approaching) g += std::format(", indo para ({}, {}), {} passos", d.dest_x, d.dest_y, d.path.size());
        if (d.deciding) g += ". Decidindo o próximo passo";
        text_col(kInk, g);
    }
    section(fonts_.semibold, "Motivações dominantes");
    std::vector<const view::DriveRecord*> m;
    for (const auto& x : d.motives) m.push_back(&x);
    std::ranges::sort(m, [](auto a, auto b) { return a->weight > b->weight; });
    for (std::size_t i = 0; i < std::min<std::size_t>(m.size(), 3); ++i)
        score_bar(std::string(pt::drive(m[i]->drive)), m[i]->weight, 130, dec(m[i]->weight), 0xD99A1E);
    section(fonts_.semibold, "Valor aprendido de cada ação");
    text_col(kMuted, "Estatística de tentativas e sucessos (não é a rede neural).");
    for (const auto& s : d.strategy)
        kv(std::string(pt::action(s.action)), std::format("{} de {} deram certo · valor {:+.2f}", s.successes, s.tries, s.value));
    if (d.strategy.empty()) text_col(kMuted, "Nenhuma ação tentada ainda.");
    text_col(kMuted, "Metas que a própria pessoa formula aparecem na aba Mente quando a psique está ligada (psyche.enabled).");
    unavailable("Planos de várias etapas", "A engine escolhe uma ação por vez; não há planejamento encadeado.");
}

void Viewer::tab_knowledge(const view::AgentDetail& d) {
    section(fonts_.semibold, "Habilidades", true);
    for (const auto& k : d.skills) score_bar(std::string(pt::skill(k.name)), k.value, 110, std::format("{:.0f}%", k.value * 100));
    section(fonts_.semibold, "Conhecimento do mundo");
    kv("Lugares conhecidos", std::to_string(d.places.size()));
    std::size_t told = 0;
    for (const auto& p : d.places) told += p.told_by >= 0;
    kv("Aprendidos por conversa", std::to_string(told));
    kv("Ações já tentadas", std::to_string(d.strategy.size()));
    if (d.citizen.on) {
        kv("Escolaridade", std::format("{:.0f}%", d.citizen.education * 100), 0, "Sobe estudando na escola; conta no salário.");
        unavailable("Invenção de técnicas", "A tecnologia vem pronta de fora; ninguém inventa.");
    } else {
        unavailable("Ideias, técnicas e tecnologias", "Não modeladas; não há árvore de tecnologia nem invenção.");
    }
}

void Viewer::tab_economy(const view::AgentDetail& d) {
    section(fonts_.semibold, "Bens", true);
    int carried = 0;
    for (const auto& it : d.inventory) {
        kv(std::string(pt::resource(it.resource)), std::to_string(it.count));
        carried += it.count;
    }
    if (d.inventory.empty()) text_col(kMuted, "Não carrega nada.");
    kv("Capacidade", std::format("{} de {}", carried, d.carry_capacity));
    kv("Casa", d.home >= 0 ? std::format("casa {}", d.home) : std::string("sem casa"));
    kv("Armazém comum", d.commons_balance == 0 ? std::string("guardou o mesmo que pegou")
                        : d.commons_balance > 0 ? std::format("guardou {} a mais", d.commons_balance)
                                                : std::format("pegou {} a mais", -d.commons_balance));
    if (!d.citizen.on) {
        unavailable("Moeda, preços, salário e propriedade", "A economia é de troca direta e armazém comum; não há moeda nem mercado.");
        return;
    }
    const auto& c = d.citizen;
    section(fonts_.semibold, "Trabalho e dinheiro");
    kv("Profissão", std::string(pt::occupation(c.job)));
    if (c.mayor) kv("Cargo", "prefeito");
    if (c.candidate) kv("Eleição", "candidato");
    kv("Dinheiro", pt::money(c.money));
    kv("Ganhou na vida", pt::money(c.earned), 0, "Salários e vendas antes do imposto.");
    kv("Turnos hoje", std::format("{} de 2", c.shifts_today));
    std::string owned;
    for (const auto& i : c.devices) owned += (owned.empty() ? "" : ", ") + std::string(pt::item(i));
    kv("Bens", owned.empty() ? std::string("nenhum") : owned);
}

void Viewer::tab_decisions(const view::Frame& f, const view::AgentDetail& d, const view::Summary* s) {
    const pt::NameOf who = [this](std::int32_t i) { return name(i); };
    section(fonts_.semibold, "Mecanismos", true);
    const std::uint32_t counts[] = {d.decided_utility, d.decided_neural, d.decided_llm, d.decided_fallback, d.decided_replay};
    const char* keys[] = {"utility", "neural", "llm", "fallback", "replay"};
    for (std::size_t i = 0; i < std::size(keys); ++i) {
        if (i) ImGui::SameLine(0, 6);
        chip(std::format("{} {}", pt::source(keys[i]), counts[i]), kPill, source_rgb(keys[i]));
    }
    if (s && s->cognition_mode == "baseline") text_col(kMuted, "Modo só regras: o LLM não é chamado neste mundo.");
    std::vector<std::string> filters = {"Todas"};
    for (const auto* k : keys) filters.emplace_back(pt::source(k));
    int sel = decision_filter_ + 1;
    if (segmented("dfilter", filters, sel, 26)) decision_filter_ = sel - 1;
    section(fonts_.semibold, "Histórico recente");
    if (d.decisions.empty()) text_col(kMuted, "Nenhuma decisão ainda.");
    for (auto it = d.decisions.rbegin(); it != d.decisions.rend(); ++it) {
        const auto& r = *it;
        if (decision_filter_ >= 0 && r.source != keys[decision_filter_]) continue;
        timed_line(when(r.tick, f.day), pt::decision(r.action, r.resource, r.amount, r.has_place, r.x, r.y, r.target, who), kInk,
                   std::string(pt::source(r.source)));
        ImGui::Indent(50);
        if (!r.reason.empty()) wrapped_col(kSoft, std::format("“{}”", r.reason));
        const bool failed = r.outcome.starts_with("failed") || r.outcome.starts_with("rejected");
        if (r.outcome.empty()) dot_line(0xB7BDB9, kMuted, "Em andamento");
        else dot_line(failed ? 0xD9622B : kOk, failed ? 0x9A4317 : kSoft, pt::outcome(r.outcome, who));
        ImGui::Unindent(50);
    }
    text_col(kMuted, "O prompt completo da última decisão com LLM está na aba Técnico.");
}

void Viewer::tab_life(const view::AgentDetail& d) {
    section(fonts_.semibold, std::format("Eventos da vida ({})", d.life.size()), true);
    if (d.life.empty()) text_col(kMuted, "Nenhum evento notável registrado.");
    const int today = frame_ ? frame_->day : 0;
    for (const auto& it : d.life) timeline_item(it, today, true);
    if (d.life_truncated) text_col(kMuted, "Eventos de rotina mais antigos saíram da memória; nascimentos, mortes e casais ficam.");
}

void Viewer::tab_technical(const view::AgentDetail& d) {
    section(fonts_.semibold, "Prompt da decisão com LLM", true);
    if (d.prompt_system.empty() && d.prompt_user.empty()) {
        text_col(kMuted, "Sem prompt: esta pessoa ainda não decidiu pelo LLM neste processo, ou o modo não usa LLM.");
    } else {
        if (text_button("Copiar prompt", false, 26)) ImGui::SetClipboardText((d.prompt_system + "\n\n" + d.prompt_user).c_str());
        text_col(kMuted, "Sistema");
        ImGui::InputTextMultiline("##psys", const_cast<char*>(d.prompt_system.c_str()), d.prompt_system.size() + 1, ImVec2(-1, 120),
                                  ImGuiInputTextFlags_ReadOnly);
        text_col(kMuted, "Usuário");
        ImGui::InputTextMultiline("##puser", const_cast<char*>(d.prompt_user.c_str()), d.prompt_user.size() + 1, ImVec2(-1, 220),
                                  ImGuiInputTextFlags_ReadOnly);
    }
    section(fonts_.semibold, "Ações permitidas agora");
    std::string acts;
    for (const auto& a : d.allowed_actions) acts += (acts.empty() ? "" : ", ") + std::string(pt::action(a));
    wrapped_col(kInk, acts.empty() ? std::string("-") : acts);
    section(fonts_.semibold, "Identificação");
    kv("ID", std::to_string(d.id));
    kv("Posição", std::format("({}, {})", d.x, d.y));
    kv("Passos até o destino", std::to_string(d.path.size()));
    section(fonts_.semibold, "Uso do LLM por esta pessoa");
    if (d.llm_calls == 0) {
        text_col(kMuted, "Nenhuma resposta do LLM chegou para esta pessoa.");
    } else {
        kv("Respostas recebidas", thousands(d.llm_calls), 0, "Só as que viraram decisão; tentativas com falha contam no total do mundo (aba Cognição).");
        kv("Tokens de entrada · gerados", std::format("{} · {}", thousands(static_cast<std::int64_t>(d.llm_prompt_tokens)),
                                                      thousands(static_cast<std::int64_t>(d.llm_gen_tokens))));
        kv("Latência média · máxima", std::format("{} ms · {} ms", dec(d.llm_latency_mean_ms, 0), dec(d.llm_latency_max_ms, 0)));
        kv("Espera média na fila", std::format("{} ms", dec(d.llm_queue_mean_ms, 0)));
    }
}

}  // namespace ase::viewer
