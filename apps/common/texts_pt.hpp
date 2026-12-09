#pragma once

// Portuguese copy shared by the front ends, including the engine texts an inspector shows. What the model wrote and
// the prompt it reads stay as they are.

#include <algorithm>
#include <array>
#include <cstdint>
#include <charconv>
#include <format>
#include <functional>
#include <string>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace ase::pt {

inline std::string_view lookup(std::string_view key, std::span<const std::pair<std::string_view, std::string_view>> table) {
    for (const auto& [en, txt] : table)
        if (en == key) return txt;
    return key;
}

inline std::string_view action(std::string_view a) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 36> k = {{
        {"idle", "Parado"}, {"move_to", "Indo a um lugar"}, {"explore", "Explorando"}, {"gather", "Coletando"},
        {"eat", "Comendo"}, {"drink", "Bebendo"}, {"rest", "Descansando"}, {"sleep", "Dormindo"},
        {"talk", "Conversando"}, {"share_info", "Contando uma novidade"}, {"propose_trade", "Propondo uma troca"},
        {"accept_trade", "Aceitando uma troca"}, {"reject_trade", "Recusando uma troca"}, {"give", "Dando algo"},
        {"ask_help", "Pedindo ajuda"}, {"deposit", "Guardando no armazém"}, {"take", "Pegando do armazém"},
        {"form_group", "Formando um grupo"}, {"join_group", "Entrando num grupo"}, {"leave_group", "Saindo do grupo"},
        {"build", "Construindo"}, {"pair_up", "Formando um casal"}, {"build_road", "Pavimentando"}, {"plant", "Plantando"},
        {"work", "Trabalhando"}, {"buy", "Comprando"}, {"sell", "Vendendo"}, {"call", "Telefonando"}, {"vote", "Votando"},
        {"vote_law", "Votando uma lei"}, {"run_for_office", "Se candidatando"}, {"propose_law", "Propondo uma lei"},
        {"worship", "Na igreja"}, {"study", "Estudando"}, {"see_doctor", "No médico"}, {"leisure", "Lazer"},
    }};
    for (const auto& [en, txt] : k)
        if (en == a) return txt;
    return a;
}

inline std::string_view building(std::string_view kind) {
    if (kind == "house") return "casa";
    if (kind == "storehouse") return "armazém";
    if (kind == "well") return "poço";
    if (kind == "plaza") return "praça";
    if (kind == "market") return "mercado";
    if (kind == "town_hall") return "prefeitura";
    if (kind == "clinic") return "posto de saúde";
    if (kind == "school") return "escola";
    if (kind == "church") return "igreja";
    if (kind == "sawmill") return "serraria";
    if (kind == "quarry") return "pedreira";
    if (kind == "brickworks") return "olaria";
    if (kind == "bakery") return "padaria";
    if (kind == "restaurant") return "restaurante";
    if (kind == "shop") return "loja";
    if (kind == "house_small") return "casa pequena";
    if (kind == "townhouse") return "sobrado";
    if (kind == "apartment") return "prédio de apartamentos";
    return kind;
}

inline std::string_view terrain(std::size_t t) {
    static constexpr std::array<std::string_view, 6> k = {"Grama", "Água", "Floresta", "Plantação", "Rocha", "Arbustos de frutas"};
    return t < k.size() ? k[t] : "?";
}

inline std::string_view sky(std::size_t s) {
    static constexpr std::array<std::string_view, 5> k = {"Céu limpo", "Nublado", "Chuva", "Neve", "Neblina"};
    return s < k.size() ? k[s] : "N/D";
}

inline std::string_view season(std::size_t s) {
    static constexpr std::array<std::string_view, 4> k = {"Primavera", "Verão", "Outono", "Inverno"};
    return s < k.size() ? k[s] : "N/D";
}

inline std::string_view resource(std::string_view r) {
    if (r == "food") return "Comida";
    if (r == "water") return "Água";
    if (r == "wood") return "Madeira";
    if (r == "stone") return "Pedra";
    if (r == "fiber") return "Fibra";
    return r;
}

