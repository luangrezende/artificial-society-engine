#include "simulation/observatory.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>

#include "actions/actions.hpp"
#include "simulation/panorama.hpp"
#include "simulation/simulation.hpp"

namespace ase {

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }

std::uint8_t q100(float v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 100L)); }

bool contains_nocase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > hay.size()) return false;
    const auto low = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        std::size_t k = 0;
        while (k < needle.size() && low(hay[i + k]) == low(needle[k])) ++k;
        if (k == needle.size()) return true;
    }
    return false;
}

// Parents are always added before their children, so one pass in id order sees every parent first.
std::vector<std::uint16_t> generations(const Population& p) {
    std::vector<std::uint16_t> g(p.size(), 0);
    for (AgentId a = 0; a < p.size(); ++a) {
        std::uint16_t up = 0;
        bool child = false;
        for (AgentId parent : {p.mother[a], p.father[a]})
            if (parent != kNoAgent && parent < a) {
                child = true;
                up = std::max(up, g[parent]);
            }
        g[a] = child ? static_cast<std::uint16_t>(up + 1) : 0;
    }
    return g;
}

view::Histogram histogram(float lo, float hi, std::size_t bins) {
    view::Histogram h;
    h.lo = lo;
    h.hi = hi;
    h.bins.assign(bins, 0);
    return h;
}

void add(view::Histogram& h, float v) {
    const float t = (v - h.lo) / std::max(h.hi - h.lo, 1e-9f);
    const auto n = static_cast<long>(h.bins.size());
    ++h.bins[static_cast<std::size_t>(std::clamp(static_cast<long>(std::floor(t * static_cast<float>(n))), 0L, n - 1))];
    h.mean += (v - h.mean) / static_cast<double>(++h.count);
}

double gini(std::vector<double> v) {
    if (v.size() < 2) return 0.0;
    std::sort(v.begin(), v.end());
    double sum = 0, weighted = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        sum += v[i];
        weighted += static_cast<double>(i + 1) * v[i];
    }
    if (sum <= 0) return 0.0;
    const double n = static_cast<double>(v.size());
    return (2.0 * weighted) / (n * sum) - (n + 1.0) / n;
}

float last_drift(const WorldState& s, AgentId a) {
    if (!s.cfg.brain.enabled || a >= s.brain.history().size() || s.brain.history()[a].empty()) return 0;
    return s.brain.history()[a].back().drift;
}

view::TimelineItem item_of(const ChronicleEntry& c, const Population& p) {
    (void)p;
    const auto& e = c.event;
    view::TimelineItem t;
    t.seq = c.seq;
    t.tick = t.last_tick = e.tick;
    t.kind = to_string(e.kind);
    t.category = category_of(e.kind);
    t.a = e.a == kNoAgent ? -1 : static_cast<std::int32_t>(e.a);
    t.b = e.b == kNoAgent ? -1 : static_cast<std::int32_t>(e.b);
    t.x = e.where.x;
    t.y = e.where.y;
    if (e.resource != Resource::Count && e.kind != EventKind::Death) t.resource = std::string(resource_name(e.resource));
    t.amount = e.amount;
    t.extra = e.extra;
    t.note = e.note;
    t.vital = is_vital(e.kind);
    return t;
}

bool same_story(const view::TimelineItem& x, const view::TimelineItem& y) {
    return x.kind == y.kind && x.a == y.a && x.b == y.b && x.resource == y.resource && !x.vital;
}

}  // namespace

