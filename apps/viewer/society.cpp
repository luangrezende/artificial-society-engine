#include <algorithm>
#include <cmath>
#include <format>
#include <numeric>

#include "texts_pt.hpp"
#include "ui.hpp"
#include "viewer.hpp"

namespace ase::viewer {

using namespace ui;

namespace {

template <class T, class F>
std::vector<float> per_day(const std::vector<T>& v, F get) {
    std::vector<float> out;
    out.reserve(v.size());
    for (const auto& x : v) out.push_back(static_cast<float>(get(x)));
    return out;
}

void trend(const char* id, const std::string& label, const std::vector<float>& v, std::uint32_t c, const std::string& now) {
    text_col(kMuted, label);
    align_right(ImGui::CalcTextSize(now.c_str()).x);
    text_col(kInk, now);
    if (v.size() >= 2) sparkline(id, v, ImGui::GetContentRegionAvail().x, 30, c);
    else text_col(kMuted, "A série aparece depois do segundo dia simulado.");
}

// One plain sentence under a page title: what the view is about.
void intro(const std::string& text) {
    ImGui::PushTextWrapPos(0);
    wrapped_col(kSoft, text);
    ImGui::PopTextWrapPos();
}

// One muted line under a section title: what the numbers mean.
void hint(const std::string& text) {
    ImGui::PushTextWrapPos(0);
    wrapped_col(kMuted, text);
    ImGui::PopTextWrapPos();
}

// Two-column layout when the centre is wide enough.
bool columns(const char* id) {
    if (ImGui::GetContentRegionAvail().x < 760) return false;
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame)) return false;
    ImGui::TableNextColumn();
    return true;
}

void bars(const char* id, const std::vector<std::uint32_t>& v, const std::vector<std::string>& labels, std::uint32_t c) {
    ImGui::PushID(id);
    std::uint32_t mx = 1;
    for (auto x : v) mx = std::max(mx, x);
    const float w = ImGui::GetContentRegionAvail().x;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const std::string l = i < labels.size() ? labels[i] : std::to_string(i);
        text_col(kMuted, l);
        ImGui::SameLine(110);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float bw = (w - 170) * static_cast<float>(v[i]) / static_cast<float>(mx);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 3), ImVec2(p.x + std::max(bw, v[i] ? 2.0f : 0.0f), p.y + ImGui::GetTextLineHeight() - 2),
                                                  col(c), 2);
        ImGui::Dummy(ImVec2(w - 170, ImGui::GetTextLineHeight()));
        ImGui::SameLine(0, 6);
        text_col(kInk, std::to_string(v[i]));
    }
    ImGui::PopID();
}

}  // namespace

void Viewer::view_genealogy(const view::Summary* s) {
    const auto o = host_->society();
    page_title(fonts_.semibold, "Genealogia");
    intro("Quem nasceu de quem, quantas gerações já existem e a idade de quem está vivo.");
    if (!o) {
        text_col(kMuted, "Calculando a sociedade.");
        return;
    }
    section(fonts_.semibold, "Em resumo");
    kv("Gerações", std::to_string(std::max(o->alive_by_generation.size(), o->dead_by_generation.size())), 0,
       "Os fundadores são a geração 0; cada filho vem uma geração depois dos pais.");
    if (s) {
        kv("Vivos", thousands(static_cast<std::int64_t>(s->alive)));
        kv("Nascimentos · mortes", std::format("{} · {} ({} de velhice)", s->births, s->deaths, s->old_age_deaths));
        kv("Casais formados", std::to_string(s->couples));
    }
    const bool two = columns("gen_cols");
    section(fonts_.semibold, "Vivos e mortos por geração");
    hint("Fundadores são os que começaram o mundo; geração 1 são os filhos deles, e assim por diante.");
    std::vector<std::string> labels;
    for (std::size_t g = 0; g < std::max(o->alive_by_generation.size(), o->dead_by_generation.size()); ++g)
        labels.push_back(g == 0 ? std::string("Fundadores") : std::format("Geração {}", g));
    text_col(kMuted, "Vivos");
    bars("alive_gen", o->alive_by_generation, labels, kOk);
    text_col(kMuted, "Mortos");
    bars("dead_gen", o->dead_by_generation, labels, 0xB7BDB9);
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "Pirâmide etária (vivos)");
    hint("Pessoas vivas por faixa de idade: homens à esquerda em azul, mulheres à direita em rosa.");
    const std::size_t n = std::max(o->females_by_decade.size(), o->males_by_decade.size());
    std::uint32_t mx = 1;
    for (auto v : o->females_by_decade) mx = std::max(mx, v);
    for (auto v : o->males_by_decade) mx = std::max(mx, v);
    const float w = ImGui::GetContentRegionAvail().x, half = (w - 60) * 0.5f, lh = ImGui::GetTextLineHeight();
    for (std::size_t i = n; i-- > 0;) {
        const auto fv = i < o->females_by_decade.size() ? o->females_by_decade[i] : 0u;
        const auto mv = i < o->males_by_decade.size() ? o->males_by_decade[i] : 0u;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float mw = half * static_cast<float>(mv) / static_cast<float>(mx), fw = half * static_cast<float>(fv) / static_cast<float>(mx);
        dl->AddRectFilled(ImVec2(p.x + half - mw, p.y + 2), ImVec2(p.x + half, p.y + lh - 1), col(0x4E79A7), 2);
        dl->AddRectFilled(ImVec2(p.x + half + 60, p.y + 2), ImVec2(p.x + half + 60 + fw, p.y + lh - 1), col(0xE56FAE), 2);
        const std::string l = std::format("{}-{}", i * 10, i * 10 + 9);
        dl->AddText(ImVec2(p.x + half + 30 - ImGui::CalcTextSize(l.c_str()).x * 0.5f, p.y), col(kMuted), l.c_str());
        ImGui::Dummy(ImVec2(w, lh));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s anos: %u homens, %u mulheres", l.c_str(), mv, fv);
    }
    if (s && s->days_per_year <= 1.0f)
        text_col(kWarnInk, "Com 1 dia por ano de vida, gerações passam em poucas semanas simuladas e mortes por velhice chegam cedo.");
    if (two) ImGui::EndTable();
    if (const auto* d = detail_of(selected_)) {
        section(fonts_.semibold, "Árvore de " + d->name);
        hint("Família da pessoa selecionada na lista.");
        family_tree(*d);
    } else {
        text_col(kMuted, "Selecione alguém para ver a árvore da família.");
    }
}

