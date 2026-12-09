#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "brain/policy.hpp"
#include "cognition/observation.hpp"
#include "simulation/demography.hpp"
#include "simulation/simulation.hpp"

namespace ase {

namespace {

std::string bar(float v) {
    int n = std::clamp(static_cast<int>(v / 10.0f + 0.5f), 0, 10);
    return std::string(static_cast<std::size_t>(n), '#') + std::string(static_cast<std::size_t>(10 - n), '.');
}

std::string inv_text(const Inventory& inv) {
    std::string s;
    for (std::size_t r = 0; r < kResourceCount; ++r)
        if (inv[r]) s += std::format("{}{} {}", s.empty() ? "" : ", ", resource_name(static_cast<Resource>(r)), inv[r]);
    return s.empty() ? "nothing" : s;
}

std::string who(const Population& p, AgentId a) {
    return a < p.size() ? std::format("{} (#{})", p.names[a], a) : "-";
}

void explain_last_choice(const BrainSystem& brain, AgentId a, view::BrainRecord& out) {
    const auto& x = brain.pending(a).x;
    const auto chosen = std::find_if(x.begin() + kStateFeatures, x.begin() + kStateFeatures + kActionCount, [](float v) { return v != 0.0f; });
    if (chosen == x.begin() + kStateFeatures + kActionCount) return;
    out.last_action = std::string(action_name(static_cast<ActionType>(chosen - (x.begin() + kStateFeatures))));
    const auto net = brain.layers(a);
    const std::size_t head = brain.head(x);
    std::vector<float> act(net.hidden);
    brain.hidden_activations(a, x, act);
    out.heads = net.heads;
    out.inputs = kBrainInputs;
    out.out_bias = net.b2[head];
    out.last_value = brain.forward(a, x);
    out.input_weights.resize(net.hidden * kBrainInputs);
    for (std::size_t h = 0; h < net.hidden; ++h) {
        float sq = 0;
        for (std::size_t i = 0; i < kBrainInputs; ++i) {
            const float w = net.w1[i * net.hidden + h];
            out.input_weights[h * kBrainInputs + i] = w;
            sq += w * w;
        }
        out.neurons.push_back({act[h], net.w2[head * net.hidden + h], net.b1[h], std::sqrt(sq)});
    }
}

}  // namespace

std::string Simulation::inspect_mind(AgentId a) const {
    const auto d = agent_detail(a);
    std::string out = std::format("#{} {} - genome (inherited, never learned):", d.id, d.name);
    for (const auto& g : d.genome) out += std::format(" {} {:.3f}", g.name, g.value);
    out += "\ntrait               temperament  now\n";
    for (std::size_t i = 0; i < d.personality.size(); ++i)
        out += std::format("  {:<18} {:>5.0f}  {:>5.0f}\n", d.personality[i].name, d.temperament[i].value, d.personality[i].value);
    out += "drive          weight  set point  received\n";
    for (const auto& m : d.motives) out += std::format("  {:<12} {:>6.3f}  {:>9.3f}  {:>8.3f}\n", m.drive, m.weight, m.set_point, m.received);
    if (!d.motive_history.empty()) {
        const auto& first = d.motive_history.front();
        const auto& last = d.motive_history.back();
        out += std::format("weights day {} -> day {}:", first.day, last.day);
        for (std::size_t i = 0; i < d.motives.size(); ++i) out += std::format(" {} {:+.3f}", d.motives[i].drive, last.weights[i] - first.weights[i]);
        out += "\n";
    }
    if (!d.brain.active) return out + "network: none (brain.enabled is false)\n";
    out += std::format("network: {} params, {} updates, {} choices, |w| {:.3f}, drift from birth {:.4f}, |TD| {:.3f}, reward/transition {:.3f}\n",
                       d.brain.params, d.brain.updates, d.brain.decisions, d.brain.norm, d.brain.drift, d.brain.td_error, d.brain.reward);
    for (const auto& h : d.brain_history)
        out += std::format("  day {:>4}: drift {:.4f}  |TD| {:.3f}  reward {:+.3f}  updates {}\n", h.day, h.drift, h.td_error, h.reward, h.updates);
    return out;
}

std::string Simulation::inspect_prompt(AgentId a) const {
    const auto& s = state_;
    if (a >= s.pop.size()) return std::format("no agent #{}\n", a);
    ObservationLimits lim;
    lim.memory_items = s.cfg.cognition.memory_items;
    Trigger t = s.pop.pending_trigger[a] == Trigger::None ? Trigger::Idle : s.pop.pending_trigger[a];
    auto obs = observe(s, a, t, lim);
    std::string o = std::format("--- system ---\n{}\n--- user ---\n{}\n--- allowed ---\n", system_prompt(s.cfg.cognition.prompt_format_line), render_prompt(obs));
    for (auto act : affordances(obs)) o += std::format("{} ", action_name(act));
    return o + "\n";
}

std::string Simulation::inspect_agent(AgentId a) const {
    const auto& s = state_;
    const auto& p = s.pop;
    if (a >= p.size()) return std::format("no agent #{}\n", a);
    std::string o;
    o += std::format("== {} | age {:.0f} | {} | health {:.0f} | at ({},{})\n", who(p, a), p.age_years[a],
                     p.alive[a] ? "alive" : (p.left_at[a] != kNever ? "moved away at " : "dead since ") + format_tick(p.died_at[a]), p.health[a],
                     p.pos[a].x, p.pos[a].y);
    o += "Personality:";
    for (std::size_t i = 0; i < kTraitCount; ++i) o += std::format(" {}={}", trait_name(static_cast<Trait>(i)), p.personality[a].v[i]);
    const auto& n = p.needs[a];
    o += std::format("\nNeeds   hunger {} {:3.0f} | thirst {} {:3.0f} | fatigue {} {:3.0f}\n", bar(n.hunger), n.hunger, bar(n.thirst),
                     n.thirst, bar(n.fatigue), n.fatigue);
    o += std::format("        lonely {} {:3.0f} | unsafe {} {:3.0f}\n", bar(n.loneliness), n.loneliness, bar(n.safety), n.safety);
    const auto& e = p.emotions[a];
    o += std::format("State   happiness {:.2f} stress {:.2f} fear {:.2f} anger {:.2f} frustration {:.2f} satisfaction {:.2f}\n",
                     e.happiness, e.stress, e.fear, e.anger, e.frustration, e.satisfaction);
    o += "Inventory: " + inv_text(p.inventory[a]) + "\n";
    o += std::format("Home: {}\n", p.home[a] == kNoBuilding ? "none" : std::format("house #{} at ({},{})", p.home[a],
                     s.world.building(p.home[a])->pos.x, s.world.building(p.home[a])->pos.y));
    const auto& sk = p.skills[a];
    o += std::format("Skills  food {:.2f} water {:.2f} wood {:.2f} stone {:.2f} building {:.2f} social {:.2f}\n",
                     sk.gather[0], sk.gather[1], sk.gather[2], sk.gather[3], sk.building, sk.social);
    std::string groups;
    for (GroupId g : s.groups.groups_of(a)) groups += std::format("{}G{} {}", groups.empty() ? "" : ", ", g, s.groups.get(g)->name);
    o += "Groups: " + (groups.empty() ? std::string("none") : groups) + "\n";
    const auto& st = p.action[a];
    o += std::format("Doing: {}{}{}\n", action_name(st.type), p.awaiting[a] ? " (deciding...)" : "",
                     st.phase == ActionPhase::Approach ? std::format(" -> walking to ({},{})", st.dest.x, st.dest.y) : "");
    o += std::format("Commons balance (deposited - taken): {}\n", s.commons_balance[a]);
    if (s.modern.active()) o += "Modern: " + modern_agent_text(s, a) + "\n";
    o += "Recent decisions:\n";
    for (const auto& t : p.traces[a])
        o += std::format("  [{}] {:<8} {}\n      reason: {}\n      outcome: {}\n", format_tick(t.tick), to_string(t.source), t.action,
                         t.reason.empty() ? "-" : t.reason, t.outcome.empty() ? "(in progress)" : t.outcome);
    return o;
}

view::AgentDetail Simulation::agent_detail(AgentId a) const {
    const auto& s = state_;
    const auto& p = s.pop;
    if (a >= p.size()) throw std::out_of_range(std::format("no agent #{}", a));
    view::AgentDetail d;
    d.id = a;
    d.name = p.names[a];
    d.age = static_cast<int>(p.age_years[a]);
    d.female = p.sex[a] == Sex::Female;
    d.stage = to_string(p.stage(a));
    d.alive = p.alive[a] != 0;
    d.left = p.left_at[a] != kNever;
    d.died_at = p.died_at[a];
    if (p.pregnant_since[a] != kNever) {
        const double term = kPregnancyYears * s.cfg.life.days_per_year * kTicksPerDay;
        d.pregnancy = static_cast<float>(std::clamp((s.now() - p.pregnant_since[a]) / std::max(term, 1.0), 0.0, 1.0));
    }
    auto kin = [&](AgentId k, const char* relation) {
        d.family.push_back({k, p.names[k], relation, static_cast<int>(p.age_years[k]), p.alive[k] != 0});
    };
    if (p.partner[a] != kNoAgent) kin(p.partner[a], "partner");
    if (p.mother[a] != kNoAgent) kin(p.mother[a], "mother");
    if (p.father[a] != kNoAgent) kin(p.father[a], "father");
    for (AgentId k = 0; k < p.size(); ++k) {
        if (k == a) continue;
        if (p.mother[k] == a || p.father[k] == a) kin(k, "child");
        else if (close_family(p, a, k) && p.mother[a] != k && p.father[a] != k) kin(k, "sibling");
    }
    for (std::size_t i = 0; i < kTraitCount; ++i)
        d.personality.push_back({trait_name(static_cast<Trait>(i)), static_cast<float>(p.personality[a].v[i])});
    const auto& gen = p.genome[a];
    for (std::size_t i = 0; i < kTraitCount; ++i)
        d.temperament.push_back({trait_name(static_cast<Trait>(i)), static_cast<float>(gen.temperament.v[i])});
    d.genome = {{"plasticity", gen.plasticity}, {"learning_rate", gen.learning_rate}, {"exploration", gen.exploration},
                {"reward_sensitivity", gen.reward_sensitivity}};
    const auto& mv = p.motives[a];
    for (std::size_t i = 0; i < kDriveCount; ++i)
        d.motives.push_back({std::string(drive_name(static_cast<Drive>(i))), mv.weight[i], mv.set_point[i], mv.received[i]});
    for (const auto& h : p.motive_history[a]) {
        view::MotiveSnapshot ms;
        ms.day = h.day;
        for (auto w : h.weight) ms.weights.push_back(static_cast<float>(w) / 200.0f);
        d.motive_history.push_back(std::move(ms));
    }
    if (a < s.brain.size()) {
        const auto& st = s.brain.stats(a);
        d.brain = {true, s.brain.params_per_agent(), st.updates, st.decisions, s.brain.norm(a),
                   s.brain.drift(a, brain_seed(s.cfg.simulation.seed, a), s.cfg.brain.init_scale), st.td_ema, st.reward_ema};
        for (const auto& h : s.brain.history()[a]) d.brain_history.push_back({h.day, h.norm, h.drift, h.td_ema, h.reward_ema, h.updates});
        explain_last_choice(s.brain, a, d.brain);
    }
    const auto& e = p.emotions[a];
    d.emotions = {{"happiness", e.happiness}, {"stress", e.stress}, {"fear", e.fear},
                  {"anger", e.anger}, {"frustration", e.frustration}, {"satisfaction", e.satisfaction}};
    const auto& sk = p.skills[a];
    for (std::size_t r = 0; r < kResourceCount; ++r) d.skills.push_back({std::string(resource_name(static_cast<Resource>(r))), sk.gather[r]});
    d.skills.push_back({"building", sk.building});
    d.skills.push_back({"social", sk.social});
    for (std::size_t r = 0; r < kResourceCount; ++r)
        if (p.inventory[a][r]) d.inventory.push_back({std::string(resource_name(static_cast<Resource>(r))), p.inventory[a][r]});
    d.carry_capacity = kCarryCap;
    if (p.home[a] != kNoBuilding) {
        d.home = static_cast<std::int32_t>(p.home[a]);
        if (const auto* b = s.world.building(p.home[a])) d.home_x = b->pos.x, d.home_y = b->pos.y;
    }
    for (GroupId g : s.groups.groups_of(a)) d.groups.push_back({g, s.groups.get(g)->name});
    const auto& st = p.action[a];
    d.action = action_name(st.type);
    d.deciding = p.awaiting[a] != 0;
    d.approaching = st.phase == ActionPhase::Approach;
    d.dest_x = st.dest.x;
    d.dest_y = st.dest.y;
    d.commons_balance = s.commons_balance[a];

    for (const auto& t : p.traces[a]) {
        view::DecisionRecord r{t.tick, to_string(t.source), t.action, -1, false, 0, 0, {}, 0, t.reason, t.outcome};
        if (const auto j = nlohmann::json::parse(t.action, nullptr, false); j.is_object()) {
            r.action = j.value("action", t.action);
            r.target = j.value("target", -1);
            r.resource = j.value("resource", "");
            r.amount = j.value("amount", 0);
            if (const auto pl = j.find("place"); pl != j.end() && pl->is_array() && pl->size() == 2) {
                r.has_place = true;
                r.x = (*pl)[0].get<std::int16_t>();
                r.y = (*pl)[1].get<std::int16_t>();
            }
        }
        d.decisions.push_back(std::move(r));
    }

    const auto& m = s.memory.of(a);
    for (const auto& it : m.episodic)
        d.memories.push_back({it.tick, to_string(it.kind), it.other == kNoAgent ? -1 : static_cast<std::int32_t>(it.other),
                              it.resource == Resource::Count ? "" : std::string(resource_name(it.resource)), it.amount, it.where.x,
                              it.where.y, it.count, memory_score(it, s.now()), it.valence});
    std::sort(d.memories.begin(), d.memories.end(), [](const auto& x, const auto& y) { return x.tick > y.tick; });
    static constexpr const char* kPlaces[] = {"resource", "home", "storehouse", "well", "plaza", "house"};
    for (const auto& pl : m.places)
        d.places.push_back({kPlaces[static_cast<std::size_t>(pl.kind)], pl.resource == Resource::Count ? "" : std::string(resource_name(pl.resource)),
                            pl.pos.x, pl.pos.y, pl.last_amount, pl.last_seen, pl.confidence,
                            pl.source == kNoAgent ? -1 : static_cast<std::int32_t>(pl.source)});
    for (std::size_t i = 0; i < kActionCount; ++i)
        if (const auto& v = m.strategy[i]; v.tries)
            d.strategy.push_back({std::string(action_name(static_cast<ActionType>(i))), v.tries, v.successes, v.value});

    auto rels = s.social.of(a);
    std::sort(rels.begin(), rels.end(), [](const Relationship& x, const Relationship& y) { return x.familiarity + x.affinity > y.familiarity + y.affinity; });
    for (const auto& r : rels)
        d.ties.push_back({static_cast<std::int32_t>(r.other), r.other < p.size() ? p.names[r.other] : std::string(), r.familiarity, r.trust,
                          r.affinity, r.interactions, r.cooperations, r.conflicts, r.last});

    ObservationLimits lim;
    lim.memory_items = s.cfg.cognition.memory_items;
    const Trigger t = p.pending_trigger[a] == Trigger::None ? Trigger::Idle : p.pending_trigger[a];
    const auto obs = observe(s, a, t, lim);
    d.prompt_system = system_prompt(s.cfg.cognition.prompt_format_line);
    d.prompt_user = render_prompt(obs);
    for (auto act : affordances(obs)) d.allowed_actions.emplace_back(action_name(act));

    std::map<AgentId, int> gen_memo;
    const auto gen_of = [&](auto&& self, AgentId x) -> int {
        if (const auto it = gen_memo.find(x); it != gen_memo.end()) return it->second;
        int g = 0;
        for (AgentId parent : {p.mother[x], p.father[x]})
            if (parent != kNoAgent && parent < x) g = std::max(g, self(self, parent) + 1);
        return gen_memo[x] = g;
    };
    d.generation = gen_of(gen_of, a);
    d.x = p.pos[a].x;
    d.y = p.pos[a].y;
    for (auto it = p.path[a].rbegin(); it != p.path[a].rend(); ++it) d.path.push_back({it->x, it->y});
    const auto& tally = obs_.decisions;
    if (a < tally.by_source.size()) {
        const auto& n = tally.by_source[a];
        d.decided_utility = n[static_cast<std::size_t>(DecisionSource::Utility)];
        d.decided_llm = n[static_cast<std::size_t>(DecisionSource::Llm)];
        d.decided_fallback = n[static_cast<std::size_t>(DecisionSource::Fallback)];
        d.decided_replay = n[static_cast<std::size_t>(DecisionSource::Replay)];
        d.decided_neural = n[static_cast<std::size_t>(DecisionSource::Neural)];
        d.decided_invalid = tally.invalid[a];
    }
    if (a < tally.llm.size() && tally.llm[a].calls) {
        const auto& u = tally.llm[a];
        d.llm_calls = u.calls;
        d.llm_prompt_tokens = u.prompt_tokens;
        d.llm_gen_tokens = u.gen_tokens;
        d.llm_latency_mean_ms = u.latency_ms / u.calls;
        d.llm_latency_max_ms = u.max_latency_ms;
        d.llm_queue_mean_ms = u.queue_ms / u.calls;
    }
    view::TimelineQuery life;
    life.agent = static_cast<std::int32_t>(a);
    life.limit = 400;
    life.fold_repeats = true;
    auto page = timeline(life);
    d.life = std::move(page.items);
    d.life_truncated = page.evicted || page.more;
    modern_citizen(s, a, d.citizen);
    return d;
}

std::string Simulation::inspect_memory(AgentId a) const {
    const auto& s = state_;
    if (a >= s.pop.size()) return std::format("no agent #{}\n", a);
    const auto& m = s.memory.of(a);
    std::string o = std::format("== memory of {}: {} episodes, {} places\n", who(s.pop, a), m.episodic.size(), m.places.size());
    std::vector<const MemoryItem*> items;
    for (const auto& e : m.episodic) items.push_back(&e);
    std::sort(items.begin(), items.end(), [](const MemoryItem* x, const MemoryItem* y) { return x->tick > y->tick; });
    o += "Episodic (newest first, score = importance/recency/repeats):\n";
    auto name_of = [&](AgentId id) { return who(s.pop, id); };
    for (const auto* e : items) o += std::format("  {:.2f}  {}\n", memory_score(*e, s.now()), describe_memory(*e, name_of));
    o += "Known places:\n";
    for (const auto& p : m.places) {
        const char* kind = p.kind == PlaceKind::Resource ? "resource" : p.kind == PlaceKind::Home ? "home"
                         : p.kind == PlaceKind::Storehouse ? "storehouse" : p.kind == PlaceKind::Well ? "well" : "plaza";
        o += std::format("  ({:>3},{:>3}) {:<10} {:<6} ~{:<3} seen {} conf {:.2f} {}\n", p.pos.x, p.pos.y, kind,
                         p.resource == Resource::Count ? "" : resource_name(p.resource), p.last_amount, format_tick(p.last_seen),
                         p.confidence, p.source == kNoAgent ? "(own)" : std::format("(told by #{})", p.source));
    }
    o += "Strategy values (learned from outcomes):\n";
    for (std::size_t i = 0; i < kActionCount; ++i) {
        const auto& v = m.strategy[i];
        if (v.tries) o += std::format("  {:<14} {:>3}/{:<3} value {:+.2f}\n", action_name(static_cast<ActionType>(i)), v.successes, v.tries, v.value);
    }
    return o;
}

std::string Simulation::inspect_relationships(AgentId a) const {
    const auto& s = state_;
    if (a >= s.pop.size()) return std::format("no agent #{}\n", a);
    auto rels = s.social.of(a);
    std::sort(rels.begin(), rels.end(), [](const Relationship& x, const Relationship& y) { return x.familiarity + x.affinity > y.familiarity + y.affinity; });
    std::string o = std::format("== relationships of {} ({}):\n", who(s.pop, a), rels.size());
    o += "  other                     famil  trust  affin  inter  coop  confl  last\n";
    for (const auto& r : rels)
        o += std::format("  {:<25} {:5.2f} {:+5.2f} {:+5.2f} {:>6} {:>5} {:>6}  {}\n", who(s.pop, r.other), r.familiarity, r.trust,
                         r.affinity, r.interactions, r.cooperations, r.conflicts, format_tick(r.last));
    return o;
}

std::string Simulation::inspect_inventory(AgentId a) const {
    const auto& s = state_;
    if (a >= s.pop.size()) return std::format("no agent #{}\n", a);
    return std::format("{} carries: {} (capacity {})\n", who(s.pop, a), inv_text(s.pop.inventory[a]), kCarryCap);
}

std::string Simulation::inspect_group(GroupId g) const {
    const auto& s = state_;
    const Group* grp = s.groups.get(g);
    if (!grp) return std::format("no group G{}\n", g);
    std::string o = std::format("== G{} {} | purpose {} | founded {} by {} | {} | joins {}\n", g, grp->name, purpose_name(grp->purpose),
                                format_tick(grp->formed), who(s.pop, grp->founder), grp->active ? "active" : "dissolved", grp->total_joins);
    for (AgentId m : grp->members) {
        float trust_in = 0;
        int n = 0;
        for (AgentId o2 : grp->members)
            if (o2 != m)
                if (const auto* r = s.social.find(o2, m)) { trust_in += r->trust; ++n; }
        o += std::format("  {:<25} trust from members {:+.2f}\n", who(s.pop, m), n ? trust_in / static_cast<float>(n) : 0.0f);
    }
    return o;
}

std::string Simulation::events_text(std::size_t n) const {
    const auto& s = state_;
    std::string o;
    std::size_t start = recent_.size() > n ? recent_.size() - n : 0;
    for (std::size_t i = start; i < recent_.size(); ++i) {
        const auto& e = recent_[i];
        if (e.kind == EventKind::ActionCompleted || e.kind == EventKind::ActionStarted) continue;
        o += std::format("[{}] {:<16} {}{}{}\n", format_tick(e.tick), to_string(e.kind), who(s.pop, e.a),
                         e.b != kNoAgent ? " -> " + who(s.pop, e.b) : "", e.note.empty() ? "" : "  \"" + e.note + "\"");
    }
    return o.empty() ? "no notable events yet\n" : o;
}

std::string Simulation::timeline_text() const {
    std::string o;
    for (const auto& [t, what] : timeline_) o += std::format("[{}] {}\n", format_tick(t), what);
    return o.empty() ? "no milestones yet (groups, houses, deaths)\n" : o;
}

std::string Simulation::population_text() const {
    const auto& s = state_;
    const auto& p = s.pop;
    std::size_t alive = p.alive_count(), homeless = 0;
    double hunger = 0, thirst = 0, health = 0, happy = 0;
    std::map<std::string, int> doing;
    for (AgentId a = 0; a < p.size(); ++a) {
        if (!p.alive[a]) continue;
        homeless += p.home[a] == kNoBuilding;
        hunger += p.needs[a].hunger;
        thirst += p.needs[a].thirst;
        health += p.health[a];
        happy += p.emotions[a].happiness;
        ++doing[std::string(action_name(p.action[a].type))];
    }
    double k = alive ? 1.0 / static_cast<double>(alive) : 0;
    std::string o = std::format("alive {}/{} | deaths {} | homeless {}\nmean hunger {:.0f} thirst {:.0f} health {:.0f} happiness {:.2f}\ndoing:",
                                alive, p.size(), s.counters.deaths, homeless, hunger * k, thirst * k, health * k, happy * k);
    for (const auto& [name, c] : doing) o += std::format(" {}={}", name, c);
    return o + "\n";
}

std::string Simulation::economy_text() const {
    const auto& c = state_.counters;
    std::string o = conservation_report();
    o += std::format("trades: proposed {} accepted {} rejected {} expired {} | gifts {} | help asked {} given {} refused {}\n",
                     c.trades_proposed, c.trades_accepted, c.trades_rejected, c.trades_expired, c.gifts, c.help_requested,
                     c.help_given, c.help_refused);
    std::vector<std::pair<std::int32_t, AgentId>> bal;
    for (AgentId a = 0; a < state_.commons_balance.size(); ++a) bal.emplace_back(state_.commons_balance[a], a);
    std::sort(bal.begin(), bal.end());
    if (!bal.empty())
        o += std::format("commons: biggest net taker {} ({}), biggest contributor {} ({})\n", who(state_.pop, bal.front().second),
                         bal.front().first, who(state_.pop, bal.back().second), bal.back().first);
    o += modern_text(state_);
    return o;
}

std::string Simulation::world_text() const {
    const auto& s = state_;
    std::map<std::string, int> terrain;
    for (const auto& t : s.world.tiles()) ++terrain[to_string(t.terrain)];
    std::string o = std::format("world {}x{} '{}' | {} | {:.1f}C {}\nterrain:", s.world.width(), s.world.height(), s.cfg.world.scenario,
                                format_tick(s.now()), s.world.clock.temperature_c(), s.world.clock.is_night() ? "night" : "day");
    for (const auto& [k, v] : terrain) o += std::format(" {}={}", k, v);
    std::map<std::string, int> kinds;
    for (const auto& b : s.world.buildings()) ++kinds[to_string(b.kind)];
    o += "\nbuildings:";
    for (const auto& [k, v] : kinds) o += std::format(" {}={}", k, v);
    return o + "\n";
}

std::string Simulation::stats_text() const {
    Stats st = stats();
    const auto& c = state_.counters;
    std::string o;
    o += std::format("ARTIFICIAL SOCIETY ENGINE  v{}\n", ASE_VERSION);
    o += std::format("Day {} {:02}:{:02} (tick {}) | population {}/{} | cognition: {}\n", st.day, st.hour, st.minute, st.tick, st.alive,
                     st.total, st.cognition);
    o += std::format("WORLD     houses {} | groups {} | food land/stored/carried {}/{}/{} | wood {}/{}/{}\n", st.houses, st.groups,
                     st.on_land[0], st.stored[0], st.carried[0], st.on_land[2], st.stored[2], st.carried[2]);
    o += std::format("SOCIAL    ties {} | friends {} | hostile {} | talks {} | info shared {} ({} places spread) | trades {}/{} | gifts {} | help {}/{}\n",
                     st.relationships, st.friendships, st.hostilities, c.talks, c.info_shared, c.places_learned_from_others,
                     c.trades_accepted, c.trades_proposed, c.gifts, c.help_given, c.help_requested);
    const std::string valid = st.applied + st.invalid ? std::format("{:.1f}%", st.valid_rate * 100.0) : std::string("n/a");
    o += std::format("COGNITION llm {} | utility {} | neural {} | fallback {} | valid {} | queue {} | in flight {} | deciding {}\n",
                     st.llm_decisions, st.utility_decisions, st.neural_decisions, st.fallback_decisions, valid, st.queued, st.in_flight,
                     st.awaiting);
    o += std::format("INFERENCE latency p50/p95/p99 {:.0f}/{:.0f}/{:.0f} ms (n={}) | queue wait p95 {:.0f} ms | tokens prompt {} gen {} | gen {:.0f} tok/s\n",
                     st.latency.p50, st.latency.p95, st.latency.p99, st.latency.count, st.queue_wait.p95, st.prompt_tokens, st.gen_tokens, st.gen_tok_s);
    o += std::format("PERF      tick {:.2f} ms mean | {:.1f} ticks/s | {:.2f} sim days/h | stalled {} ticks ({:.0f} ms waiting) | RAM {:.0f} MB",
                     st.tick_ms_mean, st.ticks_per_s, st.sim_days_per_hour, st.stalled_ticks, st.wait_ms, st.proc.rss_mb);
    if (st.gpu.available) o += std::format(" | GPU {:.1f}/{:.1f} GB (device-wide) {}%", st.gpu.used_mb / 1024.0, st.gpu.total_mb / 1024.0, st.gpu.utilization);
    o += std::format("\nHISTORY   {} rows | {:.1f} MB", st.db_rows, static_cast<double>(st.db_bytes) / (1024.0 * 1024.0));
    if (st.db_rows_dropped) o += std::format(" | {} ROWS DROPPED (write errors)", st.db_rows_dropped);
    o += "\n";
    return o;
}

}  // namespace ase