inline std::string note(std::string_view n) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"food source was empty", "achou a fonte de comida vazia"}, {"water source was empty", "achou a fonte de água vazia"},
        {"actor not alive", "não está viva"}, {"already a member", "já é do grupo"}, {"already has a partner", "já tem par"},
        {"already in max groups", "já está no máximo de grupos"}, {"already there", "já está lá"},
        {"cannot build that", "não pode construir isso"}, {"cannot pave there", "não pode pavimentar ali"},
        {"cannot target self", "não pode escolher a si mesma"}, {"carrying too much", "carrega demais"},
        {"close family", "é família próxima"}, {"daily message limit reached", "chegou ao limite de mensagens do dia"},
        {"group needs a purpose", "grupo sem propósito"}, {"help needs a resource", "pedido de ajuda sem recurso"},
        {"no food in inventory", "sem comida para comer"}, {"no free ground to build on", "sem terreno livre para construir"},
        {"no free lot beside a street within reach", "sem lote livre à beira de uma rua por perto"},
        {"no member of that group nearby", "nenhum membro do grupo por perto"}, {"no pending proposal", "nenhuma proposta pendente"},
        {"no resource", "sem recurso ali"}, {"no storehouse", "sem armazém"}, {"no water known", "não conhece água"},
        {"not a member", "não é do grupo"}, {"not close enough to each other yet", "ainda não são próximos o bastante"},
        {"not enough to offer", "não tem o bastante para oferecer"}, {"nothing of that to give", "não tem isso para dar"},
        {"nothing to deposit", "nada para guardar"}, {"nothing to share", "nada para contar"},
        {"storehouse has none", "o armazém não tem"}, {"target is asleep", "a outra pessoa está dormindo"},
        {"target not in sight", "a outra pessoa não está à vista"}, {"they already have a partner", "a outra pessoa já tem par"},
        {"they are too young", "a outra pessoa é jovem demais"}, {"too many open proposals", "propostas abertas demais"},
        {"too many open requests", "pedidos abertos demais"}, {"too young for that", "jovem demais para isso"},
        {"too young to act", "jovem demais para agir"}, {"trade amounts must be 1..10", "troca precisa de 1 a 10 unidades"},
        {"trade needs resources", "troca sem recursos"}, {"trade of same resource", "troca do mesmo recurso"},
        {"unknown action", "ação desconhecida"}, {"unknown group", "grupo desconhecido"}, {"unknown place", "lugar desconhecido"},
        {"not available in this world", "não existe neste mundo"}, {"too young to work", "jovem demais para trabalhar"},
        {"retired", "aposentado"}, {"already worked two shifts today", "já trabalhou dois turnos hoje"},
        {"outside working hours", "fora do horário de trabalho"}, {"remote work needs a computer", "trabalho remoto precisa de computador"},
        {"the fields have nothing ready to harvest", "a lavoura não tem nada para colher"}, {"no market", "não há mercado"},
        {"unknown item", "item desconhecido"}, {"too young to drive", "jovem demais para dirigir"},
        {"the market sells food and water", "o mercado vende comida e água"},
        {"the market is closed: nobody runs it", "o mercado está fechado: ninguém cuida dele"},
        {"the market has run out", "o mercado está sem estoque"}, {"the market buys only food", "o mercado só compra comida"},
        {"you run the market", "é quem cuida do mercado"}, {"not enough food to sell", "não tem tanta comida para vender"},
        {"the shopkeeper cannot pay", "o comerciante não tem como pagar"}, {"no phone", "não tem celular"},
        {"nobody to call", "ninguém para ligar"}, {"you do not know them", "não conhece a pessoa"},
        {"they have no phone", "a outra pessoa não tem celular"}, {"they are asleep", "a outra pessoa está dormindo"},
        {"too young to vote", "jovem demais para votar"}, {"no election today", "não há eleição hoje"},
        {"already voted", "já votou"}, {"not a candidate", "não é candidato"}, {"no law to vote on", "não há lei em votação"},
        {"already voted on this law", "já votou nesta lei"}, {"the ballot must be yes or no", "o voto precisa ser sim ou não"},
        {"too young to run", "jovem demais para se candidatar"}, {"candidacies are not open", "as candidaturas não estão abertas"},
        {"already a candidate", "já é candidato"}, {"the ballot is full", "a cédula está cheia"},
        {"only the mayor proposes laws", "só o prefeito propõe leis"}, {"a law is already being voted", "já há uma lei em votação"},
        {"unknown law", "lei desconhecida"}, {"that is already the law", "isso já é a lei"}, {"no church", "não há igreja"},
        {"no school", "não há escola"}, {"no clinic", "não há posto de saúde"}, {"the village has no doctor", "a vila não tem médico"},
        {"not enough money", "dinheiro insuficiente"}, {"nobody answered", "ninguém atendeu"},
        {"no doctor on duty at the clinic", "nenhum médico de plantão no posto"},
    };
    for (const auto& [en, txt] : k)
        if (en == n) return std::string(txt);
    return std::string(n);
}

inline std::string_view occupation(std::string_view o) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"unemployed", "Sem trabalho"}, {"farmer", "Agricultor"}, {"shopkeeper", "Comerciante"}, {"doctor", "Médico"},
        {"teacher", "Professor"}, {"builder", "Pedreiro"}, {"remote_worker", "Trabalho remoto"}, {"retired", "Aposentado"},
        {"student", "Estudante"}, {"sawyer", "Serrador"}, {"quarrier", "Cavouqueiro"}, {"brickmaker", "Oleiro"},
        {"baker", "Padeiro"}, {"cook", "Cozinheiro"}, {"shop_assistant", "Vendedor"},
    };
    return lookup(o, k);
}

inline std::string work_phrase(std::string_view job, bool female) {
    static constexpr std::array<std::array<std::string_view, 3>, 15> k = {{
        {"unemployed", "está sem trabalho", "está sem trabalho"},
        {"farmer", "é agricultor", "é agricultora"},
        {"shopkeeper", "é comerciante", "é comerciante"},
        {"doctor", "é médico", "é médica"},
        {"teacher", "é professor", "é professora"},
        {"builder", "é pedreiro", "é pedreira"},
        {"remote_worker", "trabalha remoto", "trabalha remoto"},
        {"retired", "é aposentado", "é aposentada"},
        {"student", "é estudante", "é estudante"},
        {"sawyer", "é serrador", "é serradora"},
        {"quarrier", "é cavouqueiro", "é cavouqueira"},
        {"brickmaker", "é oleiro", "é oleira"},
        {"baker", "é padeiro", "é padeira"},
        {"cook", "é cozinheiro", "é cozinheira"},
        {"shop_assistant", "é vendedor", "é vendedora"},
    }};
    for (const auto& row : k)
        if (row[0] == job) return std::string(female ? row[2] : row[1]);
    return std::string(job);
}