void Viewer::view_social(const view::Summary* s) {
    const auto o = host_->society();
    page_title(fonts_.semibold, "Rede social");
    intro("Como as pessoas se sentem umas em relação às outras: quanto gostam, quanto confiam e quantas conhecem de perto.");
    if (!o) {
        text_col(kMuted, "Calculando a sociedade.");
        return;
    }
    section(fonts_.semibold, "Em resumo");
    kv("Pares de pessoas com laço", thousands(static_cast<std::int64_t>(o->pairs)));
    kv("Amizades mútuas", thousands(static_cast<std::int64_t>(o->mutual_friends)), 0, "Os dois lados com afinidade de 0,35 ou mais.");
    kv("Laços com afinidade negativa", thousands(static_cast<std::int64_t>(o->negative_edges)));
    hint(std::format("Um laço é o que uma pessoa sente pela outra (pode não ser recíproco). Afinidade vai de {} a {} neste mundo{}",
                     signed_dec(o->min_affinity), signed_dec(o->max_affinity),
                     o->min_affinity > -0.25f ? "; ninguém chegou a -0,25, o limiar de hostilidade." : "."));
    const bool two = columns("soc_cols");
    section(fonts_.semibold, "Afinidade");
    hint("Quanto gostam: de -1 (não gosta) a 1 (gosta muito). Cada barra conta laços.");
    histogram_bars("aff", o->affinity, ImGui::GetContentRegionAvail().x, 70, 0x2F8A57);
    section(fonts_.semibold, "Confiança");
    hint("Quanto confiam: de -1 a 1.");
    histogram_bars("trust", o->trust, ImGui::GetContentRegionAvail().x, 70, 0x4FA3E0);
    section(fonts_.semibold, "Laços por pessoa");
    hint("Quantas pessoas cada uma conhece; cada barra conta pessoas.");
    histogram_bars("tpp", o->ties_per_person, ImGui::GetContentRegionAvail().x, 70, 0x9C7BEA);
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "Por dia");
    hint("Uma amostra por dia; o número à direita é o de agora.");
    trend("ties", "Laços", per_day(o->history, [](const auto& d) { return d.ties; }), 0x9C7BEA,
          o->history.empty() ? std::string(kNA) : thousands(static_cast<std::int64_t>(o->history.back().ties)));
    trend("friends", "Amizades", per_day(o->history, [](const auto& d) { return d.friendships; }), kOk,
          o->history.empty() ? std::string(kNA) : thousands(static_cast<std::int64_t>(o->history.back().friendships)));
    trend("host", "Hostilidades", per_day(o->history, [](const auto& d) { return d.hostilities; }), kError,
          o->history.empty() ? std::string(kNA) : thousands(static_cast<std::int64_t>(o->history.back().hostilities)));
    trend("couples", "Casais formados", per_day(o->history, [](const auto& d) { return d.couples; }), 0xE56FAE, s ? std::to_string(s->couples) : kNA);
    if (two) ImGui::EndTable();
}

void Viewer::view_cognition(const view::Summary* s) {
    page_title(fonts_.semibold, "Cognição");
    intro("Como as pessoas decidem o que fazer: por regras (instintos), pelo modelo de linguagem (LLM) ou por uma rede neural própria de cada uma.");
    if (!s) return;
    const auto o = host_->society();
    const std::uint64_t total = s->utility_decisions + s->neural_decisions + s->llm_decisions + s->fallback_decisions + s->replay_decisions;
    section(fonts_.semibold, "Em resumo");
    kv("Decisões aplicadas", thousands(static_cast<std::int64_t>(total)));
    kv("Vindas do LLM", total ? std::format("{} ({:.0f}%)", thousands(static_cast<std::int64_t>(s->llm_decisions)),
                                            100.0 * static_cast<double>(s->llm_decisions) / static_cast<double>(total))
                              : std::string(kNA));
    kv("Aceitas pelo mundo", s->valid_rate_known ? dec(s->valid_rate * 100, 1) + "%" : std::string(kNA), 0,
       "O mundo confere cada decisão e recusa a que não pode acontecer.");
    const bool two = columns("cog_cols");
    section(fonts_.semibold, "Configuração");
    kv("Modo", s->cognition_mode == "baseline" ? "só regras (instintos)" : s->cognition_mode == "hybrid" ? "regras + LLM" : s->cognition_mode);
    kv("Modelo de linguagem", s->cognition_mode == "baseline" ? std::string("não usado neste modo") : s->model);
    kv("Rede neural por pessoa", s->brain_enabled ? std::format("{} parâmetros, {}", s->brain_params, s->brain_learning ? "aprendendo" : "congelada")
                                                  : std::string("desligada"));
    section(fonts_.semibold, "Decisões aplicadas pelo mundo");
    hint("Quem escolheu cada ação que aconteceu.");
    const std::pair<const char*, std::uint64_t> src[] = {{"utility", s->utility_decisions}, {"neural", s->neural_decisions}, {"llm", s->llm_decisions},
                                                          {"fallback", s->fallback_decisions}, {"replay", s->replay_decisions}};
    for (const auto& [k, v] : src)
        score_bar(std::string(pt::source(k)), total ? static_cast<float>(v) / static_cast<float>(total) : 0, 110, thousands(static_cast<std::int64_t>(v)),
                  source_rgb(k));
    kv("Validade", s->valid_rate_known ? std::format("{}% ({} recusadas)", dec(s->valid_rate * 100, 1), s->invalid) : std::string(kNA), 0,
       "Parte das decisões que o mundo aceitou. N/D enquanto nenhuma decisão foi validada.");
    kv("Aguardando · na fila · em voo", std::format("{} · {} · {}", s->awaiting, s->queued, s->in_flight));
    const bool llm = s->cognition_mode != "baseline";
    kv("Latência do LLM p50 / p95", llm && s->llm_decisions ? std::format("{} / {} ms", dec(s->latency_p50_ms, 0), dec(s->latency_p95_ms, 0)) : std::string(kNA));
    kv("Geração", llm && s->gen_tok_s > 0 ? std::format("{} tokens/s", dec(s->gen_tok_s, 1)) : std::string(kNA));
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "Aprendizado das redes");
    hint("Quanto a rede de cada pessoa mudou desde o nascimento e a recompensa que recebe.");
    if (!o) text_col(kMuted, "Calculando a sociedade.");
    else if (!o->brains) unavailable("Aprendizado", "Nenhuma pessoa tem rede neural neste mundo.");
    else {
        kv("Pessoas com rede", std::to_string(o->brains));
        kv("Passos médios de aprendizado", dec(o->brain_updates_mean, 1));
        text_col(kMuted, "Deriva dos pesos desde o nascimento");
        histogram_bars("bdrift", o->brain_drift, ImGui::GetContentRegionAvail().x, 60, 0x8B6BE0);
        text_col(kMuted, "Recompensa média por pessoa");
        histogram_bars("breward", o->brain_reward, ImGui::GetContentRegionAvail().x, 60, kOk);
        trend("bd", "Deriva média por dia", per_day(o->history, [](const auto& d) { return d.brain_drift; }), 0x8B6BE0,
              o->history.empty() ? std::string(kNA) : dec(o->history.back().brain_drift, 4));
    }
    if (o) {
        section(fonts_.semibold, "Decisões por dia");
        hint("Decisões novas em cada dia, por origem.");
        auto daily = [&](auto get) {
            std::vector<float> v;
            for (std::size_t i = 0; i < o->history.size(); ++i)
                v.push_back(static_cast<float>(get(o->history[i]) - (i ? get(o->history[i - 1]) : 0)));
            return v;
        };
        trend("du", "Regras", daily([](const auto& d) { return d.decisions_utility; }), source_rgb("utility"), "");
        trend("dn", "Rede neural", daily([](const auto& d) { return d.decisions_neural; }), source_rgb("neural"), "");
        trend("dl", "LLM", daily([](const auto& d) { return d.decisions_llm; }), source_rgb("llm"), "");
    }
    if (two) ImGui::EndTable();
}

