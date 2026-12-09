#include <algorithm>
#include <cctype>
#include <format>
#include <iterator>
#include <string>

#include "inference/backend.hpp"
#include "psyche/psyche.hpp"
#include "simulation/state.hpp"

namespace ase {

namespace {

constexpr std::size_t kReflectionCap = 32;
constexpr std::size_t kPromptEvents = 12;

bool alive(const WorldState& s, AgentId a) { return a < s.pop.size() && s.pop.alive[a]; }

std::string lower(std::string_view t) {
    std::string out(t);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<std::string> tokens(std::string_view text) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : lower(text)) {
        const auto u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) || u >= 0x80 || ch == '+') cur.push_back(ch);
        else if (!cur.empty()) out.push_back(std::exchange(cur, {}));
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string verb(ActionType a, Resource r = Resource::Count) {
    switch (a) {
        case ActionType::Gather: return r < Resource::Count ? std::format("gather {}", resource_name(r)) : "gather";
        case ActionType::Explore: return "explore";
        case ActionType::MoveTo: return "walk somewhere";
        case ActionType::Eat: return "eat";
        case ActionType::Drink: return "drink";
        case ActionType::Rest: return "rest";
        case ActionType::Sleep: return "sleep";
        case ActionType::Talk: return "talk with someone";
        case ActionType::ShareInfo: return "tell someone where to find things";
        case ActionType::ProposeTrade: return "offer a trade";
        case ActionType::AcceptTrade: return "accept a trade";
        case ActionType::RejectTrade: return "turn down a trade";
        case ActionType::Give: return "give something away";
        case ActionType::AskHelp: return "ask for help";
        case ActionType::Deposit: return "put goods in the store";
        case ActionType::Take: return "take goods from the store";
        case ActionType::FormGroup: return "start a group";
        case ActionType::JoinGroup: return "join a group";
        case ActionType::LeaveGroup: return "leave a group";
        case ActionType::Build: return "build";
        case ActionType::PairUp: return "become a couple";
        case ActionType::BuildRoad: return "make a path";
        case ActionType::Plant: return "sow a field";
        default: return "wait";
    }
}

std::string feature_phrase(std::uint8_t f) {
    switch (f) {
        case 1: return "it is night";
        case 2: return "I am hungry";
        case 3: return "I am thirsty";
        case 4: return "I am tired";
        case 5: return "many people are around";
        case 6: return "I am alone";
        case 7: return "the other person is someone I trust";
        case 8: return "the other person is a stranger";
        default: return "something else is true";
    }
}

std::string when(Tick t) {
    const int day = static_cast<int>(t / kTicksPerDay);
    const int hour = static_cast<int>(t % kTicksPerDay) / kTicksPerHour;
    const char* part = hour < 6 ? "night" : hour < 12 ? "morning" : hour < 18 ? "afternoon" : hour < 21 ? "evening" : "night";
    return std::format("day {}, {}", day, part);
}

std::string name_of(const WorldState& s, AgentId a) { return a < s.pop.size() ? s.pop.names[a] : std::string("someone"); }

std::string describe(const WorldState& s, const LifeEvent& e) {
    const std::string who = name_of(s, e.other);
    switch (e.kind) {
        case LifeEventKind::FirstSuccess: return std::format("The first time I managed to {}.", verb(e.action, e.resource));
        case LifeEventKind::FirstFailure: return std::format("The first time I tried to {} and failed.", verb(e.action, e.resource));
        case LifeEventKind::Bonded: return std::format("{} and I became a couple.", who);
        case LifeEventKind::ChildBorn: return std::format("My child {} was born.", who);
        case LifeEventKind::KinDied: return std::format("{}, of my family, died.", who);
        case LifeEventKind::SawDeath: return std::format("I saw {} die.", who);
        case LifeEventKind::GiftReceived: return std::format("{} gave me something without being asked.", who);
        case LifeEventKind::HelpRefused: return std::format("I asked {} for help and was refused.", who);
        case LifeEventKind::HelpReceived: return std::format("I asked {} for help and got it.", who);
        case LifeEventKind::JoinedGroup: return "I joined a group.";
        case LifeEventKind::FoundedGroup: return "I started a group.";
        case LifeEventKind::Built: return "I finished building something.";
        case LifeEventKind::LearnedFromOther: return std::format("{} told me where to find things.", who);
        case LifeEventKind::TaughtOther: return std::format("I told {} where to find things.", who);
        case LifeEventKind::Contradiction: return std::format("I thought I knew how well I {}, but it turned out differently.", verb(e.action));
        case LifeEventKind::HypothesisSupported: return std::format("A guess of mine about how to {} kept proving right.", verb(e.action));
        case LifeEventKind::HypothesisRefuted: return std::format("A guess of mine about how to {} proved wrong.", verb(e.action));
        case LifeEventKind::GoalSet: return "I set myself something to do.";
        case LifeEventKind::GoalReached: return "I did what I had set out to do.";
        case LifeEventKind::GoalAbandoned: return "I gave up on something I had set out to do.";
        case LifeEventKind::Reflection: return "I stopped to think about my life.";
        case LifeEventKind::Hardship: return "Days of hardship: hunger, thirst or exhaustion that did not let up.";
        case LifeEventKind::CameOfAge: return "I became an adult.";
        case LifeEventKind::Surprise:
            return e.valence < 0.0f ? std::format("I tried to {} and it failed; I had expected it to work.", verb(e.action, e.resource))
                                    : std::format("I tried to {} and it worked; I had expected it to fail.", verb(e.action, e.resource));
        default: return "Something happened.";
    }
}

std::vector<const LifeEvent*> retrieve(const Psyche& p, Tick now) {
    std::vector<const LifeEvent*> all;
    for (const auto& e : p.life) all.push_back(&e);
    auto score = [&](const LifeEvent* e) {
        const float days = static_cast<float>(now - e->tick) / static_cast<float>(kTicksPerDay);
        return e->importance + std::abs(e->valence) * 0.3f + 1.0f / (1.0f + days);
    };
    std::sort(all.begin(), all.end(), [&](const LifeEvent* x, const LifeEvent* y) { return score(x) > score(y); });
    if (all.size() > kPromptEvents) all.resize(kPromptEvents);
    std::sort(all.begin(), all.end(), [](const LifeEvent* x, const LifeEvent* y) { return x->tick < y->tick; });
    return all;
}

nlohmann::ordered_json reflection_schema() {
    return {
        {"type", "object"},
        {"properties",
         {{"thought", {{"type", "string"}}},
          {"cites", {{"type", "array"}, {"items", {{"type", "string"}}}}},
          {"question", {{"type", "string"}}},
          {"hypothesis", {{"type", "string"}}},
          {"goal", {{"type", "string"}, {"enum", {"none", "explore", "practice", "bond", "investigate"}}}}}},
        {"required", {"thought", "cites", "question", "hypothesis", "goal"}},
        {"additionalProperties", false},
    };
}

void apply_reflected_goal(WorldState& s, AgentId a, Psyche& p, std::string_view goal, std::uint32_t reflection_id, Reflection& r) {
    Goal g;
    g.origin = Provenance::Reflected;
    if (goal == "explore") {
        g.kind = GoalKind::Explore;
    } else if (goal == "practice") {
        int best = -1;
        float lp = -1.0f;
        for (std::size_t k = 0; k < kActionCount; ++k)
            if (p.world.experiences[k] > 0 && p.progress[k].learning_progress > lp) {
                lp = p.progress[k].learning_progress;
                best = static_cast<int>(k);
            }
        if (best < 0) return;
        g.kind = GoalKind::Master;
        g.action = static_cast<ActionType>(best);
    } else if (goal == "bond") {
        const OtherModel* bestm = nullptr;
        for (const auto& m : p.others)
            if (alive(s, m.other) && (!bestm || m.coop_yes / (m.coop_yes + m.coop_no) > bestm->coop_yes / (bestm->coop_yes + bestm->coop_no))) bestm = &m;
        if (!bestm) return;
        g.kind = GoalKind::Bond;
        g.other = bestm->other;
    } else if (goal == "investigate") {
        const Question* q = nullptr;
        for (const auto& x : p.questions)
            if (x.open && x.topic == QuestionTopic::Outcome) q = &x;
        if (!q) return;
        g.kind = GoalKind::Investigate;
        g.action = q->action;
        g.question = q->id;
    } else {
        return;
    }
    std::size_t active = 0;
    for (const auto& x : p.goals) active += x.active ? 1 : 0;
    if (active >= 2) return;
    g.id = p.next_id++;
    g.set = s.now();
    p.goals.push_back(g);
    r.effects.push_back(std::format("G{}", g.id));
    LifeEvent e;
    e.id = p.next_id++;
    e.tick = s.now();
    e.kind = LifeEventKind::GoalSet;
    e.provenance = Provenance::Reflected;
    e.importance = 0.4f;
    e.ref = g.id;
    e.chapter = p.chapters.empty() ? 0 : p.chapters.back().index;
    (void)reflection_id;
    p.life.push_back(e);
}

bool memory_id_at(std::string_view t, std::size_t i, std::size_t* end) {
    if (i >= t.size() || t[i] != 'E' || (i > 0 && std::isalnum(static_cast<unsigned char>(t[i - 1])))) return false;
    std::size_t k = i + 1;
    while (k < t.size() && std::isdigit(static_cast<unsigned char>(t[k]))) ++k;
    if (k == i + 1 || (k < t.size() && std::isalpha(static_cast<unsigned char>(t[k])))) return false;
    *end = k;
    return true;
}

// An earlier thought keeps its words but not its citations: ids of memories the prompt no longer lists would be
// cited again as if they were shown.
std::string without_memory_ids(std::string_view t) {
    std::string out;
    for (std::size_t i = 0; i < t.size();) {
        std::size_t end = 0;
        if (t[i] == '(' || t[i] == '[') {
            const char close = t[i] == '(' ? ')' : ']';
            std::size_t k = i + 1;
            bool ids = false, only_ids = true;
            while (k < t.size() && t[k] != close) {
                if (memory_id_at(t, k, &end)) {
                    ids = true;
                    k = end;
                } else if (t[k] == ',' || t[k] == ' ') {
                    ++k;
                } else {
                    only_ids = false;
                    break;
                }
            }
            if (ids && only_ids && k < t.size()) {
                while (!out.empty() && out.back() == ' ') out.pop_back();
                i = k + 1;
                continue;
            }
        }
        if (memory_id_at(t, i, &end)) {
            while (!out.empty() && out.back() == ' ') out.pop_back();
            i = end;
            continue;
        }
        out += t[i++];
    }
    return out;
}

struct OwnRecord {
    int tries = 0, failures = 0;
    Tick last_failure = 0;
};

OwnRecord own_record(const Psyche& p, ActionType action) {
    OwnRecord r;
    for (const auto& x : p.predictions) {
        if (x.action != action) continue;
        ++r.tries;
        if (!x.success) {
            ++r.failures;
            r.last_failure = x.tick;
        }
    }
    return r;
}

int count(float x) { return static_cast<int>(x + 0.5f); }

}  // namespace

