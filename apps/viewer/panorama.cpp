#include <algorithm>
#include <format>

#include "texts_pt.hpp"
#include "ui.hpp"
#include "viewer.hpp"

namespace ase::viewer {

using namespace ui;

namespace {

std::string pct(float share) { return std::format("{:.0f}%", share * 100.0f); }

std::string count(std::uint64_t n, const char* one, const char* many) { return std::format("{} {}", n, n == 1 ? one : many); }

std::string capitalized(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

std::uint32_t tone(int level) {  // 0 good, 1 attention, 2 bad
    return level == 0 ? kOk : level == 1 ? kWarnInk : kError;
}

void topic(const char* label, int level = -1) {
    ImGui::Dummy(ImVec2(0, 4));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float lh = ImGui::GetTextLineHeight();
    if (level >= 0) {
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 4, p.y + lh * 0.5f), 4, col(tone(level)));
        ImGui::Dummy(ImVec2(12, lh));
        ImGui::SameLine(0, 0);
    }
    text_col(kMuted, label);
}

void line(const std::string& s, std::uint32_t ink = 0) { wrapped_col(ink ? ink : kInk, s); }

void note(const std::string& s) { wrapped_col(kMuted, s); }

std::string regime_text(const view::Panorama& p) {
    switch (p.regime) {
        case view::Regime::Gathering: return "Sem dinheiro: cada um coleta e guarda o que carrega.";
        case view::Regime::MarketClosed: return std::format("Economia de mercado parada: ninguém toca a loja. Imposto de {}%.", p.tax_pct);
        case view::Regime::FreeMarket: return "Mercado livre: salários e compras entre pessoas, sem imposto nem auxílio.";
        case view::Regime::MarketTaxed: return std::format("Economia de mercado com imposto de {}% e sem auxílio a quem está sem renda.", p.tax_pct);
        case view::Regime::MarketWelfare:
            return std::format("Economia de mercado com proteção social: imposto de {}% e auxílio de {} por dia a quem está sem renda.", p.tax_pct,
                               pt::money(p.benefit));
    }
    return {};
}

int spread_level(view::Spread s) { return s <= view::Spread::Moderate ? 0 : s == view::Spread::Concentrated ? 1 : 2; }

const char* spread_text(view::Spread s) {
    switch (s) {
        case view::Spread::Equal: return "Distribuição igualitária";
        case view::Spread::Moderate: return "Desigualdade moderada";
        case view::Spread::Concentrated: return "Riqueza concentrada";
        case view::Spread::Extreme: return "Riqueza muito concentrada";
    }
    return "";
}

std::string faith_text(const view::Panorama& p) {
    const auto of = std::format("{} de {}", p.religious, p.alive);
    switch (p.religious_share) {
        case view::Share::None: return "Ninguém é religioso.";
        case view::Share::Minority: return "Minoria religiosa: " + of + " pessoas.";
        case view::Share::Divided: return "Sociedade dividida na fé: " + of + " são religiosas.";
        case view::Share::Majority: return "Maioria religiosa: " + of + " pessoas.";
        case view::Share::All: return std::format("Todos são religiosos ({}).", p.alive);
    }
    return {};
}

std::string health_text(const view::Panorama& p) {
    const auto mean = std::format("média {:.0f}", p.health);
    switch (p.condition) {
        case view::Condition::Good: return "Saúde boa (" + mean + ").";
        case view::Condition::Strained: return "Saúde sob pressão (" + mean + ").";
        case view::Condition::Crisis: return "Crise de saúde (" + mean + ").";
    }
    return {};
}

std::string climate_text(const view::Panorama& p) {
    const auto ties = count(p.friendships, "laço de amizade", "laços de amizade") + ", " + count(p.hostilities, "hostilidade", "hostilidades");
    switch (p.climate) {
        case view::Climate::Isolated: return "Pouco convívio ainda: nenhuma amizade nem inimizade forte.";
        case view::Climate::Tense: return "Clima tenso: " + ties + ".";
        case view::Climate::Mixed: return "Clima misto: " + ties + ".";
        case view::Climate::Friendly: return "Clima amistoso: " + ties + ".";
    }
    return {};
}

std::string culture_text(const view::Panorama& p) {
    std::vector<std::string> parts;
    for (std::size_t i = 0; i < p.culture.size() && i < p.culture_lean.size(); ++i) {
        const auto& n = p.culture[i].name;
        const auto lean = p.culture_lean[i];
        if (lean == view::Lean::Middle) continue;
        const bool hi = lean == view::Lean::High;
        if (n == "tradition") parts.emplace_back(hi ? "tradicional" : "aberta a mudanças");
        else if (n == "collectivism") parts.emplace_back(hi ? "coletivista" : "individualista");
        else if (n == "technology") parts.emplace_back(hi ? "conectada à tecnologia" : "pouco tecnológica");
    }
    if (parts.empty()) return "Cultura equilibrada, sem traço dominante.";
    std::string s;
    for (std::size_t i = 0; i < parts.size(); ++i) s += (i == 0 ? "" : i + 1 == parts.size() ? " e " : ", ") + parts[i];
    return capitalized(s) + ".";
}

const char* moved(view::Trend t) { return t == view::Trend::Up ? "subiu" : "caiu"; }

std::string main_faith_text(const view::Panorama& p) {
    if (p.main_faith.empty()) return "Ninguém segue uma religião.";
    const std::string name(pt::faith(p.main_faith));
    const auto of = std::format("{} de {}", p.main_faith_count, p.alive);
    switch (p.main_faith_share) {
        case view::Share::All: return std::format("Todos seguem a mesma religião: {}.", name);
        case view::Share::Majority: return std::format("Maioria {}: {} pessoas.", name, of);
        case view::Share::Divided: return std::format("Religião mais seguida: {}, com {} pessoas.", name, of);
        default: return std::format("Nenhuma religião é maioria; a mais seguida é {} ({}).", name, of);
    }
}

int spreading_level(view::Spreading s) { return s == view::Spreading::None ? 0 : s == view::Spreading::Isolated ? 1 : 2; }

std::string spreading_text(const view::Panorama& p) {
    switch (p.spreading) {
        case view::Spreading::None: return "Ninguém doente agora.";
        case view::Spreading::Isolated: return std::format("Casos isolados de doença: {}.", count(p.sick, "pessoa doente", "pessoas doentes"));
        case view::Spreading::Outbreak: return std::format("Surto de doença: {} de {} pessoas doentes.", p.sick, p.alive);
        case view::Spreading::Epidemic: return std::format("Epidemia: a doença tomou conta, {} de {} pessoas doentes.", p.sick, p.alive);
    }
    return {};
}

}  // namespace