inline std::string_view item(std::string_view i) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {{"phone", "Celular"}, {"computer", "Computador"}, {"car", "Carro"}};
    return lookup(i, k);
}

inline std::string_view culture(std::string_view c) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"religiosity", "Religiosidade"}, {"tradition", "Tradição"}, {"collectivism", "Coletivismo"}, {"technology", "Gosto por tecnologia"},
    };
    return lookup(c, k);
}

// "Imposto 15% → 10%" or "Auxílio R$ 0 → R$ 20".
inline std::string law_change(std::string_view law, int from, int to) {
    if (law == "tax_rate") return std::format("Imposto {}% → {}%", from, to);
    if (law == "benefit") return std::format("Auxílio R$ {} → R$ {} por dia", from, to);
    return std::format("{} {} → {}", law, from, to);
}

inline std::string_view tally(std::string_view t) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"shifts", "Turnos de trabalho"}, {"shifts_unpaid", "Turnos sem pagamento"}, {"purchases", "Compras no mercado"},
        {"sales", "Vendas ao mercado"}, {"items_bought", "Bens comprados"}, {"calls", "Ligações"}, {"ballots", "Votos para prefeito"},
        {"law_ballots", "Votos em leis"}, {"candidacies", "Candidaturas"}, {"elections", "Eleições"}, {"laws_proposed", "Leis propostas"},
        {"laws_passed", "Leis aprovadas"}, {"worship", "Idas à igreja"}, {"study", "Horas de estudo"}, {"doctor_visits", "Consultas"},
        {"leisure", "Momentos de lazer"}, {"jobs_taken", "Empregos assumidos"}, {"restocks", "Reposições do mercado"},
        {"wages_paid", "Salários pagos"}, {"taxes", "Impostos"}, {"benefits", "Auxílios"}, {"pensions", "Aposentadorias"},
        {"imports", "Compras de fora"}, {"exports", "Vendas para fora"},
    };
    return lookup(t, k);
}

inline std::string money(std::int64_t v) {
    std::string digits = std::to_string(v < 0 ? -v : v);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<std::size_t>(i), ".");
    return (v < 0 ? "−R$ " : "R$ ") + digits;
}

// Engine notes of modern events, "tax_rate 15 -> 10: ..." and "became a doctor".
inline std::string law_note(std::string_view n) {
    const auto sp = n.find(' ');
    const auto arrow = n.find(" -> ");
    if (sp == std::string_view::npos || arrow == std::string_view::npos) return std::string(n);
    int from = 0, to = 0;
    const auto a = n.substr(sp + 1, arrow - sp - 1);
    const auto b = n.substr(arrow + 4);
    std::from_chars(a.data(), a.data() + a.size(), from);
    std::from_chars(b.data(), b.data() + b.size(), to);
    return law_change(n.substr(0, sp), from, to);
}

inline std::string job_note(std::string_view n) {
    if (n.starts_with("became a ")) return "virou " + std::string(occupation(n.substr(9)));
    if (n.starts_with("retired from ")) return "se aposentou (" + std::string(occupation(n.substr(13))) + ")";
    if (n == "finished school") return "terminou a escola";
    if (n == "left: unpaid") return "largou o trabalho por falta de pagamento";
    if (n.starts_with("left: ")) return "ficou sem o trabalho (o estabelecimento fechou)";
    return std::string(n);
}

inline std::string_view establishment_name(std::string_view kind) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"sawmill", "serraria"}, {"quarry", "pedreira"}, {"brickworks", "olaria"},
        {"bakery", "padaria"}, {"restaurant", "restaurante"}, {"shop", "loja"},
    };
    return lookup(kind, k);
}

inline std::string_view good_name(std::size_t i) {
    static constexpr std::string_view k[] = {"pão", "refeição", "roupa", "utilidades"};
    return i < std::size(k) ? k[i] : std::string_view{};
}

inline constexpr std::string_view kPriceColumn = "Preço", kShelfColumn = "Prateleira", kServedColumn = "Atendidos";
inline constexpr std::string_view kCommerceLabel = "Comércio";
inline constexpr std::string_view kCommerceHint = "Produção e comércio abertos por moradores. Prateleira: o que há contra a meta de estoque.";

inline std::string_view open_state(bool open) { return open ? "aberta" : "fechada"; }

// A commerce site under the cursor; `prices` and `shelf` are already joined per good, empty when there is none yet.
inline std::string commerce_tooltip(std::string_view kind_label, bool open, const std::string& owner, int workers, const std::string& prices,
                                    const std::string& shelf, int served_yesterday, int serves) {
    std::string out = std::format("{}{}\nDono: {}\nTrabalhadores: {}\nPreço: {}\nPrateleira: {}", kind_label, open ? "" : " (fechada)",
                                  owner.empty() ? std::string("ninguém") : owner, workers, prices.empty() ? "sem preço ainda" : prices,
                                  shelf.empty() ? "vazia" : shelf);
    if (open) out += std::format("\n{} atendidos ontem de {}", served_yesterday, serves);
    return out;
}