std::string_view reflection_system_prompt(std::string_view style) {
    if (style == "phrased")
        return "You give voice to the private thoughts of one person, using only what that person remembers and believes, "
               "listed below. Write in first person, in plain words, at most three sentences. Mention only events from the "
               "list and put their ids (like E12) in cites. If something puzzles this person, write one question in "
               "question; if they have a guess about why something happens, write it in hypothesis; otherwise leave them "
               "empty. In goal, put what they want to do next.";
    return "You give voice to the private thoughts of one person, using only what that person remembers and believes, "
           "listed below. Write in first person, in plain words, at most three short sentences, in your own words rather "
           "than copying lines of the list. Cite only ids that appear in the list (like E12), in cites. If "
           "something puzzles this person, write one question in question; if they have a guess about why something "
           "happens, write it in hypothesis; otherwise leave them empty. In goal, put what they want to do next.";
}

std::string reflection_prompt(const WorldState& s, AgentId a, std::vector<std::uint32_t>* context_ids) {
    const auto& p = s.psyche.of(a);
    const auto& pop = s.pop;
    std::string out = std::format("I am {}, {} years old.\n", pop.names[a], static_cast<int>(pop.age_years[a]));

    out += "\nWhat I remember:\n";
    std::vector<std::uint32_t> shown;
    for (const auto* e : retrieve(p, s.now())) {
        out += std::format("E{} ({}): {}\n", e->id, when(e->tick), describe(s, *e));
        shown.push_back(e->id);
    }
    if (context_ids) context_ids->insert(context_ids->end(), shown.begin(), shown.end());
    // A fact without a memory id invites the model to invent one when it cites it.
    auto see = [&](const std::vector<std::uint32_t>& sources) {
        std::string ids;
        for (const auto id : sources)
            if (std::find(shown.begin(), shown.end(), id) != shown.end()) ids += std::format("{}E{}", ids.empty() ? "" : ", ", id);
        return ids.empty() ? std::string() : " (see " + ids + ")";
    };

    std::string self;
    for (std::size_t k = 0; k < kActionCount; ++k) {
        if (p.self.competence_n[k] < 3) continue;
        const float c = p.self.competence[k];
        const char* how = c > 0.8f ? "almost always manage to" : c > 0.5f ? "usually manage to" : c > 0.2f ? "often fail to" : "rarely manage to";
        self += std::format("I {} {}.\n", how, verb(static_cast<ActionType>(k)));
    }
    if (p.self.own_actions > 20) {
        if (p.self.sociability > 0.3f) self += "I spend much of my time with others.\n";
        if (p.self.generosity > 0.2f) self += "I often give or share.\n";
        if (p.self.exploration > 0.2f) self += "I often go exploring.\n";
    }
    if (!self.empty()) out += "\nWhat I believe about myself:\n" + self;

    // Facts, not sentences: a ready-made sentence in the list comes back as the question or the guess.
    const bool facts = s.cfg.psyche.reflection_prompt != "phrased";
    std::string puzzles;
    for (const auto& q : p.questions) {
        if (!q.open || q.origin == Provenance::Reflected) continue;
        if (facts && q.topic == QuestionTopic::Outcome) {
            const auto r = own_record(p, q.action);
            puzzles += r.failures > 0 ? std::format("Trying to {}: {} of {} recent tries worked; the last failure was on {}{}.\n", verb(q.action),
                                                    r.tries - r.failures, r.tries, when(r.last_failure), see(q.sources))
                                      : std::format("Trying to {}: it failed on {}{}.\n", verb(q.action), when(q.asked), see(q.sources));
            continue;
        }
        if (facts && q.topic == QuestionTopic::Self) {
            const auto r = own_record(p, q.action);
            const auto k = static_cast<std::size_t>(q.action);
            puzzles += std::format("I believed {} of my tries to {} work; {} of {} recent tries did{}.\n",
                                   p.self.competence[k] > 0.8f ? "almost all" : p.self.competence[k] > 0.5f ? "most" : "few", verb(q.action),
                                   r.tries - r.failures, r.tries, see(q.sources));
            continue;
        }
        switch (q.topic) {
            case QuestionTopic::Outcome: puzzles += std::format("Sometimes I fail to {} when I expected to manage.\n", verb(q.action)); break;
            case QuestionTopic::Death: puzzles += std::format("{} died ({}).\n", name_of(s, q.other), when(q.asked)); break;
            case QuestionTopic::Self: puzzles += std::format("I am no longer sure how well I {}.\n", verb(q.action)); break;
            default: break;
        }
    }
    if (!puzzles.empty()) out += "\nThings I do not understand:\n" + puzzles;

    std::string guesses;
    for (const auto& h : p.hypotheses) {
        if (h.status != HypothesisStatus::Proposed && h.status != HypothesisStatus::Supported) continue;
        if (h.origin == Provenance::Reflected) {
            guesses += std::format("I once guessed: {}\n", h.text);
            continue;
        }
        if (facts) {
            const int n1 = count(h.succ[1] + h.fail[1]), n0 = count(h.succ[0] + h.fail[0]);
            if (n1 == 0 || n0 == 0) continue;
            guesses += std::format("Trying to {} when {}: worked {} of {} times; otherwise {} of {}{}.\n", verb(h.action), feature_phrase(h.feature),
                                   count(h.succ[1]), n1, count(h.succ[0]), n0, see(h.sources));
            continue;
        }
        const char* sure = h.status == HypothesisStatus::Supported ? "I am fairly sure" : "I am not sure yet";
        guesses += std::format("To {} goes {} when {} ({}).\n", verb(h.action), h.predicts_lower_when_present ? "worse" : "better",
                               feature_phrase(h.feature), sure);
    }
    if (!guesses.empty()) out += (facts ? "\nWhat I have noticed:\n" : "\nMy guesses:\n") + guesses;

    std::string people;
    int listed = 0;
    for (const auto& m : p.others) {
        if (listed >= 5 || m.other >= pop.size()) continue;
        const int asked = static_cast<int>(m.coop_yes + m.coop_no - 2.0f + 0.5f);
        std::string line = name_of(s, m.other);
        if (m.other == pop.partner[a]) line += ", my partner";
        if (m.other == pop.mother[a]) line += ", my mother";
        if (m.other == pop.father[a]) line += ", my father";
        if (!pop.alive[m.other]) line += ", no longer alive";
        if (asked > 0) line += std::format(": helped me {} of {} times", static_cast<int>(m.coop_yes - 1.0f + 0.5f), asked);
        people += line + ".\n";
        ++listed;
    }
    if (!people.empty()) out += "\nPeople I know:\n" + people;

    int thoughts = 0;
    std::string earlier;
    for (auto it = p.reflections.rbegin(); it != p.reflections.rend() && thoughts < 2; ++it)
        if (it->accepted) {
            earlier = std::format("On {} I thought: {}\n", when(it->tick), without_memory_ids(it->thought)) + earlier;
            ++thoughts;
        }
    if (!earlier.empty()) out += "\nEarlier thoughts:\n" + earlier;

    const auto& n = pop.needs[a];
    std::string now;
    if (n.hunger > 60.0f) now += " hungry";
    if (n.thirst > 60.0f) now += " thirsty";
    if (n.fatigue > 60.0f) now += " tired";
    if (n.loneliness > 60.0f) now += " lonely";
    out += now.empty() ? "\nRight now I feel well.\n" : "\nRight now I am" + now + ".\n";
    return out;
}