view::EventCategory category_of(EventKind k) {
    using C = view::EventCategory;
    switch (k) {
        case EventKind::Birth: case EventKind::Death: case EventKind::PairBond: case EventKind::FellIll:
        case EventKind::Recovered: case EventKind::Departure: case EventKind::Evicted: return C::Life;
        case EventKind::Converted: return C::Social;
        case EventKind::Talk: case EventKind::HelpRequested: case EventKind::HelpGiven: case EventKind::HelpRefused:
        case EventKind::Gift: return C::Social;
        case EventKind::GroupFormed: case EventKind::GroupJoined: case EventKind::GroupLeft: case EventKind::Candidacy:
        case EventKind::Election: case EventKind::LawProposed: case EventKind::LawDecided: return C::Group;
        case EventKind::BuildingBuilt: return C::Construction;
        case EventKind::TradeProposed: case EventKind::TradeAccepted: case EventKind::TradeRejected: case EventKind::TradeExpired:
        case EventKind::JobChanged: case EventKind::EstablishmentOpened: case EventKind::EstablishmentClosed: case EventKind::LeaseSigned:
            return C::Economy;
        case EventKind::InfoShared: case EventKind::Discovery: return C::Knowledge;
        case EventKind::ActionStarted: case EventKind::ActionCompleted: case EventKind::ActionFailed: case EventKind::DecisionInvalid:
        case EventKind::Count: break;
    }
    return C::Failure;
}

bool is_vital(EventKind k) {
    return k == EventKind::Birth || k == EventKind::Death || k == EventKind::Departure || k == EventKind::PairBond || k == EventKind::Election ||
           k == EventKind::LawDecided;
}

bool is_routine(EventKind k) { return k == EventKind::ActionStarted || k == EventKind::ActionCompleted; }

void Chronicle::record(const SimEvent& e) {
    if (is_routine(e.kind)) return;
    if (e.kind == EventKind::Evicted || (e.kind == EventKind::BuildingBuilt && e.amount == static_cast<std::int32_t>(BuildingKind::Apartment)))
        housing_.push_back(e);
    ++totals_[static_cast<std::size_t>(category_of(e.kind))];
    ChronicleEntry c{next_seq_++, e};
    if (is_vital(e.kind)) {
        vital_.push_back(std::move(c));
        return;
    }
    recent_.push_back(std::move(c));
    if (recent_.size() > kCapacity) {
        recent_.pop_front();
        evicted_ = true;
    }
}

void DecisionTally::note(AgentId a, DecisionSource source, bool valid) {
    if (a >= by_source.size()) {
        by_source.resize(a + 1, {});
        invalid.resize(a + 1, 0);
        last_source.resize(a + 1, kNoSource);
    }
    const auto i = static_cast<std::size_t>(source);
    if (i < kSourceCount) ++by_source[a][i];
    if (!valid) ++invalid[a];
    last_source[a] = static_cast<std::uint8_t>(source);
}

LlmUse& DecisionTally::llm_of(AgentId a) {
    if (a >= llm.size()) llm.resize(a + 1);
    return llm[a];
}

void Simulation::sample_day() {
    const auto& s = state_;
    const auto& p = s.pop;
    view::DaySample d;
    d.day = s.world.clock.day();
    d.births = static_cast<std::uint32_t>(s.counters.births - obs_.births_seen);
    d.deaths = static_cast<std::uint32_t>(s.counters.deaths - obs_.deaths_seen);
    obs_.births_seen = s.counters.births;
    obs_.deaths_seen = s.counters.deaths;
    double happy = 0, health = 0, stress = 0, drift = 0, reward = 0;
    std::size_t brains = 0;
    for (AgentId a = 0; a < p.size(); ++a) {
        if (!p.alive[a]) continue;
        ++d.alive;
        happy += p.emotions[a].happiness;
        stress += p.emotions[a].stress;
        health += p.health[a];
        d.couples += p.partner[a] != kNoAgent && p.partner[a] > a;
        if (s.cfg.brain.enabled && a < s.brain.size()) {
            ++brains;
            drift += last_drift(s, a);
            reward += s.brain.stats(a).reward_ema;
        }
    }
    const double k = d.alive ? 1.0 / d.alive : 0.0;
    d.happiness = static_cast<float>(happy * k);
    d.health = static_cast<float>(health * k);
    d.stress = static_cast<float>(stress * k);
    if (brains) {
        d.brain_drift = static_cast<float>(drift / static_cast<double>(brains));
        d.brain_reward = static_cast<float>(reward / static_cast<double>(brains));
    }
    d.groups = static_cast<std::uint32_t>(s.groups.active_count());
    d.ties = s.social.edge_count();
    d.friendships = s.social.count_if_affinity(0.35f, 1.0f);
    d.hostilities = s.social.count_if_affinity(-1.0f, -0.25f);
    for (const auto& edges : s.social.all())
        for (const auto& r : edges)
            if (r.interactions >= 2) {
                const auto bin = static_cast<std::size_t>((r.affinity + 1.0f) * 0.5f * view::kAffinityBins);
                ++d.affinity[std::min(bin, view::kAffinityBins - 1)];
            }
    d.decisions_utility = cm_.utility_decisions;
    d.decisions_neural = cm_.neural_decisions;
    d.decisions_llm = cm_.llm_decisions;
    d.decisions_fallback = cm_.fallback_decisions;
    obs_.days.push_back(d);
    if (log_.is_open()) log_.log(MetricsRow{s.now(), day_sample_json(d)});
}