// How many sites of a commerce kind are open and shut, for the town services page.
inline std::string commerce_count(std::string_view kind, int open, int shut) {
    const bool male = kind == "restaurant";
    const std::string_view name = building(kind);
    if (open == 0 && shut == 0) return std::format("{} {} ainda", male ? "nenhum" : "nenhuma", name);
    std::string out(name);
    if (open > 0) out += std::format(" {} {}", open, male ? (open == 1 ? "aberto" : "abertos") : (open == 1 ? "aberta" : "abertas"));
    if (shut > 0) out += std::format("{} {} {}", open > 0 ? " ·" : "", shut, male ? (shut == 1 ? "fechado" : "fechados") : (shut == 1 ? "fechada" : "fechadas"));
    return out;
}

inline std::string_view material_name(std::size_t i) {
    static constexpr std::string_view k[] = {"madeira", "pedra", "tijolo"};
    return i < std::size(k) ? k[i] : std::string_view{};
}

inline std::string building_article(std::string_view kind) {
    if (kind == "storehouse") return "um armazém";
    if (kind == "well") return "um poço";
    if (kind == "house_small") return "uma casa pequena";
    if (kind == "townhouse") return "um sobrado";
    if (kind == "apartment") return "um prédio de apartamentos";
    return "uma casa";
}

inline std::string block_built(const std::string& owner) {
    return owner.empty() ? std::string("Novo prédio de apartamentos pronto.") : "Novo prédio de apartamentos de " + owner + " pronto.";
}

inline std::string_view home_kinds(std::string_view kind) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"house_small", "Casas pequenas"}, {"house", "Casas"}, {"townhouse", "Sobrados"}, {"apartment", "Prédios de apartamentos"},
    };
    return lookup(kind, k);
}

// A home under the cursor: kind, owner, who lives there against its places and, for a block, its flats and rent.
inline std::string home_tooltip(std::string_view kind_label, const std::string& owner, int residents, int capacity, int flats, int flats_let,
                                std::int64_t rent) {
    std::string out = std::format("{}\nDono: {}\n{} de {} lugares", kind_label, owner.empty() ? std::string("ninguém") : owner, residents, capacity);
    if (flats > 1) out += std::format("\nApartamentos alugados: {} de {}\nAluguel: {} por dia", flats_let, flats, money(rent));
    return out;
}

inline std::string_view faith(std::string_view f) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"none", "Sem religião"}, {"catholic", "Católica"}, {"evangelical", "Evangélica"}, {"spiritist", "Espírita"},
        {"afro_brazilian", "Umbanda e candomblé"},
    };
    return lookup(f, k);
}

inline std::string death_cause(std::string_view n) {
    if (n == "old age") return "velhice";
    if (n == "starvation or dehydration") return "fome ou sede";
    if (n == "illness") return "doença";
    return std::string(n);
}

// Sentence for a notable event; empty for events the feed does not show.
inline std::string event(std::string_view kind, const std::string& a, const std::string& b, std::string_view n) {
    if (kind == "talk") return a + " conversou com " + b;
    if (kind == "info_shared") return a + " contou um lugar para " + b;
    if (kind == "trade_proposed") return a + " propôs uma troca a " + b;
    if (kind == "trade_accepted") return b + " aceitou a troca de " + a;
    if (kind == "trade_rejected") return b + " recusou a troca de " + a;
    if (kind == "trade_expired") return "A troca de " + a + (b.empty() ? std::string() : " com " + b) + " expirou sem resposta";
    if (kind == "gift") return a + " deu um presente a " + b;
    if (kind == "help_requested") return a + " pediu ajuda a " + b;
    if (kind == "help_given") return a + " ajudou " + b;
    if (kind == "help_refused") return b + " recusou ajudar " + a;
    if (kind == "group_formed") return a + " formou um grupo";
    if (kind == "group_joined") return a + " entrou num grupo";
    if (kind == "group_left") return a + " saiu de um grupo";
    if (kind == "building_built") return a + " terminou " + building_article(n);
    if (kind == "death") return a + " morreu" + (n.empty() ? std::string() : " (" + death_cause(n) + ")");
    if (kind == "pair_bond") return a + " e " + b + " formaram um casal";
    if (kind == "birth") return a + " teve um bebê: " + std::string(n);
    if (kind == "discovery") return a + " descobriu um lugar";
    if (kind == "action_failed") return a + " " + note(n);
    if (kind == "decision_invalid") return "Decisão de " + a + " recusada: " + note(n);
    if (kind == "candidacy") return a + " se candidatou a prefeito";
    if (kind == "election") return n.starts_with("no valid") ? std::string("Eleição sem candidato válido") : a + " venceu a eleição para prefeito";
    if (kind == "law_proposed") return a + " propôs: " + law_note(n);
    if (kind == "law_decided") return (n.find(": passed") != std::string_view::npos ? "Lei aprovada: " : "Lei rejeitada: ") + law_note(n);
    if (kind == "job_changed") return a + " " + job_note(n);
    if (kind == "establishment_opened")
        return (a.empty() ? std::string("Abriu") : a + " abriu") + " uma " + std::string(establishment_name(n));
    if (kind == "establishment_closed")
        return "A " + std::string(establishment_name(n)) + (a.empty() ? std::string() : " de " + a) + " fechou";
    if (kind == "lease_signed") return a + " alugou um apartamento" + (b.empty() ? std::string() : " de " + b);
    if (kind == "evicted") return a + " foi despejado por falta de aluguel";
    if (kind == "fell_ill") return b.empty() ? a + " adoeceu" : a + " adoeceu (pegou de " + b + ")";
    if (kind == "recovered") return a + (n == "treated at the clinic" ? " sarou com tratamento no posto" : " sarou");
    if (kind == "converted")
        return n == "none" ? a + " deixou a religião" : a + " mudou de fé: " + std::string(faith(n)) + (b.empty() ? "" : ", por influência de " + b);
    return {};
}