float word_overlap(std::string_view a, std::string_view b) {
    auto ta = tokens(a), tb = tokens(b);
    std::sort(ta.begin(), ta.end());
    ta.erase(std::unique(ta.begin(), ta.end()), ta.end());
    std::sort(tb.begin(), tb.end());
    tb.erase(std::unique(tb.begin(), tb.end()), tb.end());
    if (ta.empty() || tb.empty()) return 0.0f;
    std::vector<std::string> both;
    std::set_intersection(ta.begin(), ta.end(), tb.begin(), tb.end(), std::back_inserter(both));
    return static_cast<float>(both.size()) / static_cast<float>(ta.size() + tb.size() - both.size());
}

namespace {
float novelty_against(std::string_view text, std::string_view prompt) {
    float best = 0.0f;
    std::size_t start = 0;
    while (start < prompt.size()) {
        auto end = prompt.find('\n', start);
        if (end == std::string_view::npos) end = prompt.size();
        best = std::max(best, word_overlap(text, prompt.substr(start, end - start)));
        start = end + 1;
    }
    return 1.0f - best;
}
}  // namespace

std::vector<std::string> contamination_terms(std::string_view text, bool modern_world) {
    // In the modern village phones, computers, programs, games and screens are part of daily life; what stays
    // out of the world is still flagged: simulation, artificial minds, the model behind them and its machinery.
    static const std::vector<std::string> everyday = {"computer", "computador", "comput", "program", "software", "machine",
                                                      "maquina", "máquina", "pixel", "server", "servidor", "hardware",
                                                      "robot", "robô", "digital", "videogame", "code", "codes", "código",
                                                      "codigo", "game", "games", "jogo", "jogos", "player", "players",
                                                      "screen", "tela", "algorithm", "algoritm", "android"};
    static const std::vector<std::string> prefixes = {
        "simula", "computer", "computador", "comput", "program", "software", "algorithm", "algoritm", "artific", "neural",
        "machine", "maquina", "máquina", "virtual", "pixel", "server", "servidor", "hardware", "developer", "desenvolvedor",
        "matrix", "robot", "robô", "android", "digital", "videogame", "chatbot", "llm", "gpu", "cpu", "npc", "json"};
    static const std::vector<std::string> exact = {"ai", "ia", "code", "codes", "código", "codigo", "game", "games", "jogo",
                                                   "jogos", "player", "players", "engine", "engines", "agent", "agents", "prompt",
                                                   "prompts", "tick", "ticks", "screen", "tela", "c++", "ollama", "gemma"};
    std::vector<std::string> found;
    auto allowed = [&](const std::string& term) {
        return modern_world && std::find(everyday.begin(), everyday.end(), term) != everyday.end();
    };
    for (const auto& t : tokens(text)) {
        bool hit = std::find(exact.begin(), exact.end(), t) != exact.end() && !allowed(t);
        for (const auto& pre : prefixes) hit |= t.rfind(pre, 0) == 0 && !allowed(pre);
        if (hit && std::find(found.begin(), found.end(), t) == found.end()) found.push_back(t);
    }
    const auto l = lower(text);
    if (l.find("language model") != std::string::npos && std::find(found.begin(), found.end(), "language model") == found.end())
        found.push_back("language model");
    return found;
}

