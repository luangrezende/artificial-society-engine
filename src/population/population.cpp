#include "population/population.hpp"

#include <algorithm>

namespace ase {

const char* trait_name(Trait t) {
    static constexpr const char* names[] = {
        "openness", "conscientiousness", "extraversion", "agreeableness", "neuroticism",
        "curiosity", "ambition", "empathy", "courage", "impulsivity", "aggressiveness", "trust", "risk_tolerance"};
    return names[static_cast<std::size_t>(t)];
}

const char* to_string(Trigger t) {
    switch (t) {
        case Trigger::None: return "none";
        case Trigger::Idle: return "idle";
        case Trigger::Proposal: return "proposal";
        case Trigger::Stranger: return "stranger";
        case Trigger::Failure: return "failure";
        case Trigger::NewInfo: return "new_info";
        case Trigger::Morning: return "morning";
        case Trigger::Critical: return "critical";
    }
    return "?";
}

float Needs::max() const { return std::max({hunger, thirst, fatigue, loneliness, safety}); }

std::size_t Population::alive_count() const {
    return static_cast<std::size_t>(std::count(alive.begin(), alive.end(), std::uint8_t{1}));
}

const char* to_string(LifeStage s) {
    switch (s) {
        case LifeStage::Infant: return "infant";
        case LifeStage::Child: return "child";
        case LifeStage::Adult: return "adult";
        case LifeStage::Elder: return "elder";
    }
    return "?";
}

AgentId Population::add(std::string name, Vec2i p, float age, const Personality& pers, Sex s, Tick born) {
    auto id = static_cast<AgentId>(alive.size());
    alive.push_back(1);
    pos.push_back(p);
    needs.push_back({});
    health.push_back(100.0f);
    emotions.push_back({});
    personality.push_back(pers);
    inventory.push_back({});
    skills.push_back({});
    home.push_back(kNoBuilding);
    flat.push_back(0);
    age_years.push_back(age);
    action.push_back({});
    awaiting.push_back(0);
    pending_trigger.push_back(Trigger::Idle);
    last_decision.push_back(0);
    messages_today.push_back(0);
    died_at.push_back(0);
    left_at.push_back(kNever);
    sex.push_back(s);
    attraction.push_back(Attraction::Opposite);
    partner.push_back(kNoAgent);
    mother.push_back(kNoAgent);
    father.push_back(kNoAgent);
    born_at.push_back(born);
    pregnant_since.push_back(kNever);
    path.emplace_back();
    Genome g;
    g.temperament = pers;
    genome.push_back(g);
    motives.push_back(motives_from_set_point(set_point_from_personality(pers), MotiveConfig{}));
    names.push_back(std::move(name));
    traces.emplace_back();
    motive_history.emplace_back();
    return id;
}

void Population::trace(AgentId a, DecisionTrace t) {
    auto& q = traces[a];
    q.push_back(std::move(t));
    while (q.size() > 12) q.pop_front();
}

Attraction drawn_attraction(std::uint64_t seed, AgentId a) {
    Rng rng(mix_seed(seed, 0xA77AC7), a);
    const float u = rng.unit();
    return u < 0.0124f ? Attraction::Same : u < 0.0196f ? Attraction::Both : Attraction::Opposite;
}

bool attracted(const Population& pop, AgentId a, AgentId to) {
    const bool same = pop.sex[a] == pop.sex[to];
    return pop.attraction[a] == Attraction::Both || (pop.attraction[a] == Attraction::Same) == same;
}

Personality random_personality(Rng& rng, bool similar) {
    Personality p;
    for (auto& v : p.v) {
        int x;
        if (similar) {
            x = rng.range(45, 60);
        } else {
            int r1 = rng.range(0, 100);
            int r2 = rng.range(0, 100);
            int jitter = rng.range(-20, 20);
            x = std::clamp((r1 + r2) / 2 + jitter, 0, 100);
        }
        v = static_cast<std::uint8_t>(x);
    }
    return p;
}

namespace {

constexpr std::string_view kFemale[] = {
    "Maria", "Ana", "Francisca", "Antônia", "Adriana", "Juliana", "Márcia", "Fernanda", "Patrícia", "Aline",
    "Sandra", "Camila", "Amanda", "Bruna", "Jéssica", "Letícia", "Júlia", "Luciana", "Vanessa", "Mariana",
    "Gabriela", "Vera", "Vitória", "Larissa", "Cláudia", "Beatriz", "Rita", "Luana", "Sônia", "Renata",
    "Eliane", "Josefa", "Simone", "Natália", "Raimunda", "Carla", "Débora", "Rafaela", "Tatiane", "Isabela",
    "Helena", "Alice", "Laura", "Valentina", "Sophia", "Manuela", "Lívia", "Heloísa", "Cecília", "Lorena",
    "Giovana", "Yasmin", "Rosângela", "Conceição", "Tereza", "Lúcia", "Aparecida", "Fabiana", "Daniela", "Priscila"};

constexpr std::string_view kMale[] = {
    "José", "João", "Antônio", "Francisco", "Carlos", "Paulo", "Pedro", "Lucas", "Luiz", "Marcos",
    "Luís", "Gabriel", "Rafael", "Daniel", "Marcelo", "Bruno", "Eduardo", "Felipe", "Raimundo", "Rodrigo",
    "Manoel", "Mateus", "André", "Fernando", "Fábio", "Leonardo", "Gustavo", "Guilherme", "Leandro", "Tiago",
    "Anderson", "Ricardo", "Márcio", "Jorge", "Sebastião", "Alexandre", "Roberto", "Edson", "Diego", "Vítor",
    "Sérgio", "Cláudio", "Matheus", "Thiago", "Geraldo", "Adriano", "Luciano", "Júlio", "Renato", "Alex",
    "Miguel", "Arthur", "Heitor", "Bernardo", "Davi", "Théo", "Lorenzo", "Benício", "Joaquim", "Caio"};

constexpr std::string_view kFemaleSecond[] = {"Clara", "Eduarda", "Luiza", "Fernanda", "Cecília", "Vitória", "Júlia", "Helena"};
constexpr std::string_view kMaleSecond[] = {"Pedro", "Henrique", "Paulo", "Eduardo", "Miguel", "Gabriel", "Vítor", "Carlos"};

constexpr std::string_view kSurnames[] = {
    "Silva", "Santos", "Oliveira", "Souza", "Rodrigues", "Ferreira", "Alves", "Pereira", "Lima", "Gomes",
    "Costa", "Ribeiro", "Martins", "Carvalho", "Almeida", "Lopes", "Soares", "Fernandes", "Vieira", "Barbosa",
    "Rocha", "Dias", "Nascimento", "Andrade", "Moreira", "Nunes", "Marques", "Machado", "Mendes", "Freitas",
    "Cardoso", "Ramos", "Gonçalves", "Santana", "Teixeira", "Araújo", "Pinto", "Correia", "Cavalcanti", "Monteiro",
    "Moura", "Batista", "Campos", "Reis", "Castro", "Miranda", "Cunha", "Pires", "Rezende", "Farias",
    "Nogueira", "Brito", "Medeiros", "Macedo", "Azevedo", "Magalhães", "Fonseca", "Siqueira", "Tavares", "Coelho"};

template <std::size_t N>
std::string_view pick(Rng& rng, const std::string_view (&list)[N]) {
    return list[rng.below(static_cast<std::uint32_t>(N))];
}

}  // namespace

std::string random_name(Rng& rng, Sex sex, std::string_view family) {
    const bool female = sex == Sex::Female;
    const std::string_view given = female ? pick(rng, kFemale) : pick(rng, kMale);
    const std::string_view drawn_surname = pick(rng, kSurnames);
    // Always three draws, so the caller's stream (ages, personality, inventory) does not depend on the name.
    const std::uint32_t compound = rng.below(4 * static_cast<std::uint32_t>(std::size(kFemaleSecond)));
    static_assert(std::size(kFemaleSecond) == std::size(kMaleSecond));

    std::string s(given);
    if (compound < std::size(kFemaleSecond)) {
        const std::string_view second = female ? kFemaleSecond[compound] : kMaleSecond[compound];
        if (second != given) {
            s += ' ';
            s += second;
        }
    }
    s += ' ';
    s += family.empty() ? drawn_surname : family;
    return s;
}

std::string_view surname_of(std::string_view full_name) {
    const auto space = full_name.rfind(' ');
    return space == std::string_view::npos ? std::string_view{} : full_name.substr(space + 1);
}

}  // namespace ase
