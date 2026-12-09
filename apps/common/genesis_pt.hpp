#pragma once

// Portuguese copy of the Genesis lab's engine names (ADR 0016); unknown names pass through unchanged.

#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "texts_pt.hpp"

namespace ase::pt::genesis {

using Pair = std::pair<std::string_view, std::string_view>;

inline std::string_view ground(std::string_view g) {
    static constexpr Pair k[] = {{"grass", "Grama"}, {"water", "Água"},       {"forest", "Floresta"},
                                 {"rock", "Rocha"},  {"bush", "Arbustos"}, {"bare", "Chão nu"}};
    return lookup(g, k);
}

inline std::string_view matter(std::string_view m) {
    static constexpr Pair k[] = {{"wood", "madeira"}, {"stone", "pedra"}, {"earth", "terra"},    {"leaves", "folhas"},
                                 {"fiber", "fibra"},  {"food", "comida"}, {"composite", "mistura"}};
    return lookup(m, k);
}

inline std::string_view property(std::string_view p) {
    static constexpr Pair k[] = {{"mass", "massa"},
                                 {"density", "densidade"},
                                 {"strength", "resistência"},
                                 {"stiffness", "rigidez"},
                                 {"flexibility", "flexibilidade"},
                                 {"permeability", "permeabilidade"},
                                 {"insulation", "isolamento"},
                                 {"combustibility", "combustibilidade"},
                                 {"durability", "durabilidade"},
                                 {"load_capacity", "capacidade de carga"}};
    return lookup(p, k);
}

inline std::string_view act(std::string_view a) {
    static constexpr Pair k[] = {{"idle", "Parado"},         {"explore", "Explorando"},     {"look", "Olhando"},
                                 {"separate", "Tirando do chão"}, {"pick", "Pegando"},       {"drop", "Largando"},
                                 {"place", "Colocando"},     {"bind", "Amarrando"},         {"test", "Testando"},
                                 {"kindle", "Fazendo fogo"}, {"mix", "Misturando"},         {"eat", "Comendo"},
                                 {"drink", "Bebendo"},       {"rest", "Descansando"},       {"sleep", "Dormindo"},
                                 {"tell", "Contando"},       {"demonstrate", "Mostrando"}, {"teach", "Ensinando"}};
    return lookup(a, k);
}

inline std::string_view method(std::string_view m) {
    static constexpr Pair k[] = {{"look", "olhar"},          {"heft", "levantar"},        {"bend", "dobrar"},
                                 {"soak", "molhar"},         {"burn", "queimar"},         {"load", "carregar"},
                                 {"structure", "estrutura"}, {"exposure", "exposição"}, {"told", "ouviu"},
                                 {"watched", "viu alguém"}};
    return lookup(m, k);
}

inline std::string_view provenance(std::string_view p) {
    static constexpr Pair k[] = {{"lived", "vivido"},     {"told", "contado"},       {"inferred", "inferido"},
                                 {"imagined", "imaginado"}, {"reflected", "refletido"}};
    return lookup(p, k);
}

inline std::string_view discovery(std::string_view d) {
    static constexpr Pair k[] = {{"property", "Propriedade"},       {"misconception", "Equívoco"},
                                 {"cover", "Cobertura própria"},    {"bridge", "Vão sem poste"},
                                 {"binding", "Amarração no vento"}, {"fire", "Fogo"},
                                 {"mixture", "Mistura"}};
    return lookup(d, k);
}

inline std::string_view episode(std::string_view e) {
    static constexpr Pair k[] = {{"discovery", "Descobriu"},     {"misconception", "Concluiu errado"},
                                 {"collapse", "Desabou"},        {"soaked", "Ficou encharcado"},
                                 {"cold", "Passou frio"},        {"told_by", "Ouviu de alguém"},
                                 {"taught", "Foi ensinado"},     {"hypothesis", "Testou uma hipótese"},
                                 {"changed_mind", "Mudou de ideia"}, {"fire", "Fogo"},
                                 {"mixed", "Misturou"},          {"contradicted", "Foi contrariado"}};
    return lookup(e, k);
}

inline std::string_view goal(std::string_view g) {
    static constexpr Pair k[] = {{"stay_dry", "Ficar seco"}, {"stay_warm", "Ficar aquecido"}};
    return lookup(g, k);
}

inline std::string_view hypothesis_state(std::string_view s) {
    static constexpr Pair k[] = {{"open", "em aberto"}, {"supported", "confirmada"}, {"refuted", "refutada"}};
    return lookup(s, k);
}

inline std::string_view feature(std::string_view f) {
    static constexpr Pair k[] = {{"bias", "base"},
                                 {"upright", "em pé"},
                                 {"flat_raised", "deitada no alto"},
                                 {"on_upright", "sobre peça em pé"},
                                 {"on_flat", "sobre peça deitada"},
                                 {"neighbours", "vizinhos na altura"},
                                 {"bridges", "vão entre apoios"},
                                 {"tied", "amarrada"},
                                 {"load_ratio", "carga / capacidade"},
                                 {"stiffness", "rigidez"},
                                 {"height", "altura"},
                                 {"covered", "coberto"},
                                 {"cover_perm", "permeab. da cobertura"},
                                 {"sides", "lados fechados"},
                                 {"cover_insul", "isolamento da cobertura"},
                                 {"fire", "fogo perto"}};
    return lookup(f, k);
}

inline std::string_view arm(std::string_view a) {
    static constexpr Pair k[] = {{"learning", "Aprendendo"}, {"frozen", "Sem aprender"}, {"recipe", "Com receita"}};
    return lookup(a, k);
}

inline std::string_view sky(std::string_view s) {
    static constexpr Pair k[] = {{"clear", "Céu limpo"}, {"cloudy", "Nublado"}, {"rain", "Chuva"},
                                 {"snow", "Neve"},       {"fog", "Neblina"}};
    return lookup(s, k);
}

inline std::string_view season(std::string_view s) {
    static constexpr Pair k[] = {{"spring", "Primavera"}, {"summer", "Verão"}, {"autumn", "Outono"}, {"winter", "Inverno"}};
    return lookup(s, k);
}

inline std::string_view wind_from(int d) {
    static constexpr std::string_view k[] = {"do norte", "do leste", "do sul", "do oeste"};
    return d >= 0 && d < 4 ? k[d] : "N/D";
}

namespace detail {

inline std::string_view word(std::string_view& s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    const auto sp = s.find(' ');
    const std::string_view w = s.substr(0, sp);
    s = sp == std::string_view::npos ? std::string_view() : s.substr(sp + 1);
    return w;
}

inline std::string_view fail_reason(std::string_view r) {
    static constexpr Pair k[] = {{"nothing there", "não havia nada ali"},
                                 {"not free", "a peça não estava livre"},
                                 {"empty hands", "mãos vazias"},
                                 {"not holding it", "não estava segurando a peça"},
                                 {"slot taken", "o lugar já estava ocupado"},
                                 {"no fibre in hand", "sem fibra na mão"},
                                 {"cannot tie these", "não dá para amarrar essas peças"},
                                 {"no water", "sem água perto"},
                                 {"no fire", "sem fogo perto"},
                                 {"needs a second piece", "precisa de uma segunda peça"},
                                 {"no probe", "nenhum teste escolhido"},
                                 {"needs two pieces", "precisa de duas peças"},
                                 {"no flame", "não pegou fogo"},
                                 {"needs water to work it", "precisa de água para trabalhar"},
                                 {"same matter", "as duas peças são da mesma matéria"},
                                 {"no food", "sem comida"},
                                 {"nobody", "ninguém por perto"},
                                 {"too far", "longe demais"},
                                 {"nothing learned yet", "ainda não aprendeu nada para ensinar"}};
    return lookup(r, k);
}

inline std::string_view collapse_reason(std::string_view r) {
    static constexpr Pair k[] = {{"no_support", "sem apoio"}, {"overload", "por excesso de carga"}, {"wind", "pelo vento"},
                                 {"decay", "pelo desgaste"}, {"none", "retirada"}};
    return lookup(r, k);
}

inline std::string_view probe(std::string_view p) {
    static constexpr Pair k[] = {{"bend", "dobrou"}, {"soak", "molhou"}, {"burn", "queimou"}, {"load", "pôs peso sobre"}};
    return lookup(p, k);
}

inline std::string_view orientation(std::string_view o) { return o == "flat" ? "deitada" : o == "upright" ? "em pé" : o; }

}  // namespace detail

// One line of the lab's event log in Portuguese. The engine writes short English phrases ("placed wood flat z1",
// "collapse wind leaves", "tell Ana stone.mass", "soak: no water"); anything not recognised is shown as written.
inline std::string event(std::string_view what) {
    using namespace detail;
    if (const auto colon = what.find(": "); colon != std::string_view::npos) {
        const std::string_view reason = what.substr(colon + 2);
        constexpr std::string_view kNotHere = " not here";
        if (reason.ends_with(kNotHere))
            return std::format("não conseguiu: não havia {} aqui", matter(reason.substr(0, reason.size() - kNotHere.size())));
        return std::format("não conseguiu: {}", fail_reason(reason));
    }
    std::string_view rest = what;
    const std::string_view head = word(rest);
    if (head == "placed" || head == "fell") {
        const std::string_view m = word(rest), o = word(rest), z = word(rest);
        const bool tied = word(rest) == "tied";
        return std::format("{} {} {} na altura {}{}", head == "placed" ? "colocou" : "colocou e caiu:", matter(m), orientation(o),
                           z.size() > 1 ? z.substr(1) : z, tied ? ", amarrada" : "");
    }
    if (head == "collapse") {
        const std::string_view why = word(rest), m = word(rest);
        return std::format("{} desabou {}", matter(m), collapse_reason(why));
    }
    if (head == "look") return std::format("olhou {}", matter(word(rest)));
    if (head == "separate") return std::format("tirou {} do chão", matter(word(rest)));
    if (head == "bend" || head == "soak" || head == "burn" || head == "load") return std::format("{} {} para ver", probe(head), matter(word(rest)));
    if (head == "tied") return "amarrou duas peças com fibra";
    if (head == "fire") return "acendeu fogo";
    if (head == "mixed") return "misturou duas matérias";
    if (head == "died") return "morreu";
    if (head == "teach") return std::format("ensinou {}", word(rest));
    if (head == "tell") {
        const std::string_view who = word(rest), pair = word(rest);
        const auto dot = pair.find('.');
        if (dot == std::string_view::npos) return std::format("contou algo a {}", who);
        return std::format("contou a {} sobre {} de {}", who, property(pair.substr(dot + 1)), matter(pair.substr(0, dot)));
    }
    return std::string(what);
}

}  // namespace ase::pt::genesis