std::string day_sample_json(const view::DaySample& d) {
    return nlohmann::json{{"day_sample",
                           {{"day", d.day}, {"alive", d.alive}, {"births", d.births}, {"deaths", d.deaths}, {"couples", d.couples},
                            {"groups", d.groups}, {"ties", d.ties}, {"friendships", d.friendships}, {"hostilities", d.hostilities},
                            {"happiness", d.happiness}, {"health", d.health}, {"stress", d.stress},
                            {"decisions_utility", d.decisions_utility}, {"decisions_neural", d.decisions_neural},
                            {"decisions_llm", d.decisions_llm}, {"decisions_fallback", d.decisions_fallback},
                            {"brain_drift", d.brain_drift}, {"brain_reward", d.brain_reward}, {"affinity", d.affinity}}}}
        .dump();
}

view::DaySample day_sample_from_json(const std::string& json) {
    const auto j = nlohmann::json::parse(json).at("day_sample");
    view::DaySample d;
    d.day = j.at("day");
    d.alive = j.at("alive");
    d.births = j.at("births");
    d.deaths = j.at("deaths");
    d.couples = j.at("couples");
    d.groups = j.at("groups");
    d.ties = j.at("ties");
    d.friendships = j.at("friendships");
    d.hostilities = j.at("hostilities");
    d.happiness = j.at("happiness");
    d.health = j.at("health");
    d.stress = j.at("stress");
    d.decisions_utility = j.at("decisions_utility");
    d.decisions_neural = j.at("decisions_neural");
    d.decisions_llm = j.at("decisions_llm");
    d.decisions_fallback = j.at("decisions_fallback");
    d.brain_drift = j.at("brain_drift");
    d.brain_reward = j.at("brain_reward");
    if (j.contains("affinity")) d.affinity = j.at("affinity");
    return d;
}

view::NameChunks Simulation::share_names(const std::vector<std::string>& names, const view::NameChunks* previous) {
    const std::size_t n = names.size(), chunk = view::kNameChunk;
    view::NameChunks out((n + chunk - 1) / chunk);
    for (std::size_t k = 0; k < out.size(); ++k) {
        const std::size_t begin = k * chunk, end = std::min(n, begin + chunk);
        if (previous && k < previous->size() && (*previous)[k] && (*previous)[k]->size() == end - begin) {
            out[k] = (*previous)[k];
            continue;
        }
        out[k] = std::make_shared<const std::vector<std::string>>(names.begin() + static_cast<std::ptrdiff_t>(begin),
                                                                  names.begin() + static_cast<std::ptrdiff_t>(end));
    }
    return out;
}