inline std::string_view setting_label(std::string_view key) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 31> k = {{
        {"population", "População"}, {"seed", "Semente"}, {"world.scenario", "Ponto de partida"},
        {"world.width", "Largura do mapa (tiles)"}, {"world.height", "Altura do mapa (tiles)"},
        {"world.initial_resources", "Recursos"}, {"world.unequal_distribution", "Distribuição desigual"},
        {"world.houses_per_agent", "Casas por pessoa"}, {"personality", "Personalidades"},
        {"communication.mode", "Comunicação"}, {"communication.max_messages_per_day", "Mensagens por pessoa por dia"},
        {"cognition.mode", "Quem decide"}, {"cognition.saturation", "Quando o modelo atrasa"},
        {"cognition.max_decision_lag_ticks", "Atraso máximo de decisão (ticks)"},
        {"cognition.memory_items", "Memórias em cada prompt"}, {"cognition.persistent_memory", "Memórias duram entre dias"},
        {"cognition.max_queue", "Fila máxima de decisões"}, {"cognition.inference.backend", "Servidor"},
        {"cognition.inference.url", "Endereço"}, {"cognition.inference.model", "Modelo"},
        {"cognition.inference.keep_alive", "Manter carregado"}, {"cognition.inference.slots", "Pedidos em paralelo"},
        {"cognition.inference.max_output_tokens", "Tokens de resposta"}, {"cognition.inference.context_tokens", "Tokens de contexto"},
        {"cognition.inference.temperature", "Temperatura"}, {"cognition.inference.timeout_ms", "Tempo limite (ms)"},
        {"cognition.inference.max_retries", "Tentativas extras"}, {"simulation.autosave_every_days", "Salvar a cada (dias, 0 = nunca)"},
        {"life.days_per_year", "Dias por ano de vida"}, {"life.fertility", "Chance de filho por ano"},
        {"life.household_cap", "Moradores por casa"},
    }};
    for (const auto& [en, txt] : k)
        if (en == key) return txt;
    return key;
}

inline std::string_view option(std::string_view o) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 16> k = {{
        {"free", "Livre"}, {"limited", "Limitada"}, {"barrier", "Esperar cada decisão"},
        {"slow_time", "Desacelerar o relógio"}, {"fallback", "Decidir por regras"}, {"baseline", "Só regras"},
        {"hybrid", "Híbrido"}, {"pure_llm", "Só modelo"}, {"scarce", "Escassos"}, {"normal", "Normais"},
        {"abundant", "Abundantes"}, {"diverse", "Diversas"}, {"similar", "Parecidas"},
        {"established_village", "Vila estabelecida"}, {"genesis", "Gênese, sem construções"},
        {"modern_village", "Vila do século 21"},
    }};
    for (const auto& [en, txt] : k)
        if (en == o) return txt;
    return o;
}

inline std::string_view trait(std::string_view t) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"openness", "Abertura"}, {"conscientiousness", "Disciplina"}, {"extraversion", "Extroversão"},
        {"agreeableness", "Amabilidade"}, {"neuroticism", "Ansiedade"}, {"curiosity", "Curiosidade"},
        {"ambition", "Ambição"}, {"empathy", "Empatia"}, {"courage", "Coragem"}, {"impulsivity", "Impulsividade"},
        {"aggressiveness", "Agressividade"}, {"trust", "Confiança"}, {"risk_tolerance", "Gosto por risco"},
    };
    return lookup(t, k);
}

inline std::string_view emotion(std::string_view e) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"happiness", "Felicidade"}, {"stress", "Estresse"}, {"fear", "Medo"},
        {"anger", "Raiva"}, {"frustration", "Frustração"}, {"satisfaction", "Satisfação"},
    };
    return lookup(e, k);
}

inline std::string_view skill(std::string_view s) {
    if (s == "building") return "Construção";
    if (s == "social") return "Conversa";
    return resource(s);
}

inline std::string_view source(std::string_view s) {
    if (s == "utility") return "regras";
    if (s == "llm") return "modelo";
    if (s == "fallback") return "reserva";
    if (s == "replay") return "replay";
    if (s == "neural") return "rede neural";
    return s;
}

inline std::string resource_lower(std::string_view r) {
    std::string t(resource(r));
    if (!t.empty() && t[0] >= 'A' && t[0] <= 'Z') t[0] = static_cast<char>(t[0] - 'A' + 'a');
    if (t.starts_with("\xC3\x81")) t.replace(0, 2, "\xC3\xA1");  // Água
    return t;
}

using NameOf = std::function<std::string(std::int32_t)>;