void Viewer::view_culture() {
    page_title(fonts_.semibold, "Cultura");
    const auto o = host_->society();
    const bool town = o && o->town.on;
    intro(town ? "O que as pessoas da vila valorizam, o jeito de ser de cada uma e o que buscam na vida. Médias de todos os vivos."
               : "O jeito de ser das pessoas e o que buscam na vida. Médias de todos os vivos.");
    if (!o) {
        text_col(kMuted, "Calculando a sociedade.");
        return;
    }
    auto strongest = [](const std::vector<view::Score>& v) {
        const view::Score* best = nullptr;
        for (const auto& x : v)
            if (!best || x.value > best->value) best = &x;
        return best;
    };
    const view::Score* marked = nullptr;
    for (const auto& t : o->traits)
        if (!marked || std::abs(t.value - 50.0f) > std::abs(marked->value - 50.0f)) marked = &t;

    section(fonts_.semibold, "Em resumo");
    if (town)
        if (const auto* v = strongest(o->town.culture)) kv("Valor mais forte", std::format("{} · {}", pt::culture(v->name), dec(v->value)));
    if (const auto* m = strongest(o->motives)) kv("O que mais buscam", std::format("{} · {}", pt::drive(m->name), dec(m->value)));
    if (marked)
        kv("Traço mais marcante", std::format("{} · {:.0f} {}", pt::trait(marked->name), marked->value, marked->value >= 50 ? "(acima do meio)" : "(abaixo do meio)"),
           0, "Traço cuja média fica mais longe de 50, o meio da escala.");

    if (town) {
        section(fonts_.semibold, "Valores da vila");
        hint("De 0 a 1. Mudam nas conversas: cada pessoa puxa a outra, mais quando confia nela.");
        for (const auto& c : o->town.culture) score_bar(std::string(pt::culture(c.name)), c.value, 170, dec(c.value), 0x9C7BEA);
    }
    const bool two = columns("cul_cols");
    section(fonts_.semibold, "Jeito de ser");
    hint("Personalidade de 0 a 100 com que cada pessoa nasce; 50 é o meio.");
    for (const auto& t : o->traits) {
        float born = t.value;
        for (const auto& m : o->temperament)
            if (m.name == t.name) born = m.value;
        const bool changed = std::format("{:.0f}", born) != std::format("{:.0f}", t.value);
        score_bar(std::string(pt::trait(t.name)), t.value / 100.0f, 130,
                  changed ? std::format("{:.0f} (nasceu {:.0f})", t.value, born) : std::format("{:.0f}", t.value));
    }
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "O que buscam");
    hint("Peso de 0 a 1 de cada busca; muda com a vida e com as conversas.");
    for (const auto& m : o->motives) score_bar(std::string(pt::drive(m.name)), m.value, 130, dec(m.value), 0xD99A1E);
    if (two) ImGui::EndTable();
    ImGui::Dummy(ImVec2(0, 8));
    hint(town ? "Normas, rituais, idioma e arte ainda não existem na simulação."
              : "Valores culturais (religiosidade, tradição, coletivismo, tecnologia) só existem na vila moderna. Normas, rituais, idioma e arte "
                "ainda não existem na simulação.");
}

void Viewer::view_politics() {
    page_title(fonts_.semibold, "Política");
    const auto o = host_->society();
    if (!o || !o->town.on) {
        intro("Quem manda e como as regras mudam.");
        hint("Nesta sociedade não há governo, eleição nem lei: grupos existem (aba Instituições), mas sem líder, regra ou voto. "
             "A política existe na vila moderna.");
        return;
    }
    const auto& t = o->town;
    intro("Quem governa a vila, como foram as eleições e quais leis passaram. Tudo sai do voto das próprias pessoas.");
    int passed = 0;
    for (const auto& l : t.laws) passed += l.passed;
    section(fonts_.semibold, "Em resumo");
    text_col(kMuted, "Prefeito");
    ImGui::SameLine(200);
    if (t.mayor >= 0) person_link(t.mayor, name(t.mayor));
    else text_col(kMuted, "vago");
    kv("Eleições contadas", std::to_string(t.elections.size()));
    kv("Leis aprovadas · rejeitadas", std::format("{} · {}", passed, static_cast<int>(t.laws.size()) - passed));
    const bool two = columns("pol_cols");
    section(fonts_.semibold, "Prefeitura");
    hint("As regras do dinheiro público agora.");
    kv("Cofre", pt::money(t.treasury));
    kv("Imposto sobre a renda", std::format("{}%", t.tax_pct));
    kv("Auxílio a adultos sem renda", pt::money(t.benefit) + " por dia");
    kv("Próxima eleição", std::format("dia {}", t.election_day), 0, "Os votos são dados neste dia e contados quando ele termina.");
    section(fonts_.semibold, "Candidatos");
    hint("Quem disputa a próxima eleição e os votos dados até agora.");
    if (t.campaign_open) chip("Candidaturas abertas", kAccentBg, kAccentInk);
    if (t.candidates.empty())
        text_col(kMuted, t.campaign_open ? "Ninguém se candidatou ainda." : "As candidaturas abrem perto da eleição.");
    for (const auto& c : t.candidates) {
        person_link(static_cast<std::int32_t>(c.id), name(static_cast<std::int32_t>(c.id)));
        const std::string v = c.votes == 1 ? "1 voto" : std::format("{} votos", c.votes);
        align_right(ImGui::CalcTextSize(v.c_str()).x);
        text_col(kInk, v);
    }
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "Lei em votação");
    if (t.proposal_open) {
        text_col(kInk, pt::law_change(t.proposal_law, t.proposal_from, t.proposal_to));
        text_col(kMuted, "Proposta por");
        ImGui::SameLine(200);
        person_link(t.proposer, name(t.proposer));
        kv("Sim · não", std::format("{} · {}", t.proposal_yes, t.proposal_no));
        kv("Encerra", std::format("fim do dia {}", t.proposal_closes), 0, "Passa com mais sim que não e pelo menos dois votos.");
    } else {
        text_col(kMuted, "Nenhuma lei em votação. Só o prefeito propõe.");
    }
    section(fonts_.semibold, "Eleições");
    hint("A mais recente primeiro.");
    if (t.elections.empty()) text_col(kMuted, "Nenhuma eleição contada ainda.");
    else if (ImGui::BeginTable("elections", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Dia", 0, 0.6f);
        ImGui::TableSetupColumn("Eleito", 0, 2);
        ImGui::TableSetupColumn("Votos", 0, 0.8f);
        ImGui::TableSetupColumn("Votaram", 0, 1);
        ImGui::TableHeadersRow();
        for (auto it = t.elections.rbegin(); it != t.elections.rend(); ++it) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            text_col(kInk, std::to_string(it->day));
            ImGui::TableSetColumnIndex(1);
            if (it->winner >= 0) person_link(it->winner, name(it->winner));
            else text_col(kMuted, "ninguém");
            ImGui::TableSetColumnIndex(2);
            text_col(kInk, std::to_string(it->votes));
            ImGui::TableSetColumnIndex(3);
            text_col(kInk, std::format("{} de {}", it->turnout, it->electorate));
        }
        ImGui::EndTable();
    }
    if (two) ImGui::EndTable();
    section(fonts_.semibold, "Leis votadas");
    hint("Só o prefeito propõe; todos os adultos votam. A mais recente primeiro.");
    if (t.laws.empty()) text_col(kMuted, "Nenhuma lei votada ainda.");
    else if (ImGui::BeginTable("laws", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Dia", 0, 0.5f);
        ImGui::TableSetupColumn("Mudança", 0, 2.5f);
        ImGui::TableSetupColumn("Proposta por", 0, 1.8f);
        ImGui::TableSetupColumn("Sim · não", 0, 0.8f);
        ImGui::TableSetupColumn("Resultado", 0, 1);
        ImGui::TableHeadersRow();
        for (auto it = t.laws.rbegin(); it != t.laws.rend(); ++it) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            text_col(kInk, std::to_string(it->day));
            ImGui::TableSetColumnIndex(1);
            text_col(kInk, pt::law_change(it->law, it->previous, it->value));
            ImGui::TableSetColumnIndex(2);
            if (it->proposer >= 0) person_link(it->proposer, name(it->proposer));
            ImGui::TableSetColumnIndex(3);
            text_col(kInk, std::format("{} · {}", it->yes, it->no));
            ImGui::TableSetColumnIndex(4);
            text_col(it->passed ? kOk : kError, it->passed ? "aprovada" : "rejeitada");
        }
        ImGui::EndTable();
    }
    unavailable("Partidos e conflitos coletivos", "Não modelados: cada pessoa decide sozinha se candidatar e em quem votar.");
}