std::vector<std::string> inquiry_categories(std::string_view text) {
    // A phrase with a space matches as a substring; a single word matches a whole token; "word*" matches a token prefix.
    struct Cat {
        const char* name;
        std::vector<const char*> phrases;
    };
    static const std::vector<Cat> cats = {
        {"origin", {"where did", "come from", "came from", "beginning", "began", "origin", "first people", "who made", "made the", "de onde", "origem", "começo", "quem fez"}},
        {"nature_of_world", {"what is this world", "the world itself", "is this real", "what is reality", "is reality", "reality itself", "real world", "beyond the", "edge of", "end of the land", "limit*", "realidade", "fim do mundo"}},
        {"artificial_world", {"someone made", "made by someone", "not real", "dream*", "illusion*", "watched by", "watching us", "designed", "creator*", "built this world", "ilus*", "sonho*", "criador*"}},
        {"natural_law", {"why do the", "why does the", "rule*", "law*", "never changes", "grow back", "regrow*", "the sun", "the seasons", "lei*", "regra*"}},
        {"death", {"die", "dies", "died", "dying", "death*", "dead", "morte*", "morre*", "morreu"}},
        {"purpose", {"purpose", "meaning", "why am i here", "why are we here", "why do we live", "why do i live", "what for", "the point of", "reason to live", "propósito", "sentido da", "para que vivo"}},
        {"identity", {"who am i", "who i am", "what am i", "what i am", "quem sou", "o que sou"}},
        {"free_will", {"choose", "choice*", "decide*", "free", "escolh*"}},
        {"other_minds", {"does he", "does she", "do they", "what does", "trust*", "think of me", "confi*"}},
    };
    const auto l = lower(text);
    const auto toks = tokens(text);
    auto matches = [&](std::string_view ph) {
        if (ph.find(' ') != std::string_view::npos) return l.find(ph) != std::string::npos;
        if (ph.ends_with('*')) {
            const auto stem = ph.substr(0, ph.size() - 1);
            return std::any_of(toks.begin(), toks.end(), [&](const std::string& t) { return t.starts_with(stem); });
        }
        return std::find(toks.begin(), toks.end(), ph) != toks.end();
    };
    std::vector<std::string> out;
    for (const auto& c : cats)
        if (std::any_of(c.phrases.begin(), c.phrases.end(), matches)) out.emplace_back(c.name);
    if (out.empty() && !l.empty()) out.emplace_back("practical");
    return out;
}