// What an agent chose to do, as a short imperative line.
inline std::string decision(std::string_view action, std::string_view res, int amount, bool has_place, int x, int y,
                            std::int32_t target, const NameOf& name_of) {
    const std::string who = target >= 0 ? name_of(target) : std::string();
    const std::string what = res.empty() ? std::string() : (amount > 0 ? std::format("{} ", amount) : std::string()) + resource_lower(res);
    const std::string where = has_place ? std::format(" em ({}, {})", x, y) : std::string();
    auto with = [&](std::string_view verb, std::string_view prep) {
        return who.empty() ? std::string(verb) : std::format("{} {} {}", verb, prep, who);
    };
    if (action == "idle") return "Ficar parado";
    if (action == "move_to") return "Ir até" + (has_place ? std::format(" ({}, {})", x, y) : std::string(" um lugar"));
    if (action == "explore") return "Explorar" + where;
    if (action == "gather") return "Coletar " + (what.empty() ? std::string("recursos") : what) + where;
    if (action == "eat") return "Comer";
    if (action == "drink") return "Beber" + where;
    if (action == "rest") return "Descansar";
    if (action == "sleep") return "Dormir";
    if (action == "talk") return with("Conversar", "com");
    if (action == "share_info") return with("Contar lugares", "a");
    if (action == "propose_trade") return with("Propor uma troca", "a");
    if (action == "accept_trade") return with("Aceitar a troca", "de");
    if (action == "reject_trade") return with("Recusar a troca", "de");
    if (action == "give") return with("Dar " + (what.empty() ? std::string("algo") : what), "a");
    if (action == "ask_help") return with("Pedir ajuda", "a");
    if (action == "deposit") return "Guardar " + (what.empty() ? std::string("") : what + " ") + "no armazém";
    if (action == "take") return "Pegar " + (what.empty() ? std::string("") : what + " ") + "do armazém";
    if (action == "form_group") return "Formar um grupo";
    if (action == "join_group") return "Entrar num grupo";
    if (action == "leave_group") return "Sair do grupo";
    if (action == "build") return "Trabalhar numa obra" + where;
    if (action == "build_road") return "Pavimentar o chão" + where;
    if (action == "plant") return "Plantar uma roça" + where;
    if (action == "pair_up") return with("Formar um casal", "com");
    return std::string(action);
}

inline bool scan(std::string_view s, std::string_view pattern, std::vector<std::string_view>& out);

inline std::string failure(std::string_view why) {
    std::vector<std::string_view> c;
    if (scan(why, "the {} site needs {} wood and {} stone first", c))
        return std::format("a obra de {} precisa antes de {} de madeira e {} de pedra", building_article(c[0]), c[1], c[2]);
    if (scan(why, "a {} is already being built at ({},{})", c))
        return std::format("já há {} sendo construída em ({}, {})", building_article(c[0]), c[1], c[2]);
    if (scan(why, "you already started a house at ({},{})", c)) return std::format("já começou uma casa em ({}, {})", c[0], c[1]);
    if (scan(why, "no unfinished {} there", c)) return std::format("não há obra de {} ali", building_article(c[0]));
    if (scan(why, "a new {} needs wood or stone to start", c)) return std::format("para começar {} é preciso madeira ou pedra", building_article(c[0]));
    if (scan(why, "a road needs {} stone", c)) return std::format("pavimentar pede {} de pedra", c[0]);
    if (scan(why, "a {} costs about {} reais, and you need {} more to live on; you have {}", c))
        return std::format("{} custa uns R$ {}, e é preciso guardar mais R$ {} para viver; tinha R$ {}", building(c[0]), c[1], c[2], c[3]);
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"lost sight of target", "perdeu a pessoa de vista"}, {"no water here", "não havia água aqui"},
        {"proposal no longer open", "a proposta já tinha acabado"}, {"the other party left", "a outra pessoa foi embora"},
        {"not enough to pay", "não tinha o bastante para pagar"}, {"offerer lacks the goods", "quem ofereceu não tinha os itens"},
        {"nothing to move", "não havia nada para levar"}, {"cannot found more groups", "não pode fundar mais grupos"},
        {"could not join", "não conseguiu entrar"}, {"no free ground to build on", "sem terreno livre para construir"},
        {"no free lot beside a street within reach", "não havia lote livre à beira de uma rua por perto"},
        {"carrying too much", "carregando demais"}, {"food source was empty", "a fonte de comida estava vazia"},
        {"water source was empty", "a fonte de água estava vazia"},
        {"already has a partner", "já tem par"}, {"they already have a partner", "a outra pessoa já tem par"},
        {"close family", "são da mesma família"}, {"not close enough to each other yet", "ainda não são próximos o bastante"},
        {"they are too young", "a outra pessoa é jovem demais"}, {"too young for that", "jovem demais para isso"},
        {"too young to act", "jovem demais para agir"}, {"cannot pave there", "não dá para pavimentar ali"},
        {"cannot build that", "isso não se constrói"},
        {"too few people are looking for a home", "poucas pessoas procuram casa"},
    };
    return std::string(lookup(why, k));
}

// Matches `s` against `pattern`; each {} captures the text up to the character that follows it in the pattern.
inline bool scan(std::string_view s, std::string_view pattern, std::vector<std::string_view>& out) {
    out.clear();
    std::size_t i = 0, j = 0;
    while (j < pattern.size()) {
        if (pattern.substr(j, 2) == "{}") {
            j += 2;
            const std::size_t stop = j < pattern.size() ? s.find(pattern[j], i) : s.size();
            if (stop == std::string_view::npos || stop == i) return false;
            out.push_back(s.substr(i, stop - i));
            i = stop;
        } else {
            if (i >= s.size() || s[i] != pattern[j]) return false;
            ++i, ++j;
        }
    }
    return i == s.size();
}