view::Census Simulation::census(const view::Census* previous) const {
    const auto t0 = Clock::now();
    const auto& s = state_;
    const auto& p = s.pop;
    view::Census c;
    c.tick = s.now();
    c.day = s.world.clock.day();
    for (std::size_t i = 0; i < kActionCount; ++i) c.actions.emplace_back(action_name(static_cast<ActionType>(i)));
    for (const auto& g : s.groups.all()) c.groups.push_back(g.name);

    const std::size_t n = p.size();
    c.name_chunks = share_names(p.names, previous ? &previous->name_chunks : nullptr);

    const auto gen = generations(p);
    const auto& tally = obs_.decisions;
    c.rows.resize(n);
    for (AgentId a = 0; a < n; ++a) {
        auto& r = c.rows[a];
        r.id = a;
        r.x = p.pos[a].x;
        r.y = p.pos[a].y;
        r.home = p.home[a] == kNoBuilding ? -1 : static_cast<std::int32_t>(p.home[a]);
        r.flat = p.flat[a];
        r.partner = p.partner[a] == kNoAgent ? -1 : static_cast<std::int32_t>(p.partner[a]);
        r.mother = p.mother[a] == kNoAgent ? -1 : static_cast<std::int32_t>(p.mother[a]);
        r.father = p.father[a] == kNoAgent ? -1 : static_cast<std::int32_t>(p.father[a]);
        const auto& groups = s.groups.groups_of(a);
        r.group = groups.empty() ? -1 : static_cast<std::int32_t>(groups.front());
        r.groups = static_cast<std::uint8_t>(std::min<std::size_t>(groups.size(), 255));
        r.died_at = p.died_at[a];
        r.age = p.age_years[a];
        for (const auto v : p.inventory[a]) r.wealth += v;
        const auto& mem = s.memory.of(a);
        r.memories = static_cast<std::uint32_t>(mem.episodic.size());
        r.places = static_cast<std::uint32_t>(mem.places.size());
        if (a < tally.by_source.size()) {
            for (const auto v : tally.by_source[a]) r.decisions += v;
            r.last_source = tally.last_source[a];
        }
        if (s.cfg.brain.enabled && a < s.brain.size()) {
            r.brain_updates = s.brain.stats(a).updates;
            r.reward = s.brain.stats(a).reward_ema;
            r.brain_drift = last_drift(s, a);
        }
        std::uint32_t friends = 0, hostile = 0;
        const auto& ties = s.social.of(a);
        for (const auto& t : ties) {
            friends += t.affinity >= 0.35f && t.interactions >= 2;
            hostile += t.affinity <= -0.25f && t.interactions >= 2;
        }
        r.ties = static_cast<std::uint16_t>(ties.size());
        r.friends = static_cast<std::uint16_t>(friends);
        r.hostile = static_cast<std::uint16_t>(hostile);
        r.generation = gen[a];
        const auto& nd = p.needs[a];
        r.health = q100(p.health[a]);
        r.hunger = q100(nd.hunger);
        r.thirst = q100(nd.thirst);
        r.fatigue = q100(nd.fatigue);
        r.loneliness = q100(nd.loneliness);
        r.safety = q100(nd.safety);
        r.happiness = q100(p.emotions[a].happiness * 100.0f);
        r.stress = q100(p.emotions[a].stress * 100.0f);
        const auto& sk = p.skills[a];
        float best = std::max(sk.building, sk.social);
        for (const auto v : sk.gather) best = std::max(best, v);
        r.best_skill = q100(best * 100.0f);
        r.stage = static_cast<std::uint8_t>(p.stage(a));
        r.action = static_cast<std::uint8_t>(p.action[a].type);
        std::uint8_t flags = 0;
        if (p.alive[a]) flags |= view::PersonRow::Alive;
        if (p.left_at[a] != kNever) flags |= view::PersonRow::Left;
        if (p.sex[a] == Sex::Female) flags |= view::PersonRow::Female;
        if (p.pregnant_since[a] != kNever) flags |= view::PersonRow::Pregnant;
        if (p.awaiting[a]) flags |= view::PersonRow::Deciding;
        if (p.alive[a] && (nd.hunger >= 80 || nd.thirst >= 80 || nd.fatigue >= 80 || p.health[a] < 30)) flags |= view::PersonRow::Critical;
        r.flags = flags;
    }
    c.build_ms = ms_since(t0);
    return c;
}