void Viewer::panorama_panel(ImVec2 origin, ImVec2 size, float right_inset) {
    const float w = std::clamp(size.x * 0.34f, 260.0f, 360.0f);
    if (size.x < w + right_inset + 120 || size.y < 200) return;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + size.x - right_inset - 10 - w, origin.y + 12));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(kSurface, 0.96f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 3));
    ImGui::BeginChild("panorama", ImVec2(w, size.y - 24), ImGuiChildFlags_AlwaysUseWindowPadding);
    const auto o = host_->society();
    ImGui::PushFont(fonts_.semibold, 0);
    text_col(kInk, "Panorama");
    ImGui::PopFont();
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(wp.x + w - 40, wp.y + 6));
    if (icon_button("close_panorama", Icon::Close, "Fechar o panorama", false, false, 28)) prefs_.panorama = false;
    ImGui::SetCursorScreenPos(cursor);
    if (!o) {
        note("Lendo a sociedade…");
    } else {
        const auto& p = o->panorama;
        note(std::format("Ano {} · {}", p.year, count(p.alive, "pessoa", "pessoas")));
        ImGui::PushTextWrapPos(0);
        panorama_now(p);
        panorama_years(p);
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

void Viewer::panorama_now(const view::Panorama& p) {
    topic("Regime econômico");
    line(regime_text(p));

    topic("Poder");
    const bool town = p.regime != view::Regime::Gathering;
    if (town && p.mayor >= 0) {
        text_col(kInk, "Prefeitura:");
        ImGui::SameLine();
        person_link(p.mayor, name(p.mayor));
        if (p.mayor_since_year >= 0)
            note(std::format("No cargo desde o ano {}: {} seguido{}.", p.mayor_since_year,
                             count(static_cast<std::uint64_t>(p.mayor_terms), "mandato", "mandatos"), p.mayor_terms == 1 ? "" : "s"));
    } else if (town) {
        line(p.elections ? "Prefeitura vaga." : "Prefeitura vaga: ainda não houve eleição.");
    } else if (p.group_count == 0) {
        line("Sem governo nem grupos organizados.");
    } else {
        line(std::format("Sem governo. Maior grupo: {} ({}).", pt::group_name(p.largest_group), count(p.largest_group_members, "pessoa", "pessoas")));
    }

    topic(p.money ? "Dinheiro" : "Riqueza", p.top_share > 0 ? spread_level(p.spread) : -1);
    const char* what = p.money ? "do dinheiro" : "dos recursos guardados";
    if (p.top_share <= 0) {
        line(p.money ? "Ninguém tem dinheiro guardado." : "Ninguém guarda recursos.");
    } else {
        line(p.top_count == 1 ? std::format("A pessoa mais rica tem {} {}.", pct(p.top_share), what)
                              : std::format("As {} pessoas mais ricas têm {} {}.", p.top_count, pct(p.top_share), what));
        line(std::format("{} de {} concentram metade.", p.half_count, p.holders));
        note(std::format("{} (Gini {}){}", spread_text(p.spread), dec(p.gini),
                         p.without ? std::format(" · {} sem nada", p.without) : std::string{}));
        if (p.richest >= 0) {
            text_col(kMuted, "Quem mais tem:");
            ImGui::SameLine();
            person_link(p.richest, name(p.richest));
        }
    }

    topic("Fé");
    if (p.faith) {
        line(main_faith_text(p));
        std::string others;
        for (std::size_t i = 1; i < p.faiths.size(); ++i)
            others += std::format("{}{} {}", others.empty() ? "" : " · ", pt::faith(p.faiths[i].name), static_cast<int>(p.faiths[i].value));
        if (!others.empty()) note(others);
        note(faith_text(p) + std::format(" {} até agora; {}.", count(static_cast<std::uint64_t>(p.worship), "ida ao culto", "idas ao culto"),
                                         count(static_cast<std::uint64_t>(p.conversions), "mudança de fé", "mudanças de fé")));
    } else {
        note("Religião não é modelada neste cenário.");
    }

    topic("Saúde", std::max(static_cast<int>(p.condition), p.disease ? spreading_level(p.spreading) : 0));
    line(health_text(p));
    if (p.disease) {
        line(spreading_text(p), p.spreading >= view::Spreading::Outbreak ? kError : 0);
        note(std::format("Doença contagiosa: {} até agora, {} no posto, {} por ela.", count(static_cast<std::uint64_t>(p.cases), "caso", "casos"),
                         count(static_cast<std::uint64_t>(p.treated), "tratado", "tratados"),
                         count(static_cast<std::uint64_t>(p.illness_deaths), "morte", "mortes")));
    } else {
        note("Doenças e epidemias não são modeladas neste cenário.");
    }
    if (p.critical) line(count(p.critical, "pessoa em estado crítico", "pessoas em estado crítico") + " (fome, sede, cansaço ou saúde baixa).", kError);
    note(std::format("{} até agora, {} de velhice.", count(p.deaths, "morte", "mortes"), p.old_age_deaths));

    topic("População");
    line(std::format("{}: {}, {}, {}.", count(p.alive, "pessoa", "pessoas"), count(p.children, "criança", "crianças"),
                     count(p.adults, "adulto", "adultos"), count(p.elders, "idoso", "idosos")));
    note(std::format("Neste ano: {}, {}.", count(p.births_this_year, "nascimento", "nascimentos"), count(p.deaths_this_year, "morte", "mortes")));

    topic("Convívio", p.climate == view::Climate::Tense ? 2 : p.climate == view::Climate::Mixed ? 1 : p.climate == view::Climate::Friendly ? 0 : -1);
    line(climate_text(p));
    if (p.couples) note(count(p.couples, "casal", "casais") + ".");

    if (p.work) {
        topic("Trabalho e estudo");
        line(std::format("{} de {} adultos trabalhando.", p.employed, p.working_age));
        note(std::format("Escolaridade média {}; {} com celular.", pct(p.education), p.phones));
        topic("Cultura");
        line(culture_text(p));
    }
}

void Viewer::panorama_years(const view::Panorama& p) {
    section(fonts_.semibold, "Ao longo dos anos");
    if (p.years.empty()) {
        note("O primeiro ano aparece quando o primeiro dia simulado termina.");
        return;
    }
    const std::size_t shown = std::min(panorama_years_shown_, p.years.size());
    for (std::size_t k = 0; k < shown; ++k) {
        const auto& y = p.years[p.years.size() - 1 - k];
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::PushFont(fonts_.semibold, 0);
        text_col(kInk, std::format("Ano {}", y.year));
        ImGui::PopFont();
        const auto people = y.alive_change ? std::format("{} ({:+})", count(y.alive, "pessoa", "pessoas"), y.alive_change) : count(y.alive, "pessoa", "pessoas");
        align_right(ImGui::CalcTextSize(people.c_str()).x);
        text_col(kMuted, people);
        bool any = false;
        auto item = [&](const std::string& s, std::uint32_t ink = 0) {
            wrapped_col(ink ? ink : kSoft, "· " + s);
            any = true;
        };
        if (y.births || y.deaths)
            item(std::format("{}, {}.", count(y.births, "nascimento", "nascimentos"), count(y.deaths, "morte", "mortes")));
        for (const auto& e : y.elections) {
            if (e.winner < 0) item("Eleição sem vencedor.");
            else if (e.winner == e.incumbent)
                item(std::format("Eleição: {} segue na prefeitura ({} de {} votos).", name(e.winner), e.votes, e.turnout));
            else item(std::format("Eleição: {} assume a prefeitura ({} de {} votos).", name(e.winner), e.votes, e.turnout));
        }
        for (const auto& l : y.laws)
            item(std::format("Lei {}: {} ({} a {}).", l.passed ? "aprovada" : "rejeitada", pt::law_change(l.law, l.previous, l.value), l.yes, l.no),
                 l.passed ? kInk : 0);
        for (const auto& g : y.groups_formed) item(std::format("Grupo formado: {}.", pt::group_name(g.name)));
        for (const auto& b : y.establishments_opened)
            item(std::format("{} abriu uma {}.", b.owner.empty() ? "Alguém" : b.owner, pt::establishment_name(b.kind)));
        for (const auto& b : y.establishments_closed)
            item(std::format("A {}{} fechou.", pt::establishment_name(b.kind), b.owner.empty() ? std::string() : " de " + b.owner), kError);
        for (const auto& h : y.blocks_built) item(pt::block_built(h.owner >= 0 ? name(h.owner) : std::string()));
        for (const auto& h : y.evictions) item(pt::event("evicted", name(h.person), {}, {}) + ".", kError);
        if (y.peak == view::Spreading::Epidemic)
            item(std::format("Epidemia: a doença chegou a {} pessoas ao mesmo tempo.", y.peak_sick), kError);
        else if (y.peak == view::Spreading::Outbreak)
            item(std::format("Surto de doença: até {} pessoas doentes ao mesmo tempo.", y.peak_sick), kError);
        else if (y.new_cases)
            item(std::format("{} de doença.", count(static_cast<std::uint64_t>(y.new_cases), "caso", "casos")));
        if (y.illness_deaths) item(std::format("{} pela doença.", count(static_cast<std::uint64_t>(y.illness_deaths), "morte", "mortes")), kError);
        if (y.conversions) item(std::format("{} de religião.", count(static_cast<std::uint64_t>(y.conversions), "mudança", "mudanças")));
        if (y.money && y.gini_trend != view::Trend::Flat)
            item(std::format("Desigualdade {} (Gini {} → {}).", moved(y.gini_trend), dec(y.gini_from), dec(y.gini_to)));
        if (y.health_trend != view::Trend::Flat)
            item(std::format("Saúde média {} ({:.0f} → {:.0f}).", moved(y.health_trend), y.health_from, y.health_to));
        if (y.happiness_trend != view::Trend::Flat)
            item(std::format("Felicidade média {} ({} → {}).", moved(y.happiness_trend), pct(y.happiness_from), pct(y.happiness_to)));
        if (!any) note("Sem mudança marcante.");
    }
    if (shown < p.years.size()) {
        ImGui::Dummy(ImVec2(0, 4));
        if (ImGui::SmallButton(std::format("Mostrar mais {} anos", std::min<std::size_t>(20, p.years.size() - shown)).c_str())) panorama_years_shown_ += 20;
    }
}

}  // namespace ase::viewer
