#include "mind_panel.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <string>

#include "ui.hpp"

namespace ase::viewer {

namespace {

const char* tr(const std::string& k) {
    static const std::map<std::string, const char*> t = {
        {"first_success", "primeira vez que conseguiu"}, {"first_failure", "primeira falha"}, {"bonded", "formou casal"},
        {"child_born", "nasceu um filho"}, {"kin_died", "morte na família"}, {"saw_death", "viu alguém morrer"},
        {"gift_received", "recebeu um presente"}, {"help_refused", "ajuda recusada"}, {"help_received", "recebeu ajuda"},
        {"joined_group", "entrou num grupo"}, {"founded_group", "fundou um grupo"}, {"built", "construiu"},
        {"learned_from_other", "aprendeu com alguém"}, {"taught_other", "ensinou alguém"}, {"contradiction", "contradição percebida"},
        {"hypothesis_supported", "hipótese confirmada"}, {"hypothesis_refuted", "hipótese refutada"}, {"goal_set", "definiu objetivo"},
        {"goal_reached", "atingiu objetivo"}, {"goal_abandoned", "abandonou objetivo"}, {"reflection", "refletiu"},
        {"hardship", "dias de privação"}, {"came_of_age", "tornou-se adulto"}, {"surprise", "surpresa"},
        {"lived", "vivido"}, {"told", "contado"}, {"inferred", "inferido"}, {"imagined", "imaginado"}, {"reflected", "reflexão (modelo de linguagem)"},
        {"proposed", "proposta"}, {"supported", "sustentada"}, {"refuted", "refutada"}, {"abandoned", "abandonada"}, {"untestable", "sem teste possível"},
        {"outcome", "resultado"}, {"person", "pessoa"}, {"death", "morte"}, {"self", "si mesmo"}, {"nature", "natureza"}, {"language", "linguagem"},
        {"master", "dominar"}, {"investigate", "investigar"}, {"bond", "aproximar-se"}, {"provide", "prover"}, {"explore", "explorar"},
        {"need", "necessidade"}, {"surprise", "surpresa"}, {"social", "social"}, {"goal", "objetivo"}, {"curiosity", "curiosidade"},
        {"craft", "construção"}, {"self_care", "cuidado de si"}, {"sociability", "sociabilidade"}, {"generosity", "generosidade"},
        {"exploration", "exploração"}, {"industry", "trabalho"}, {"none", "nenhuma"},
        {"night", "é noite"}, {"hungry", "com fome"}, {"thirsty", "com sede"}, {"tired", "cansado"}, {"crowded", "muita gente perto"},
        {"alone", "sozinho"}, {"target_trusted", "o outro é de confiança"}, {"target_unknown", "o outro é estranho"},
    };
    auto it = t.find(k);
    return it == t.end() ? k.c_str() : it->second;
}

std::string at(std::uint64_t tick) { return std::format("D{} {}", tick / 144, ui::hhmm(tick)); }

std::string pct(float v) { return v < 0 ? std::string(ui::kNA) : std::format("{:.0f}%", v * 100.0f); }

struct Selection {
    std::int64_t agent = -1;
    std::uint32_t id = 0;  // selected life event, hypothesis, question or reflection id (ids are unique per agent)
};
Selection g_sel;

bool link(std::uint32_t id, const std::string& label) {
    ImGui::PushID(static_cast<int>(id));
    const bool selected = g_sel.id == id;
    const bool clicked = ImGui::Selectable(label.c_str(), selected);
    ImGui::PopID();
    if (clicked) g_sel.id = id;
    return clicked;
}

std::string life_label(const view::MindLifeEvent& e) {
    std::string s = std::format("E{}  {}  {}", e.id, at(e.tick), tr(e.kind));
    if (!e.other.empty()) s += " · " + e.other;
    if (e.action != "idle" && !e.action.empty()) s += " · " + e.action;
    s += std::format("  [{}]", tr(e.provenance));
    return s;
}

std::string hypothesis_label(const view::MindHypothesis& h) {
    if (!h.text.empty()) return std::format("H{} \"{}\"", h.id, h.text);
    return std::format("H{} {} vai {} quando {}", h.id, h.action, h.lower_when_present ? "pior" : "melhor", tr(h.feature));
}

std::string question_label(const view::MindQuestion& q) {
    if (!q.text.empty()) return std::format("Q{} \"{}\"", q.id, q.text);
    if (q.topic == "death") return std::format("Q{} morte de {} sem explicação", q.id, q.other);
    if (q.topic == "self") return std::format("Q{} não sabe mais o quanto domina {}", q.id, q.action);
    return std::format("Q{} por que {} às vezes falha", q.id, q.action);
}

void self_tab(const view::MindDetail& d, ImFont* heading) {
    ui::section(heading, "Interesses (surgem do progresso de aprendizado)", true);
    for (const auto& [k, v] : d.interests) ui::score_bar(tr(k), v, 130, ui::dec(v));
    ui::section(heading, "Conduta que observa em si");
    for (const auto& [k, v] : d.conduct) ui::score_bar(tr(k), v, 130, ui::dec(v));
    ui::section(heading, "Competência: o que acredita × o que acontece");
    ImGui::PushTextWrapPos(0);
    ui::wrapped_col(ui::kMuted, "\"Real recente\" é medido pelo motor para avaliação; a pessoa não tem acesso a esse número.");
    ImGui::PopTextWrapPos();
    if (ImGui::BeginTable("acts", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        for (const char* h : {"ação", "acredita", "real recente", "prevê agora", "progresso", "n"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (const auto& a : d.actions) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted((a.action + (a.unpredictable ? " (imprevisível)" : "")).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(a.n ? pct(a.believed).c_str() : ui::kNA);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pct(a.actual_recent).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pct(a.p_now).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ui::signed_dec(a.learning_progress).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(std::to_string(a.experiences).c_str());
        }
        ImGui::EndTable();
    }
}

void world_tab(const view::MindDetail& d, ImFont* heading) {
    ui::section(heading, "Modelo do mundo (aprendido só com a própria experiência)", true);
    ui::kv("Atualizações", std::to_string(d.world_updates));
    ui::kv("Parâmetros", std::to_string(d.world_parameters));
    ui::kv("Norma dos pesos (deriva desde zero)", ui::dec(d.world_weight_norm));
    ui::section(heading, "Metacognição");
    ui::kv("Brier (menor é melhor)", ui::dec(d.brier, 3));
    ui::kv("Erro de calibração (ECE)", ui::dec(d.ece, 3));
    ui::kv("Calibração aprendida", std::format("ganho {} · deslocamento {}", ui::dec(d.calibration_gain), ui::signed_dec(d.calibration_offset)));
    ui::kv("Revisões de crença", std::to_string(d.belief_revisions));
    ui::kv("Revisões de estratégia", std::to_string(d.strategy_reviews));
    ui::kv("Atenção agora", tr(d.attention));
    ui::kv("Acerto do modelo da própria atenção", pct(d.attention_schema_accuracy));
    if (!d.contradictions.empty()) {
        ui::section(heading, "Contradições percebidas");
        for (const auto& c : d.contradictions)
            ui::timed_line(at(c.tick), std::format("{}: acreditava {} · observou {}", c.belief, ui::dec(c.believed), ui::dec(c.observed)), ui::kInk);
    }
    ui::section(heading, "Previsões recentes");
    for (const auto& p : d.recent_predictions)
        ui::timed_line(at(p.tick),
                       std::format("{}: previu {} (confiança {}){}", p.action, pct(p.p), pct(p.confidence), p.unknown ? " · sabia que não sabia" : ""),
                       p.success == (p.p >= 0.5f) ? ui::kInk : ui::kMuted, p.success ? "deu certo" : "falhou");
}

void beliefs_tab(const view::MindDetail& d, ImFont* heading) {
    ui::section(heading, "Hipóteses", true);
    if (d.hypotheses.empty()) ui::unavailable("Hipóteses", "Ainda não houve surpresa suficiente para propor uma.");
    for (const auto& h : d.hypotheses) {
        link(h.id, hypothesis_label(h));
        ImGui::Indent();
        ui::text_col(ui::kMuted, std::format("{} · {} · confiança {} · {} testes · ganho preditivo {}", tr(h.origin), tr(h.status), pct(h.confidence),
                                             h.tested, ui::signed_dec(h.log_loss_gain)));
        ImGui::Unindent();
    }
    ui::section(heading, "Perguntas");
    for (const auto& q : d.questions) {
        link(q.id, question_label(q) + (q.open ? "" : "  (respondida)"));
        if (!q.categories.empty()) {
            std::string cats;
            for (const auto& c : q.categories) cats += (cats.empty() ? "" : ", ") + c;
            ImGui::Indent();
            ui::text_col(ui::kMuted, "categorias (léxico, só para análise): " + cats);
            ImGui::Unindent();
        }
    }
}

void people_tab(const view::MindDetail& d, ImFont* heading) {
    ui::section(heading, "Modelos de outras pessoas (só do que viu e viveu)", true);
    if (ImGui::BeginTable("tom", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        for (const char* h : {"pessoa", "coopera", "informação certa", "espera que faça", "acerto", "crenças falsas atribuídas"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (const auto& o : d.others) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(o.name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pct(o.cooperation).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pct(o.reliability).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(o.predicted_action.empty() ? ui::kNA : o.predicted_action.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(pct(o.action_accuracy).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(std::format("{} de {}", o.false_beliefs, o.places_told).c_str());
        }
        ImGui::EndTable();
    }
}

void life_tab(const view::MindDetail& d, ImFont* heading) {
    ui::section(heading, "Objetivos próprios", true);
    if (d.goals.empty()) ui::unavailable("Objetivos", "Nenhum definido ainda.");
    for (const auto& g : d.goals)
        ui::timed_line(at(g.set),
                       std::format("{} {}{} · {} · progresso {}", tr(g.kind), g.action == "idle" ? "" : g.action, g.other.empty() ? "" : " " + g.other,
                                   tr(g.origin), pct(g.progress)),
                       g.active ? ui::kInk : ui::kMuted, g.active ? "ativo" : g.reached ? "atingido" : "abandonado");
    ui::section(heading, "Imaginado (nunca vira memória vivida)");
    for (const auto& im : d.imagined)
        ui::timed_line(at(im.tick), std::format("após {}: e se tivesse feito {}? previa {}", im.chosen, im.alternative, pct(im.p_alternative)),
                       ui::kInk, im.resolved ? (im.came_true ? "confirmou" : "errou") : "");
    ui::section(heading, "Autobiografia por capítulo");
    int chapter = -1;
    for (const auto& e : d.life) {
        if (e.chapter != chapter) {
            chapter = e.chapter;
            ui::text_col(ui::kMuted, std::format("Capítulo {}", chapter));
        }
        link(e.id, life_label(e));
    }
}

void reflections_tab(const view::MindDetail& d, ImFont* heading) {
    ui::section(heading, "Reflexões (texto escrito pelo modelo de linguagem a partir das memórias citadas)", true);
    if (d.reflections.empty()) ui::unavailable("Reflexões", "Reflexão em linguagem desligada ou ainda não agendada.");
    for (const auto& r : d.reflections) {
        link(r.id, std::format("R{}  {}  {}", r.id, at(r.tick), r.accepted ? "aceita" : "rejeitada: " + r.rejected_because));
        ImGui::Indent();
        ImGui::PushTextWrapPos(0);
        if (!r.thought.empty()) ui::wrapped_col(ui::kInk, "\"" + r.thought + "\"");
        if (!r.question.empty()) ui::wrapped_col(ui::kInk, "Pergunta: " + r.question);
        if (!r.hypothesis.empty()) ui::wrapped_col(ui::kInk, "Hipótese: " + r.hypothesis);
        std::string cites, effects;
        for (auto c : r.cites) cites += std::format("E{} ", c);
        for (const auto& e : r.effects) effects += e + " ";
        ui::wrapped_col(ui::kMuted, std::format("cita: {}· efeitos: {}· modelo: {}", cites.empty() ? "- " : cites, effects.empty() ? "- " : effects, r.model));
        if (!r.contamination.empty()) {
            std::string terms;
            for (const auto& t : r.contamination) terms += t + " ";
            ui::wrapped_col(ui::kError, "Termos de fora do mundo: " + terms);
        }
        ImGui::PopTextWrapPos();
        ImGui::Unindent();
    }
}

struct Entry {
    std::uint64_t tick;
    std::uint32_t id;
    std::string label;
};

void timeline_tab(const view::MindDetail& d, ImFont* heading) {
    std::vector<Entry> all;
    for (const auto& e : d.life) all.push_back({e.tick, e.id, life_label(e)});
    for (const auto& h : d.hypotheses) all.push_back({h.created, h.id, hypothesis_label(h)});
    for (const auto& q : d.questions) all.push_back({q.asked, q.id, question_label(q)});
    for (const auto& r : d.reflections) all.push_back({r.tick, r.id, std::format("R{} reflexão", r.id)});
    std::stable_sort(all.begin(), all.end(), [](const Entry& a, const Entry& b) { return a.tick < b.tick; });

    const float h = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("mind-timeline", ImVec2(ImGui::GetContentRegionAvail().x * 0.55f, h), ImGuiChildFlags_Borders);
    for (const auto& e : all) link(e.id, e.label);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("mind-links", ImVec2(0, h), ImGuiChildFlags_Borders);
    ui::section(heading, "Origem e consequências", true);
    if (g_sel.id == 0) {
        ui::unavailable("Seleção", "Escolha um item na linha do tempo.");
    } else {
        auto show_ids = [&](const char* title, const std::vector<std::uint32_t>& ids) {
            if (ids.empty()) return;
            ui::text_col(ui::kMuted, title);
            for (auto id : ids)
                for (const auto& e : all)
                    if (e.id == id) link(e.id, e.label);
        };
        for (const auto& h2 : d.hypotheses)
            if (h2.id == g_sel.id) show_ids("veio de", h2.sources);
        for (const auto& q : d.questions)
            if (q.id == g_sel.id) {
                show_ids("veio de", q.sources);
                show_ids("hipóteses ligadas", q.hypotheses);
            }
        for (const auto& r : d.reflections)
            if (r.id == g_sel.id) {
                show_ids("memórias citadas", r.cites);
                show_ids("memórias dadas ao modelo", r.context);
                ImGui::PushTextWrapPos(0);
                ui::wrapped_col(ui::kInk, "\"" + r.thought + "\"");
                ImGui::PopTextWrapPos();
            }
        std::vector<std::uint32_t> after;
        for (const auto& e : d.life)
            if (e.ref == g_sel.id) after.push_back(e.id);
        for (const auto& r : d.reflections)
            if (std::find(r.cites.begin(), r.cites.end(), g_sel.id) != r.cites.end()) after.push_back(r.id);
        for (const auto& q : d.questions)
            if (std::find(q.sources.begin(), q.sources.end(), g_sel.id) != q.sources.end()) after.push_back(q.id);
        show_ids("depois, ligado a isto", after);
    }
    ImGui::EndChild();
}

}  // namespace

void draw_mind_panel(const view::MindDetail& d, ImFont* heading) {
    if (g_sel.agent != d.id) g_sel = Selection{d.id, 0};
    ui::kv("Curiosidade", ui::dec(d.curiosity));
    ui::kv("Surpresa recente", ui::dec(d.surprise));
    ui::kv("Pressão para refletir", ui::dec(d.reflection_pressure));
    ui::kv("Dias seguidos em privação", std::to_string(d.aversive_days), d.aversive_days >= 3 ? ui::kError : 0);
    ImGui::Dummy(ImVec2(0, 4));
    if (!ImGui::BeginTabBar("mind-tabs")) return;
    struct Tab {
        const char* name;
        void (*draw)(const view::MindDetail&, ImFont*);
    };
    static constexpr Tab tabs[] = {{"Si mesmo", self_tab},   {"Mundo e metacognição", world_tab}, {"Crenças", beliefs_tab},
                                   {"Pessoas", people_tab},  {"Vida", life_tab},                   {"Reflexões", reflections_tab},
                                   {"Linha do tempo", timeline_tab}};
    for (const auto& t : tabs)
        if (ImGui::BeginTabItem(t.name)) {
            ImGui::BeginChild(t.name, ImVec2(0, 0));
            t.draw(d, heading);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
    ImGui::EndTabBar();
}

}  // namespace ase::viewer