view::TimelinePage Simulation::timeline(const view::TimelineQuery& q) const {
    const auto t0 = Clock::now();
    const auto& p = state_.pop;
    const auto& ch = obs_.chronicle;
    view::TimelinePage page;
    page.tick = state_.now();
    page.totals = ch.totals();
    page.recorded = ch.recent().size() + ch.vital().size();
    page.evicted = ch.evicted();
    page.oldest_kept_tick = ch.recent().empty() ? 0 : ch.recent().front().event.tick;

    const auto wanted = [&](const ChronicleEntry& c) {
        const auto& e = c.event;
        if (c.seq >= q.before_seq) return false;
        if (!(q.categories & (1u << static_cast<unsigned>(category_of(e.kind))))) return false;
        if (q.agent >= 0 && static_cast<std::int32_t>(e.a) != q.agent && static_cast<std::int32_t>(e.b) != q.agent) return false;
        if (!q.text.empty()) {
            const bool hit = contains_nocase(to_string(e.kind), q.text) || contains_nocase(e.note, q.text) ||
                             (e.a < p.size() && contains_nocase(p.names[e.a], q.text)) || (e.b < p.size() && contains_nocase(p.names[e.b], q.text));
            if (!hit) return false;
        }
        return true;
    };

    // Two sequences ordered by seq, walked newest first and merged.
    const auto& rec = ch.recent();
    const auto& vit = ch.vital();
    auto ri = rec.rbegin();
    auto vi = vit.rbegin();
    const std::size_t limit = std::max<std::size_t>(q.limit, 1);
    while (ri != rec.rend() || vi != vit.rend()) {
        const ChronicleEntry* c = nullptr;
        if (vi == vit.rend() || (ri != rec.rend() && ri->seq > vi->seq)) c = &*ri++;
        else c = &*vi++;
        if (!wanted(*c)) continue;
        auto it = item_of(*c, p);
        if (q.fold_repeats && !page.items.empty() && same_story(page.items.back(), it)) {
            auto& last = page.items.back();
            ++last.repeats;
            last.tick = it.tick;  // the folded run now starts at this older event
            continue;
        }
        if (page.items.size() == limit) {
            page.more = true;
            break;
        }
        page.items.push_back(std::move(it));
    }
    page.build_ms = ms_since(t0);
    return page;
}