inline int to_int(std::string_view v) {
    int n = 0;
    std::from_chars(v.data(), v.data() + v.size(), n);
    return n;
}

inline float to_float(std::string_view v) {
    if (v.starts_with('+')) v.remove_prefix(1);
    float f = 0;
    std::from_chars(v.data(), v.data() + v.size(), f);
    return f;
}

// Engine outcome text ("gathered 3 food", "failed: ...") in Portuguese; unknown text passes through.
inline std::string outcome(const std::string& o, const NameOf& name_of) {
    std::vector<std::string_view> c;
    if (o.starts_with("failed: ")) return "Falhou: " + failure(std::string_view(o).substr(8));
    if (o.starts_with("rejected by the world: ")) return "O mundo recusou: " + failure(std::string_view(o).substr(23));
    if (o == "waited") return "Esperou";
    if (o == "drank") return "Bebeu";
    if (o == "rested") return "Descansou";
    if (o == "ate 1 food") return "Comeu";
    if (o == "woke up: urgent need") return "Acordou por uma necessidade urgente";
    if (o == "interrupted by a proposal") return "Interrompido por uma proposta";
    if (o.starts_with("arrived at ")) return "Chegou a " + o.substr(11);
    if (o.starts_with("founded ")) return "Fundou " + o.substr(8);
    if (o.starts_with("joined ")) return "Entrou em " + o.substr(7);
    if (o.starts_with("left ")) return "Saiu de " + o.substr(5);
    if (scan(o, "explored, {} new places", c)) return std::format("Explorou e achou {} lugares novos", c[0]);
    if (scan(o, "gathered {} {}", c)) return std::format("Coletou {} {}", c[0], resource_lower(c[1]));
    if (scan(o, "slept, fatigue {}", c)) return std::format("Dormiu; cansaço agora {}", c[0]);
    if (scan(o, "talked with #{} (affinity {})", c)) {
        auto aff = std::format("{:+.2f}", to_float(c[1]));
        std::ranges::replace(aff, '.', ',');
        return std::format("Conversou com {} (afinidade {})", name_of(to_int(c[0])), aff);
    }
    if (scan(o, "shared {} places with #{} ({} new to them)", c))
        return std::format("Contou {} lugares a {}; {} eram novos", c[0], name_of(to_int(c[1])), c[2]);
    if (scan(o, "asked #{} for {} {}", c)) return std::format("Pediu {} {} a {}", c[1], resource_lower(c[2]), name_of(to_int(c[0])));
    if (scan(o, "declined #{}'s {}", c))
        return std::format("Recusou {} de {}", c[1] == "request" ? "o pedido" : "a oferta", name_of(to_int(c[0])));
    if (scan(o, "gave {} {} to #{}", c)) return std::format("Deu {} {} a {}", c[0], resource_lower(c[1]), name_of(to_int(c[2])));
    if (scan(o, "deposited {} {} into storehouse", c)) return std::format("Guardou {} {} no armazém", c[0], resource_lower(c[1]));
    if (scan(o, "took {} {} from storehouse", c)) return std::format("Pegou {} {} do armazém", c[0], resource_lower(c[1]));
    if (scan(o, "paired up with #{}", c)) return std::format("Formou um casal com {}", name_of(to_int(c[0])));
    if (scan(o, "built a {} at ({},{})", c)) return std::format("Terminou {} em ({}, {})", building_article(c[0]), c[1], c[2]);
    if (scan(o, "worked on a {} site at ({},{}): {}% done", c))
        return std::format("Trabalhou na obra de {} em ({}, {}): {}% pronta", building_article(c[0]), c[1], c[2], c[3]);
    if (scan(o, "paved the road at ({},{})", c)) return std::format("Pavimentou o chão em ({}, {})", c[0], c[1]);
    return o;
}

inline std::string memory(std::string_view kind, std::int32_t other, std::string_view res, int amount, int x, int y, int repeats,
                          const NameOf& name_of) {
    const std::string who = other >= 0 ? name_of(other) : std::string("alguém");
    const std::string r = res.empty() ? std::string("recursos") : resource_lower(res);
    const std::string times = repeats > 1 ? std::format(" ({} vezes)", repeats) : std::string();
    if (kind == "found_resource") return std::format("Achou {} em ({}, {}){}", r, x, y, times);
    if (kind == "source_depleted") return std::format("A fonte de {} em ({}, {}) estava vazia{}", r, x, y, times);
    if (kind == "ate") return "Comeu" + times;
    if (kind == "drank") return "Bebeu" + times;
    if (kind == "slept") return "Dormiu" + times;
    if (kind == "talked") return std::format("Conversou com {}{}", who, times);
    if (kind == "met_stranger") return std::format("Conheceu {}", who);
    if (kind == "noticed_stranger") return std::format("Notou {}, alguém que não conhecia", who);
    if (kind == "received_info") return std::format("{} contou sobre {} lugares", who, amount);
    if (kind == "shared_info") return std::format("Contou lugares a {}{}", who, times);
    if (kind == "trade_accepted") return std::format("Trocou com {}{}", who, times);
    if (kind == "trade_rejected") return std::format("{} recusou a troca{}", who, times);
    if (kind == "trade_offered") return std::format("{} ofereceu uma troca", who);
    if (kind == "gift_received") return std::format("Ganhou {} {} de {}{}", amount, r, who, times);
    if (kind == "gift_given") return std::format("Deu {} {} a {}{}", amount, r, who, times);
    if (kind == "help_refused") return std::format("{} se recusou a ajudar{}", who, times);
    if (kind == "joined_group") return std::format("Entrou no grupo de {}", who);
    if (kind == "left_group") return "Saiu de um grupo";
    if (kind == "formed_group") return "Fundou um grupo";
    if (kind == "built") return std::format("Terminou uma obra em ({}, {})", x, y);
    if (kind == "action_failed") return "Uma ação deu errado" + times;
    if (kind == "saw_death")
        return res.empty() ? std::format("Viu {} morrer de velhice", who) : std::format("Viu {} morrer de {}", who, res == "water" ? "sede" : "fome");
    if (kind == "paired_up") return std::format("Formou um casal com {}", who);
    if (kind == "child_born") return std::format("Nasceu {}, seu filho", who);
    return std::string(kind);
}