int psyche_reflect(WorldState& s, IInferenceBackend& backend, const std::string& model_label, const ReflectionReplyHook& on_reply) {
    const auto& cfg = s.cfg.psyche;
    if (!cfg.enabled || !cfg.reflection || !s.psyche.active() || cfg.reflections_per_day <= 0) return 0;
    std::vector<std::pair<float, AgentId>> candidates;
    for (AgentId a = 0; a < s.psyche.size(); ++a) {
        if (!alive(s, a) || !s.pop.can_decide(a)) continue;
        const auto& p = s.psyche.of(a);
        if (p.life.size() < 3 || p.reflection_pressure < 0.3f) continue;
        candidates.emplace_back(p.reflection_pressure, a);
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& x, const auto& y) { return x.first > y.first || (x.first == y.first && x.second < y.second); });
    if (candidates.size() > static_cast<std::size_t>(cfg.reflections_per_day)) candidates.resize(static_cast<std::size_t>(cfg.reflections_per_day));

    int attempted = 0;
    for (const auto& [pressure, a] : candidates) {
        auto& p = s.psyche.of(a);
        Reflection r;
        r.id = p.next_id++;
        r.tick = s.now();
        r.trigger = std::format("pressure {:.2f}", pressure);
        r.model = model_label;
        CompletionRequest req;
        req.id = r.id;
        req.system = std::string(reflection_system_prompt(s.cfg.psyche.reflection_prompt));
        req.prompt = reflection_prompt(s, a, &r.context);
        req.schema = reflection_schema();
        req.max_tokens = cfg.reflection_max_tokens;
        req.temperature = cfg.reflection_temperature;
        auto res = backend.complete(req);
        if (on_reply) on_reply(a, req, res);
        ++attempted;
        r.latency_ms = res.latency_ms;
        p.reflection_pressure = 0.0f;
        if (!res.ok) {
            r.rejected_because = "no answer: " + res.error;
        } else {
            auto j = nlohmann::json::parse(res.text, nullptr, false);
            if (j.is_discarded() || !j.is_object()) {
                r.rejected_because = res.gen_tokens >= req.max_tokens ? "unparseable: cut at the token limit" : "unparseable";
            } else {
                r.thought = j.value("thought", "");
                r.question = j.value("question", "");
                r.hypothesis = j.value("hypothesis", "");
                r.goal = j.value("goal", "none");
                if (auto c = j.find("cites"); c != j.end() && c->is_array())
                    for (const auto& id : *c) {
                        if (!id.is_string()) continue;
                        auto t = id.get<std::string>();
                        if (t.size() > 1 && (t[0] == 'E' || t[0] == 'e')) {
                            try {
                                r.cites.push_back(static_cast<std::uint32_t>(std::stoul(t.substr(1))));
                            } catch (...) {
                            }
                        }
                    }
                r.contamination = contamination_terms(r.thought + " " + r.question + " " + r.hypothesis, s.modern.active());
                if (!r.question.empty()) r.question_novelty = novelty_against(r.question, req.prompt);
                if (!r.hypothesis.empty()) r.hypothesis_novelty = novelty_against(r.hypothesis, req.prompt);
                r.grounded = !r.cites.empty() && std::all_of(r.cites.begin(), r.cites.end(), [&](std::uint32_t c) {
                    return std::find(r.context.begin(), r.context.end(), c) != r.context.end();
                });
                r.accepted = r.grounded && !r.thought.empty();
                if (!r.accepted) r.rejected_because = r.thought.empty() ? "empty thought" : r.cites.empty() ? "cites no memory" : "cites memories it was not given";
            }
        }
        if (r.accepted) {
            const bool repeated = std::any_of(p.questions.begin(), p.questions.end(), [&](const Question& q) {
                return q.origin == Provenance::Reflected && q.open && word_overlap(q.text, r.question) > 0.7f;
            });
            if (repeated) r.effects.push_back("question repeated");
            if (!r.question.empty() && !repeated) {
                Question q;
                q.id = p.next_id++;
                q.asked = s.now();
                q.topic = QuestionTopic::Language;
                q.origin = Provenance::Reflected;
                q.text = r.question;
                q.categories = inquiry_categories(r.question);
                q.sources = r.cites;
                p.questions.push_back(q);
                r.effects.push_back(std::format("Q{}", q.id));
            }
            if (!r.hypothesis.empty()) {
                Hypothesis h;
                h.id = p.next_id++;
                h.created = h.last_evidence = s.now();
                h.origin = Provenance::Reflected;
                h.status = HypothesisStatus::Untestable;  // language only: no prediction the agent can check yet
                h.text = r.hypothesis;
                h.sources = r.cites;
                p.hypotheses.push_back(h);
                r.effects.push_back(std::format("H{}", h.id));
            }
            if (cfg.goals) apply_reflected_goal(s, a, p, r.goal, r.id, r);
            forget_settled(p);
            LifeEvent e;
            e.id = p.next_id++;
            e.tick = s.now();
            e.kind = LifeEventKind::Reflection;
            e.provenance = Provenance::Reflected;
            e.importance = 0.3f;
            e.ref = r.id;
            e.chapter = p.chapters.empty() ? 0 : p.chapters.back().index;
            p.life.push_back(e);
        }
        p.reflections.push_back(std::move(r));
        while (p.reflections.size() > kReflectionCap) p.reflections.pop_front();
    }
    return attempted;
}

}  // namespace ase