view::Society Simulation::society() const {
    const auto t0 = Clock::now();
    const auto& s = state_;
    const auto& p = s.pop;
    view::Society o;
    o.tick = s.now();
    o.affinity = histogram(-1, 1, 20);
    o.trust = histogram(-1, 1, 20);
    o.ties_per_person = histogram(0, static_cast<float>(SocialGraph::kMaxEdges), 12);
    o.age = histogram(0, 100, 20);
    o.brain_drift = histogram(0, 1, 20);
    o.brain_reward = histogram(-1, 1, 20);
    o.min_affinity = 1;
    o.max_affinity = -1;

    std::uint32_t max_wealth = 1;
    for (AgentId a = 0; a < p.size(); ++a)
        if (p.alive[a]) {
            std::uint32_t w = 0;
            for (const auto v : p.inventory[a]) w += v;
            max_wealth = std::max(max_wealth, w);
        }
    o.wealth = histogram(0, static_cast<float>(max_wealth) + 1, 16);

    const auto gen = generations(p);
    std::vector<double> wealth;
    std::vector<double> traits(kTraitCount, 0), temper(kTraitCount, 0), motives(kDriveCount, 0), skills(kResourceCount + 2, 0);
    std::vector<std::uint32_t> activity(kActionCount, 0);
    double updates = 0;
    for (AgentId a = 0; a < p.size(); ++a) {
        const std::size_t g = gen[a];
        auto& by_gen = p.alive[a] ? o.alive_by_generation : o.dead_by_generation;
        if (by_gen.size() <= g) by_gen.resize(g + 1, 0);
        ++by_gen[g];
        for (const auto& r : s.social.of(a)) {
            ++o.directed_ties;
            add(o.affinity, r.affinity);
            add(o.trust, r.trust);
            o.min_affinity = std::min(o.min_affinity, r.affinity);
            o.max_affinity = std::max(o.max_affinity, r.affinity);
            o.negative_edges += r.affinity < 0;
            const Relationship* back = r.other < p.size() ? s.social.find(r.other, a) : nullptr;
            if (!back || a < r.other) ++o.pairs;
            if (back && a < r.other && r.affinity >= 0.35f && back->affinity >= 0.35f) ++o.mutual_friends;
        }
        if (!p.alive[a]) continue;
        ++o.alive;
        add(o.ties_per_person, static_cast<float>(s.social.of(a).size()));
        add(o.age, p.age_years[a]);
        const auto decade = static_cast<std::size_t>(std::max(0.0f, p.age_years[a]) / 10.0f);
        auto& pyramid = p.sex[a] == Sex::Female ? o.females_by_decade : o.males_by_decade;
        if (pyramid.size() <= decade) pyramid.resize(decade + 1, 0);
        ++pyramid[decade];
        std::uint32_t w = 0;
        for (const auto v : p.inventory[a]) w += v;
        add(o.wealth, static_cast<float>(w));
        wealth.push_back(w);
        for (std::size_t i = 0; i < kTraitCount; ++i) {
            traits[i] += p.personality[a].v[i];
            temper[i] += p.genome[a].temperament.v[i];
        }
        for (std::size_t i = 0; i < kDriveCount; ++i) motives[i] += p.motives[a].weight[i];
        const auto& sk = p.skills[a];
        for (std::size_t r = 0; r < kResourceCount; ++r) skills[r] += sk.gather[r];
        skills[kResourceCount] += sk.building;
        skills[kResourceCount + 1] += sk.social;
        ++activity[static_cast<std::size_t>(p.action[a].type)];
        if (s.cfg.brain.enabled && a < s.brain.size()) {
            ++o.brains;
            updates += s.brain.stats(a).updates;
            add(o.brain_drift, last_drift(s, a));
            add(o.brain_reward, s.brain.stats(a).reward_ema);
        }
    }
    if (o.directed_ties == 0) o.min_affinity = o.max_affinity = 0;
    const double k = o.alive ? 1.0 / o.alive : 0.0;
    for (std::size_t i = 0; i < kTraitCount; ++i) {
        o.traits.push_back({trait_name(static_cast<Trait>(i)), static_cast<float>(traits[i] * k)});
        o.temperament.push_back({trait_name(static_cast<Trait>(i)), static_cast<float>(temper[i] * k)});
    }
    for (std::size_t i = 0; i < kDriveCount; ++i) o.motives.push_back({std::string(drive_name(static_cast<Drive>(i))), static_cast<float>(motives[i] * k)});
    for (std::size_t r = 0; r < kResourceCount; ++r) o.skills.push_back({std::string(resource_name(static_cast<Resource>(r))), static_cast<float>(skills[r] * k)});
    o.skills.push_back({"building", static_cast<float>(skills[kResourceCount] * k)});
    o.skills.push_back({"social", static_cast<float>(skills[kResourceCount + 1] * k)});
    for (std::size_t i = 0; i < kActionCount; ++i)
        if (activity[i]) o.activities.push_back({std::string(action_name(static_cast<ActionType>(i))), static_cast<float>(activity[i])});
    std::ranges::sort(o.activities, [](const view::Score& x, const view::Score& y) { return x.value > y.value; });
    o.wealth_gini = gini(std::move(wealth));
    o.brain_updates_mean = o.brains ? updates / o.brains : 0;
    for (const auto& g : s.groups.all()) {
        if (!g.active) continue;
        o.groups.push_back({g.id, g.name, std::string(purpose_name(g.purpose)), g.founder == kNoAgent ? -1 : static_cast<std::int32_t>(g.founder),
                            static_cast<std::uint32_t>(g.members.size()), g.formed});
    }
    o.history = obs_.days;
    modern_town(s, o.town);
    build_panorama(s, o, obs_.chronicle.housing());
    o.build_ms = ms_since(t0);
    return o;
}

}  // namespace ase