inline std::string place(std::string_view kind, std::string_view res) {
    if (kind == "resource") return std::string(res.empty() ? std::string_view("Recurso") : resource(res));
    if (kind == "home") return "Sua casa";
    if (kind == "storehouse") return "Armazém";
    if (kind == "well") return "Poço";
    if (kind == "plaza") return "Praça";
    if (kind == "house") return "Casa";
    if (kind == "market") return "Mercado";
    if (kind == "town_hall") return "Prefeitura";
    if (kind == "clinic") return "Posto de saúde";
    if (kind == "school") return "Escola";
    if (kind == "church") return "Igreja";
    if (kind == "sawmill") return "Serraria";
    if (kind == "quarry") return "Pedreira";
    if (kind == "brickworks") return "Olaria";
    if (kind == "bakery") return "Padaria";
    if (kind == "restaurant") return "Restaurante";
    if (kind == "shop") return "Loja";
    if (kind == "house_small") return "Casa pequena";
    if (kind == "townhouse") return "Sobrado";
    if (kind == "apartment") return "Prédio de apartamentos";
    return std::string(kind);
}

inline std::string_view drive(std::string_view d) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"survival", "Sobrevivência"}, {"comfort", "Conforto"}, {"wealth", "Riqueza"}, {"knowledge", "Conhecimento"},
        {"belonging", "Pertencimento"}, {"family", "Família"}, {"altruism", "Altruísmo"}, {"achievement", "Realização"},
    };
    return lookup(d, k);
}

inline std::string_view genome(std::string_view g) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"plasticity", "Plasticidade"}, {"learning_rate", "Taxa de aprendizado"}, {"exploration", "Exploração"},
        {"reward_sensitivity", "Sensibilidade à recompensa"},
    };
    return lookup(g, k);
}

inline std::string_view category(std::string_view c) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"life", "Vida"}, {"social", "Convívio"}, {"group", "Grupos e política"}, {"construction", "Construção"},
        {"economy", "Economia"}, {"knowledge", "Conhecimento"}, {"failure", "Falhas"},
    };
    return lookup(c, k);
}

inline std::string_view stage(std::string_view s) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"infant", "Bebê"}, {"child", "Criança"}, {"adult", "Adulto"}, {"elder", "Idoso"},
    };
    return lookup(s, k);
}

inline std::string_view purpose(std::string_view p) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"farming", "Lavoura"}, {"gathering", "Coleta"}, {"building", "Construção"}, {"mutual_aid", "Ajuda mútua"}, {"social", "Convívio"},
    };
    return lookup(p, k);
}

// The engine names a group "<founder>'s <purpose> group".
inline std::string group_name(std::string_view n) {
    constexpr std::string_view mark = "'s ", tail = " group";
    const auto at = n.rfind(mark);
    if (at == std::string_view::npos || !n.ends_with(tail) || at + mark.size() > n.size() - tail.size()) return std::string(n);
    const auto key = n.substr(at + mark.size(), n.size() - tail.size() - at - mark.size());
    const auto label = purpose(key);
    if (label == key) return std::string(n);
    return std::format("{} de {}", label, n.substr(0, at));
}

inline std::string_view relation(std::string_view r) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"partner", "Par"}, {"mother", "Mãe"}, {"father", "Pai"}, {"child", "Filho"}, {"sibling", "Irmão"},
    };
    return lookup(r, k);
}

inline std::string_view column(std::string_view c) {
    static constexpr std::pair<std::string_view, std::string_view> k[] = {
        {"name", "Nome"}, {"id", "ID"}, {"age", "Idade"}, {"generation", "Geração"}, {"vital", "Estado"},
        {"household", "Família (casa)"}, {"group", "Grupo"}, {"activity", "Atividade"}, {"location", "Local"},
        {"health", "Saúde"}, {"energy", "Energia"}, {"hunger", "Fome"}, {"thirst", "Sede"}, {"mood", "Humor"},
        {"stress", "Estresse"}, {"wealth", "Patrimônio"}, {"skill", "Habilidade"}, {"ties", "Laços"},
        {"friends", "Amizades"}, {"hostile", "Hostis"}, {"memories", "Memórias"}, {"places", "Lugares"},
        {"decisions", "Decisões"}, {"learning", "Aprendizado"}, {"cognition", "Cognição"},
    };
    return lookup(c, k);
}

}  // namespace ase::pt