void Viewer::view_institutions() {
    page_title(fonts_.semibold, "Instituições");
    const auto o = host_->society();
    intro(o && o->town.on ? "Os grupos que as próprias pessoas formaram e os serviços da vila: prefeitura, mercado, escola, posto de saúde e igreja."
                          : "Os grupos que as próprias pessoas formaram, com o propósito de cada um.");
    if (!o) {
        text_col(kMuted, "Calculando a sociedade.");
        return;
    }
    std::uint32_t members = 0;
    for (const auto& g : o->groups) members += g.members;
    section(fonts_.semibold, "Em resumo");
    kv("Grupos", std::to_string(o->groups.size()));
    kv("Participações em grupos", std::to_string(members), 0, "Soma dos membros; uma pessoa pode estar em até dois grupos.");
    section(fonts_.semibold, "Grupos");
    hint("Formados pelas pessoas, cada um com um propósito. \"filtrar\" mostra os membros na lista.");
    if (o->groups.empty()) text_col(kMuted, "Nenhum grupo ainda.");
    else if (ImGui::BeginTable("groups", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Propósito", 0, 1.5f);
        ImGui::TableSetupColumn("Fundador", 0, 2);
        ImGui::TableSetupColumn("Membros", 0, 1);
        ImGui::TableSetupColumn("Formado", 0, 1);
        ImGui::TableSetupColumn("", 0, 1);
        ImGui::TableHeadersRow();
        for (const auto& g : o->groups) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            text_col(kInk, std::string(pt::purpose(g.purpose)));
            ImGui::TableSetColumnIndex(1);
            if (g.founder >= 0) person_link(g.founder, name(g.founder));
            ImGui::TableSetColumnIndex(2);
            text_col(kInk, std::to_string(g.members));
            ImGui::TableSetColumnIndex(3);
            text_col(kInk, std::format("dia {}", g.formed / 144));
            ImGui::TableSetColumnIndex(4);
            ImGui::PushID(static_cast<int>(g.id));
            if (ImGui::SmallButton("filtrar")) {
                query_.filter = {};
                query_.filter.group = static_cast<std::int32_t>(g.id);
                prefs_.left_open = true;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!o->town.on) {
        ImGui::Dummy(ImVec2(0, 8));
        hint("Escolas, mercados, templos e governo existem só na vila moderna.");
        return;
    }
    const auto& t = o->town;
    auto workers = [&](std::string_view job) {
        for (const auto& j : t.jobs)
            if (j.name == job) return static_cast<int>(j.value);
        return 0;
    };
    auto total = [&](std::string_view key) {
        for (const auto& a : t.activity)
            if (a.name == key) return a.value;
        return std::int64_t{0};
    };
    section(fonts_.semibold, "Serviços da vila");
    hint("Quem atende e quanto cada serviço foi usado desde o início.");
    kv("Prefeitura", t.mayor >= 0 ? "prefeito: " + name(t.mayor) : std::string("sem prefeito"));
    kv("Mercado", t.market_open ? std::format("aberto · comerciantes: {}", workers("shopkeeper")) : std::string("fechado: ninguém cuida"),
       t.market_open ? 0 : kError);
    {
        std::string line;
        for (const std::string_view kind : {"bakery", "restaurant", "shop"}) {
            int open = 0, shut = 0;
            for (const auto& e : t.establishments)
                if (e.kind == kind) (e.open ? open : shut)++;
            line += (line.empty() ? "" : " · ") + pt::commerce_count(kind, open, shut);
        }
        if (std::ranges::any_of(t.establishments, [](const view::EstablishmentInfo& e) { return e.commerce; })) kv(std::string(pt::kCommerceLabel), line);
    }
    kv("Escola", std::format("professores: {} · horas de estudo: {}", workers("teacher"), thousands(total("study"))));
    kv("Posto de saúde", std::format("médicos: {} · consultas: {}", workers("doctor"), thousands(total("doctor_visits"))));
    kv("Igreja", std::format("idas: {}", thousands(total("worship"))));
}

void Viewer::view_economy(const view::Summary* s) {
    page_title(fonts_.semibold, "Economia");
    const auto o = host_->society();
    const bool town = o && o->town.on;
    intro(town ? "Como o dinheiro circula na vila (salários, mercado, impostos, o que entra e sai) e, mais abaixo, os recursos físicos."
               : "Os recursos que existem, o que as pessoas carregam e o que estão fazendo. Aqui não há dinheiro: tudo é troca e armazém comum.");
    section(fonts_.semibold, "Em resumo");
    if (town) {
        const auto& t = o->town;
        kv("Dinheiro na vila", pt::money(t.money_total));
        kv("Adultos trabalhando", t.history.empty() ? std::string(kNA) : std::format("{} de {}", t.history.back().employed, t.history.back().adults));
        kv("Desigualdade (Gini)", dec(t.wealth_gini, 3), 0, "0 = todos têm o mesmo; 1 = uma pessoa tem tudo.");
    } else if (s) {
        for (const auto& r : s->resources)
            if (r.name == "food") kv("Comida em toda parte", thousands(r.on_land + r.carried + r.stored));
        kv("Construções · casas", std::format("{} · {}", s->buildings, s->houses));
        if (o) kv("Desigualdade do que carregam (Gini)", dec(o->wealth_gini, 3));
    }
    if (town) {
        const auto& t = o->town;
        const bool two_m = columns("eco_money");
        section(fonts_.semibold, "Dinheiro");
        hint("Em reais. Só entra ou sai pela borda da vila; dentro dela, muda de mão.");
        kv("Na vila (pessoas e cofre)", pt::money(t.money_total));
        kv("Cofre da prefeitura", pt::money(t.treasury));
        kv("Entrou de fora", pt::money(t.inflow), 0, "Salário remoto, aposentadoria, repasse do governo e venda de mercadoria para fora.");
        kv("Saiu para fora", pt::money(t.outflow), 0, "Mercadoria, bens, combustível e contas de casa comprados de fora.");
        kv("Contabilidade", t.money_ok ? "fecha" : "não fecha", t.money_ok ? kOk : kError,
           "Dinheiro inicial + entradas − saídas tem de ser igual ao que existe na vila.");
        kv("Gini do dinheiro (adultos)", dec(t.wealth_gini, 3), 0, "0 = todos têm o mesmo; 1 = uma pessoa tem tudo.");
        section(fonts_.semibold, "Mercado");
        hint("Preço por unidade e estoque agora.");
        kv("Situação", t.market_open ? "aberto" : "fechado: ninguém cuida", t.market_open ? 0 : kError);
        kv("Comida", std::format("{} · {} em estoque", pt::money(t.food_price), t.market_food));
        kv("Água", std::format("{} · {} em estoque", pt::money(t.water_price), t.market_water));
        section(fonts_.semibold, "Materiais");
        hint("Preço no mercado contra o custo de importar a unidade de fora.");
        for (std::size_t i = 0; i < t.material_price.size(); ++i) {
            std::string label(pt::material_name(i));
            label[0] = static_cast<char>(label[0] - 'a' + 'A');
            kv(label, std::format("{} · importar {}", pt::money(t.material_price[i]), pt::money(t.material_import[i])));
        }
        if (two_m) ImGui::TableNextColumn();
        section(fonts_.semibold, "Moradia");
        hint("Casas e prédios prontos, quem mora neles e o aluguel por dia dos apartamentos.");
        {
            int people = 0, flats = 0, let = 0;
            std::int64_t rent = 0;
            for (const auto& h : t.homes) {
                people += h.residents;
                if (h.flats > 1) {
                    flats += h.flats;
                    let += h.flats_let;
                    rent += h.rent * h.flats_let;
                }
            }
            for (const std::string_view kind : {"house_small", "house", "townhouse", "apartment"})
                kv(std::string(pt::home_kinds(kind)), std::to_string(std::ranges::count_if(t.homes, [&](const view::HomeInfo& h) { return h.kind == kind; })));
            kv("Pessoas por casa", t.homes.empty() ? std::string(kNA) : dec(static_cast<double>(people) / static_cast<double>(t.homes.size()), 1), 0,
               "Média de moradores por casa ou prédio pronto.");
            kv("Acima da capacidade", std::to_string(t.over_capacity), t.over_capacity > 0 ? kError : 0,
               "Pessoas além do que a casa ou o apartamento comporta, somadas.");
            kv("Adultos sem casa", std::to_string(t.homeless), t.homeless > 0 ? kError : 0);
            kv("Procurando casa", std::to_string(t.home_seekers), 0, "Adultos sem casa e adultos cuja casa ficou cheia.");
            kv("Apartamentos alugados", flats == 0 ? std::string("nenhum prédio pronto") : std::format("{} de {}", let, flats));
            kv("Aluguel médio", let == 0 ? std::string(kNA) : pt::money((rent + let / 2) / let), 0, "Por dia, entre os aluguéis em vigor.");
        }
        section(fonts_.semibold, "Profissões");
        hint("Pessoas vivas em cada ocupação.");
        for (const auto& j : t.jobs)
            if (j.value > 0)
                score_bar(std::string(pt::occupation(j.name)), o->alive ? j.value / static_cast<float>(o->alive) : 0, 150, std::format("{:.0f}", j.value),
                          0x2BA3A3);
        section(fonts_.semibold, "Desde o início");
        hint("Totais acumulados desde o primeiro dia.");
        for (const auto& f : t.flows) kv(std::string(pt::tally(f.name)), pt::money(f.value));
        if (two_m) ImGui::EndTable();
        section(fonts_.semibold, "Estabelecimentos");
        hint(std::string(pt::kCommerceHint));
        if (t.establishments.empty()) {
            text_col(kMuted, "Nenhum aberto até agora.");
        } else if (ImGui::BeginTable("establishments", 8, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Tipo", 0, 1.1f);
            ImGui::TableSetupColumn("Dono", 0, 1.6f);
            ImGui::TableSetupColumn("Trab.", 0, 0.5f);
            ImGui::TableSetupColumn("Caixa", 0, 1.0f);
            ImGui::TableSetupColumn(pt::kPriceColumn.data(), 0, 2.2f);
            ImGui::TableSetupColumn(pt::kShelfColumn.data(), 0, 3.0f);
            ImGui::TableSetupColumn(pt::kServedColumn.data(), 0, 1.0f);
            ImGui::TableSetupColumn("Situação", 0, 0.9f);
            ImGui::TableHeadersRow();
            for (const auto& e : t.establishments) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                text_col(kInk, std::string(pt::place(e.kind, {})));
                ImGui::TableSetColumnIndex(1);
                text_col(kInk, e.owner.empty() ? std::string("ninguém") : e.owner);
                ImGui::TableSetColumnIndex(2);
                text_col(kInk, std::to_string(e.workers));
                ImGui::TableSetColumnIndex(3);
                text_col(kInk, pt::money(e.cash));
                std::string price, shelf;
                for (std::size_t g = 0; g < e.prices.size(); ++g) {
                    if (!e.commerce || (e.prices[g] <= 0 && e.target[g] <= 0)) continue;
                    price += std::format("{}{} {}", price.empty() ? "" : " · ", pt::good_name(g), e.prices[g] > 0 ? pt::money(e.prices[g]) : std::string(kNA));
                    shelf += std::format("{}{} {} de {}", shelf.empty() ? "" : " · ", pt::good_name(g), e.shelf[g], e.target[g]);
                }
                ImGui::TableSetColumnIndex(4);
                text_col(kInk, e.commerce ? price : std::string(kNA));
                ImGui::TableSetColumnIndex(5);
                text_col(kInk, e.commerce ? shelf : std::string(kNA));
                ImGui::TableSetColumnIndex(6);
                text_col(kInk, e.commerce ? std::format("{} de {}", e.served_yesterday, e.serves) : std::string(kNA));
                ImGui::TableSetColumnIndex(7);
                text_col(e.open ? kOk : kError, std::string(pt::open_state(e.open)));
            }
            ImGui::EndTable();
        }
        if (!t.history.empty()) {
            section(fonts_.semibold, "Dia a dia");
            hint("Uma amostra por dia; o número à direita é o de agora.");
            const bool two_h = columns("eco_hist");
            const auto& last = t.history.back();
            trend("money", "Dinheiro na vila", per_day(t.history, [](const auto& d) { return d.money_total; }), 0x8C6A12, pt::money(last.money_total));
            trend("treasury", "Cofre", per_day(t.history, [](const auto& d) { return d.treasury; }), 0x4FA3E0, pt::money(last.treasury));
            if (two_h) ImGui::TableNextColumn();
            trend("employed", "Adultos trabalhando", per_day(t.history, [](const auto& d) { return d.employed; }), kOk,
                  std::format("{} de {}", last.employed, last.adults));
            trend("gini", "Gini do dinheiro", per_day(t.history, [](const auto& d) { return d.gini; }), 0xD9534F, dec(last.gini, 3));
            if (two_h) ImGui::EndTable();
        }
    }
    const bool two = columns("eco_cols");
    section(fonts_.semibold, "Recursos");
    hint("Unidades no terreno, carregadas pelas pessoas e guardadas em armazéns.");
    if (s && ImGui::BeginTable("res", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Recurso", 0, 2);
        ImGui::TableSetupColumn("No terreno", 0, 1);
        ImGui::TableSetupColumn("Carregado", 0, 1);
        ImGui::TableSetupColumn("Armazém", 0, 1);
        ImGui::TableHeadersRow();
        for (const auto& r : s->resources) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            text_col(kInk, std::string(pt::resource(r.name)));
            ImGui::TableSetColumnIndex(1);
            text_col(kInk, thousands(r.on_land));
            ImGui::TableSetColumnIndex(2);
            text_col(kInk, thousands(r.carried));
            ImGui::TableSetColumnIndex(3);
            text_col(kInk, thousands(r.stored));
        }
        ImGui::EndTable();
    }
    if (s) kv("Construções · casas", std::format("{} · {}", s->buildings, s->houses));
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "Distribuição do que as pessoas carregam");
    hint("Quantas pessoas carregam cada quantidade de coisas.");
    if (o) {
        histogram_bars("wealth", o->wealth, ImGui::GetContentRegionAvail().x, 70, 0x8C6A12);
        kv("Índice de Gini", dec(o->wealth_gini, 3), 0, "0 = todos carregam o mesmo; 1 = uma pessoa carrega tudo.");
        section(fonts_.semibold, "O que as pessoas fazem agora");
        hint("Pessoas em cada atividade neste momento.");
        std::vector<view::Score> acts = o->activities;
        std::ranges::sort(acts, [](const auto& a, const auto& b) { return a.value > b.value; });
        float total = 0;
        for (const auto& a : acts) total += a.value;
        for (const auto& a : acts)
            if (a.value > 0)
                score_bar(std::string(pt::action(a.name)), total > 0 ? a.value / total : 0, 130, std::format("{:.0f}", a.value), activity_rgb(a.name));
    }
    if (two) ImGui::EndTable();
}

void Viewer::view_technology() {
    page_title(fonts_.semibold, "Tecnologia");
    const auto o = host_->society();
    const bool town = o && o->town.on;
    intro(town ? "Que tecnologia as pessoas têm (celular, computador, carro), quanto estudaram e o quanto sabem fazer."
               : "O quanto as pessoas sabem fazer cada coisa. Habilidade cresce com a prática.");
    if (!o) return;
    const view::Score* best = nullptr;
    for (const auto& k : o->skills)
        if (!best || k.value > best->value) best = &k;
    section(fonts_.semibold, "Em resumo");
    if (town) {
        for (const auto& d : o->town.devices)
            if (d.name == "phone") kv("Têm celular", std::format("{:.0f} de {}", d.value, o->alive));
        kv("Escolaridade média", std::format("{:.0f}%", o->town.education * 100), 0, "Sobe estudando na escola; conta no salário.");
    }
    if (best) kv("Habilidade mais alta", std::format("{} · {:.0f}%", pt::skill(best->name), best->value * 100));
    if (town) {
        section(fonts_.semibold, "Bens modernos");
        hint(std::format("Pessoas que têm cada bem, de {} vivas.", o->alive));
        for (const auto& d : o->town.devices)
            score_bar(std::string(pt::item(d.name)), o->alive ? d.value / static_cast<float>(o->alive) : 0, 130, std::format("{:.0f}", d.value),
                      0x5B8DEF);
    }
    section(fonts_.semibold, "Habilidade média da população");
    hint("De 0 a 100%; cresce com a prática.");
    for (const auto& k : o->skills) score_bar(std::string(pt::skill(k.name)), k.value, 110, std::format("{:.0f}%", k.value * 100));
    ImGui::Dummy(ImVec2(0, 8));
    hint(town ? "Celular, computador e carro vêm prontos de fora; ninguém inventa técnica nova."
              : "Não há invenção nem tecnologia nesta sociedade; celular, computador e carro existem na vila moderna.");
}

void Viewer::view_history() {
    page_title(fonts_.semibold, "História");
    intro("Como a sociedade mudou dia após dia: população, bem-estar, grupos e laços.");
    const auto o = host_->society();
    if (!o) {
        text_col(kMuted, "Calculando a sociedade.");
        return;
    }
    if (o->history.empty()) {
        text_col(kMuted, "A primeira amostra diária aparece ao fim do primeiro dia simulado.");
        return;
    }
    const auto& first = o->history.front();
    const auto& last = o->history.back();
    section(fonts_.semibold, "Em resumo");
    kv("Dias registrados", std::to_string(o->history.size()));
    kv("Vivos no primeiro · no último dia", std::format("{} · {}", first.alive, last.alive));
    kv("Felicidade média no primeiro · no último dia", std::format("{} · {}", dec(first.happiness), dec(last.happiness)));
    section(fonts_.semibold, "Tendências");
    hint("Uma amostra por dia; o número à direita é o de agora.");
    const bool two = columns("his_cols");
    trend("alive", "Vivos", per_day(o->history, [](const auto& d) { return d.alive; }), kOk, std::to_string(o->history.back().alive));
    trend("happy", "Felicidade média", per_day(o->history, [](const auto& d) { return d.happiness; }), 0x4FA3E0, dec(o->history.back().happiness));
    trend("health", "Saúde média", per_day(o->history, [](const auto& d) { return d.health; }), 0x5FBF7A, dec(o->history.back().health, 0));
    if (two) ImGui::TableNextColumn();
    trend("stress", "Estresse médio", per_day(o->history, [](const auto& d) { return d.stress; }), 0xD9534F, dec(o->history.back().stress));
    trend("groups", "Grupos", per_day(o->history, [](const auto& d) { return d.groups; }), 0x9C7BEA, std::to_string(o->history.back().groups));
    if (two) ImGui::EndTable();
    section(fonts_.semibold, "Dia a dia");
    hint("O mais recente primeiro.");
    if (ImGui::BeginTable("days", 9, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                          ImVec2(0, std::max(160.0f, ImGui::GetContentRegionAvail().y)))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        for (const char* h : {"Dia", "Vivos", "Nasc.", "Mortes", "Casais", "Grupos", "Laços", "Amizades", "Hostis"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (auto it = o->history.rbegin(); it != o->history.rend(); ++it) {
            ImGui::TableNextRow();
            const std::uint64_t v[] = {static_cast<std::uint64_t>(it->day), it->alive, it->births, it->deaths, it->couples, it->groups, it->ties,
                                       it->friendships, it->hostilities};
            for (int c = 0; c < 9; ++c) {
                ImGui::TableSetColumnIndex(c);
                text_col(kInk, thousands(static_cast<std::int64_t>(v[c])));
            }
        }
        ImGui::EndTable();
    }
}

void Viewer::view_experiments(const view::Summary* s) {
    page_title(fonts_.semibold, "Experimentos");
    intro("Este mundo e os outros já gravados, para comparar condições: mesma semente e configuração dão o mesmo mundo.");
    section(fonts_.semibold, "Este mundo");
    kv("Cenário", std::string(pt::option(run_.scenario)));
    kv("Semente", std::to_string(run_.seed));
    kv("Modo de cognição", std::string(pt::option(run_.mode)));
    if (s) {
        kv("Dias por ano de vida", dec(s->days_per_year, 2));
        kv("Rede neural", s->brain_enabled ? (s->brain_learning ? "aprendendo" : "congelada (controle)") : "desligada (controle: só instintos)");
    }
    hint("Para comparar condições, rode scripts\\run_experiments.ps1 com várias sementes; os resultados ficam em runs/*/summary.json.");
    if (text_button("Mundo novo, outra semente ou cenário", false, 30)) settings_open_ = true;
    runs_table();
}

void Viewer::runs_table() {
    section(fonts_.semibold, "Universos gravados");
    text_col(kMuted, "Lidos dos summary.json da pasta; cada linha é um run terminado ou salvo.");
    ImGui::SetNextItemWidth(260);
    ImGui::InputTextWithHint("##runsroot", "Pasta dos runs", runs_root_, sizeof runs_root_);
    ImGui::SameLine();
    if (text_button("Ler de novo", false, 30) || !runs_read_) {
        runs_ = Host::read_runs(runs_root_);
        runs_read_ = true;
    }
    if (runs_.empty()) {
        text_col(kMuted, std::format("Nenhum summary.json em {}.", runs_root_));
        return;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220);
    ImGui::InputTextWithHint("##runsfilter", "Filtrar por pasta, modo ou cenário", runs_filter_, sizeof runs_filter_);
    const std::string filter = runs_filter_;
    const auto shown = [&](const view::RunRecord& r) {
        return filter.empty() || r.path.find(filter) != std::string::npos || r.mode.find(filter) != std::string::npos ||
               r.scenario.find(filter) != std::string::npos;
    };
    const auto count = [](std::int64_t v) { return v < 0 ? std::string("—") : thousands(v); };
    const auto real = [](double v, int digits) { return std::isnan(v) ? std::string("—") : dec(v, digits); };
    constexpr int kCols = 15;
    if (!ImGui::BeginTable("runs", kCols, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                              ImGuiTableFlags_SizingFixedFit,
                           ImVec2(0, std::max(220.0f, ImGui::GetContentRegionAvail().y))))
        return;
    ImGui::TableSetupScrollFreeze(1, 1);
    for (const char* h : {"Run", "Modo", "Cenário", "Semente", "Pessoas", "Dia", "Vivos", "Nasc.", "Mortes", "Válidas", "Rede", "LLM",
                          "Tokens", "p50 ms", "Hash"})
        ImGui::TableSetupColumn(h);
    ImGui::TableHeadersRow();
    for (const auto& r : runs_) {
        if (!shown(r)) continue;
        ImGui::TableNextRow();
        const std::string cells[kCols] = {r.path, std::string(pt::option(r.mode)), std::string(pt::option(r.scenario)), count(r.seed), count(r.population), count(r.day),
                                          count(r.alive), count(r.births), count(r.deaths),
                                          std::isnan(r.valid_rate) ? std::string("—") : dec(r.valid_rate * 100, 1) + "%",
                                          r.brain.empty() ? std::string("—") : r.brain, count(r.llm_decisions),
                                          r.prompt_tokens < 0 ? std::string("—") : thousands(r.prompt_tokens + std::max<std::int64_t>(r.gen_tokens, 0)),
                                          real(r.latency_p50_ms, 0), r.state_hash};
        for (int c = 0; c < kCols; ++c) {
            ImGui::TableSetColumnIndex(c);
            text_col(c == 0 ? kInk : kSoft, cells[c]);
        }
        if (r.conservation_ok == 0) {
            ImGui::TableSetColumnIndex(0);
            ImGui::SameLine();
            text_col(kError, "conservação quebrada");
        }
    }
    ImGui::EndTable();
}

void Viewer::view_performance(const view::Summary* s) {
    page_title(fonts_.semibold, "Performance");
    intro("Quão rápido o mundo roda e quanto tempo se gasta para mostrar tudo na tela.");
    section(fonts_.semibold, "Em resumo");
    if (s) {
        kv("Capacidade", std::format("{} dias simulados por hora", thousands(std::llround(s->sim_days_per_hour))), 0,
           "O máximo que o motor aguenta; a velocidade real é a escolhida no topo.");
        kv("Velocidade agora", measured_tps_ > 0 ? std::format("{} ticks por segundo", dec(measured_tps_, 1)) : std::string("pausado"), 0,
           "Um tick são 10 minutos simulados.");
    }
    if (!ui_ms_.empty()) {
        std::vector<float> sorted(ui_ms_.begin(), ui_ms_.end());
        std::ranges::sort(sorted);
        kv("Quadro da interface (mediana)", std::format("{} ms", dec(sorted[sorted.size() / 2], 1)));
    }
    const bool two = columns("perf_cols");
    section(fonts_.semibold, "Simulação");
    hint("Medido no motor.");
    if (s) {
        kv("Ticks por segundo (capacidade)", thousands(std::llround(s->ticks_per_s)));
        kv("Ticks por segundo (medido na tela)", dec(measured_tps_, 1));
        kv("Tempo médio por tick", std::format("{} ms", dec(s->tick_ms_mean, 3)));
        kv("Dias simulados por hora", thousands(std::llround(s->sim_days_per_hour)));
        kv("População viva · total", std::format("{} · {}", thousands(static_cast<std::int64_t>(s->alive)), thousands(static_cast<std::int64_t>(s->total))));
        kv("GPU em uso", s->gpu_total_mb > 0 ? std::format("{:.0f} de {:.0f} MB", s->gpu_used_mb, s->gpu_total_mb) : std::string(kNA));
    }
    section(fonts_.semibold, "Publicação para a tela");
    hint("Tempo que a simulação gasta preparando o que a tela mostra.");
    if (s) {
        kv("Quadro", std::format("{} ms, a cada {} ms", dec(s->frame_ms, 2), dec(s->frame_interval_ms, 0)), 0,
           "O intervalo cresce sozinho quando o quadro fica caro, para não segurar a simulação.");
        kv("Censo da população", s->census_ms > 0 ? std::format("{} ms", dec(s->census_ms, 2)) : std::string("desligado"));
        kv("Estatísticas da sociedade", s->society_ms > 0 ? std::format("{} ms", dec(s->society_ms, 2)) : std::string("desligado"));
        kv("Detalhe das pessoas observadas", s->detail_ms > 0 ? std::format("{} ms", dec(s->detail_ms, 2)) : std::string("desligado"));
    }
    if (two) ImGui::TableNextColumn();
    section(fonts_.semibold, "Viewer");
    hint("Tempo gasto pelo próprio viewer.");
    std::vector<float> ui(ui_ms_.begin(), ui_ms_.end());
    if (!ui.empty()) {
        auto sorted = ui;
        std::ranges::sort(sorted);
        kv("Quadro da interface p50 / p95", std::format("{} / {} ms", dec(sorted[sorted.size() / 2], 1), dec(sorted[sorted.size() * 95 / 100], 1)));
        sparkline("ui", ui, ImGui::GetContentRegionAvail().x, 40, kAccent, 0);
    }
    if (const auto r = worker_.result()) kv("Filtro e ordenação da população", std::format("{} ms ({} linhas)", dec(r->ms, 2), r->census->rows.size()));
    if (census_) kv("Montagem do censo", std::format("{} ms", dec(census_->build_ms, 2)));
    if (const auto t = host_->timeline()) kv("Página da linha do tempo", std::format("{} ms", dec(t->build_ms, 2)));
    if (const auto o = host_->society()) kv("Sociedade", std::format("{} ms", dec(o->build_ms, 2)));
    if (two) ImGui::EndTable();
}

void Viewer::view_compare() {
    page_title(fonts_.semibold, "Comparar pessoas");
    intro("Pessoas marcadas lado a lado: vida, laços, economia, mente, personalidade, motivações e habilidades.");
    if (marked_.empty()) {
        ImGui::PushTextWrapPos(0);
        wrapped_col(kMuted, "Marque pessoas para comparar: C com alguém selecionado, Ctrl+clique na lista ou botão direito num nome.");
        ImGui::PopTextWrapPos();
        return;
    }
    std::vector<const view::AgentDetail*> people;
    for (const auto id : marked_)
        if (const auto* d = detail_of(id)) people.push_back(d);
    if (people.empty()) {
        text_col(kMuted, "Carregando as pessoas marcadas.");
        return;
    }
    if (text_button("Limpar comparação", false, 26)) {
        marked_.clear();
        refresh_marks();
        return;
    }
    const int n = static_cast<int>(people.size());
    if (!ImGui::BeginTable("cmp", n + 1, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                             ImGuiTableFlags_SizingFixedFit,
                           ImGui::GetContentRegionAvail()))
        return;
    ImGui::TableSetupScrollFreeze(1, 1);
    ImGui::TableSetupColumn("", 0, 190);
    for (const auto* d : people) ImGui::TableSetupColumn(d->name.c_str(), 0, 150);
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::TableSetColumnIndex(0);
    for (int i = 0; i < n; ++i) {
        ImGui::TableSetColumnIndex(i + 1);
        person_link(static_cast<std::int32_t>(people[static_cast<std::size_t>(i)]->id), people[static_cast<std::size_t>(i)]->name);
        ImGui::SameLine(0, 6);
        ImGui::PushID(i);
        if (ImGui::SmallButton("x")) toggle_mark(static_cast<std::int32_t>(people[static_cast<std::size_t>(i)]->id));
        ImGui::PopID();
    }
    auto row = [&](const std::string& label, auto value) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        text_col(kMuted, label);
        for (int i = 0; i < n; ++i) {
            ImGui::TableSetColumnIndex(i + 1);
            text_col(kInk, value(*people[static_cast<std::size_t>(i)]));
        }
    };
    auto group_row = [&](const std::string& title) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushFont(fonts_.semibold, 0);
        text_col(kInk, title);
        ImGui::PopFont();
    };
    group_row("Pessoa");
    row("Idade", [](const auto& d) { return std::format("{} anos", d.age); });
    row("Fase", [](const auto& d) { return std::string(pt::stage(d.stage)); });
    row("Geração", [](const auto& d) { return std::to_string(d.generation); });
    row("Estado", [](const auto& d) {
        return d.alive ? std::string("vivo") : std::format("{}, dia {}", d.left ? "saiu da vila" : "morto", d.died_at / 144);
    });
    row("Fazendo", [](const auto& d) { return std::string(pt::action(d.action)); });
    group_row("Social");
    row("Laços", [](const auto& d) { return std::to_string(d.ties.size()); });
    row("Amizades", [](const auto& d) {
        return std::to_string(std::ranges::count_if(d.ties, [](const auto& t) { return t.affinity >= 0.35f; }));
    });
    row("Família viva", [](const auto& d) { return std::to_string(std::ranges::count_if(d.family, [](const auto& k) { return k.alive; })); });
    row("Grupos", [](const auto& d) { return std::to_string(d.groups.size()); });
    for (const auto* other : people)
        row("Afinidade com " + other->name, [&](const auto& d) {
            if (d.id == other->id) return std::string("-");
            for (const auto& t : d.ties)
                if (t.other == static_cast<std::int32_t>(other->id)) return std::format("{:+.2f}", t.affinity);
            return std::string("sem laço");
        });
    group_row("Economia");
    row("Carrega", [](const auto& d) {
        int c = 0;
        for (const auto& it : d.inventory) c += it.count;
        return std::to_string(c);
    });
    row("Armazém (saldo)", [](const auto& d) { return std::format("{:+}", d.commons_balance); });
    group_row("Mente");
    row("Memórias", [](const auto& d) { return std::to_string(d.memories.size()); });
    row("Lugares conhecidos", [](const auto& d) { return std::to_string(d.places.size()); });
    row("Decisões por regras", [](const auto& d) { return std::to_string(d.decided_utility); });
    row("Decisões pela rede", [](const auto& d) { return std::to_string(d.decided_neural); });
    row("Decisões pelo LLM", [](const auto& d) { return std::to_string(d.decided_llm); });
    row("Deriva da rede", [](const auto& d) { return d.brain.active ? dec(d.brain.drift, 4) : std::string(kNA); });
    if (!people.empty()) {
        group_row("Personalidade");
        for (std::size_t t = 0; t < people[0]->personality.size(); ++t)
            row(std::string(pt::trait(people[0]->personality[t].name)),
                [t](const auto& d) { return t < d.personality.size() ? std::format("{:.0f}", d.personality[t].value) : std::string(kNA); });
        group_row("Motivações");
        for (std::size_t m = 0; m < people[0]->motives.size(); ++m)
            row(std::string(pt::drive(people[0]->motives[m].drive)),
                [m](const auto& d) { return m < d.motives.size() ? dec(d.motives[m].weight) : std::string(kNA); });
        group_row("Habilidades");
        for (std::size_t k = 0; k < people[0]->skills.size(); ++k)
            row(std::string(pt::skill(people[0]->skills[k].name)),
                [k](const auto& d) { return k < d.skills.size() ? std::format("{:.0f}%", d.skills[k].value * 100) : std::string(kNA); });
    }
    ImGui::EndTable();
}

}  // namespace ase::viewer
