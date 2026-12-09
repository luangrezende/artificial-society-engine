#include "genesis/lab.hpp"

#include <algorithm>
#include <cmath>

namespace ase::genesis {

namespace {

constexpr std::array<std::string_view, kActCount> kActNames{
    "idle", "explore", "look", "separate", "pick", "drop", "place", "bind", "test", "kindle", "mix", "eat",
    "drink", "rest", "sleep", "tell", "demonstrate", "teach"};
constexpr std::array<std::string_view, 4> kProbeNames{"bend", "soak", "burn", "load"};
constexpr std::array<std::string_view, static_cast<std::size_t>(DiscoveryKind::Count)> kDiscoveryNames{
    "property", "misconception", "cover", "bridge", "binding", "fire", "mixture"};
constexpr std::array<std::string_view, 20> kNames{
    "Ana", "Bruno", "Caio", "Dalva", "Elias", "Flora", "Gael", "Helena", "Iara", "Joaquim",
    "Lia", "Marcos", "Nina", "Otavio", "Paula", "Rafael", "Sara", "Tomas", "Vera", "Yuri"};
constexpr std::uint64_t kPeopleStream = 0x9E0F1Eull;


}  // namespace

std::string_view act_name(Act a) { return a < Act::Count ? kActNames[static_cast<std::size_t>(a)] : "?"; }
std::string_view probe_name(Probe p) { return p < Probe::Count ? kProbeNames[static_cast<std::size_t>(p)] : "?"; }
std::string_view discovery_name(DiscoveryKind k) {
    return k < DiscoveryKind::Count ? kDiscoveryNames[static_cast<std::size_t>(k)] : "?";
}

LabConfig lab_config_from_json(const nlohmann::json& root) {
    LabConfig c;
    const nlohmann::json& j = root.contains("genesis_lab") ? root.at("genesis_lab") : root;
    c.people = j.value("people", c.people);
    const std::string arm = j.value("arm", std::string{"learning"});
    if (arm == "frozen") c.arm = Arm::Frozen;
    else if (arm == "recipe") c.arm = Arm::Recipe;
    else if (arm == "learning") c.arm = Arm::Learning;
    else throw std::runtime_error("genesis_lab.arm must be learning, frozen or recipe");
    c.social = j.value("social", c.social);
    c.perception = j.value("perception", c.perception);
    c.walk = j.value("walk", c.walk);
    c.hidden = j.value("hidden", c.hidden);
    c.influence = j.value("influence", c.influence);
    c.brain_lr = j.value("brain_lr", c.brain_lr);
    c.gamma = j.value("gamma", c.gamma);
    c.model_lr = j.value("model_lr", c.model_lr);
    c.temperature = j.value("temperature", c.temperature);
    if (j.contains("nature")) {
        const auto& n = j.at("nature");
        c.nature.size = n.value("size", c.nature.size);
        c.nature.forest = n.value("forest", c.nature.forest);
        c.nature.bush = n.value("bush", c.nature.bush);
        c.nature.rock = n.value("rock", c.nature.rock);
        c.nature.water = n.value("water", c.nature.water);
        c.nature.piece_spread = n.value("piece_spread", c.nature.piece_spread);
        c.nature.regrow_per_hour = n.value("regrow_per_hour", c.nature.regrow_per_hour);
        c.nature.climate.season_days = n.value("season_days", c.nature.climate.season_days);
        c.nature.climate.mean_c = n.value("mean_c", c.nature.climate.mean_c);
        c.nature.climate.season_c = n.value("season_c", c.nature.climate.season_c);
        c.nature.climate.day_c = n.value("day_c", c.nature.climate.day_c);
        c.nature.climate.wetness = n.value("wetness", c.nature.climate.wetness);
        c.nature.climate.persistence = n.value("persistence", c.nature.climate.persistence);
    }
    if (c.people < 1 || c.people > 64) throw std::runtime_error("genesis_lab.people must be 1..64");
    return c;
}

nlohmann::json to_json(const LabConfig& c) {
    return {{"people", c.people},
            {"arm", std::string(arm_name(c.arm))},
            {"social", c.social},
            {"perception", c.perception},
            {"walk", c.walk},
            {"hidden", c.hidden},
            {"influence", c.influence},
            {"brain_lr", c.brain_lr},
            {"gamma", c.gamma},
            {"model_lr", c.model_lr},
            {"temperature", c.temperature},
            {"nature",
             {{"size", c.nature.size},
              {"forest", c.nature.forest},
              {"bush", c.nature.bush},
              {"rock", c.nature.rock},
              {"water", c.nature.water},
              {"piece_spread", c.nature.piece_spread},
              {"regrow_per_hour", c.nature.regrow_per_hour},
              {"season_days", c.nature.climate.season_days},
              {"mean_c", c.nature.climate.mean_c},
              {"season_c", c.nature.climate.season_c},
              {"day_c", c.nature.climate.day_c},
              {"wetness", c.nature.climate.wetness},
              {"persistence", c.nature.climate.persistence}}}};
}

void Lab::init(const LabConfig& cfg, std::uint64_t seed) {
    cfg_ = cfg;
    seed_ = seed;
    tick_ = 0;
    nature_.generate(cfg.nature, seed);
    structures_ = Structures{};
    discoveries_.clear();
    events_.clear();
    next_discovery_ = 0;
    people_.assign(static_cast<std::size_t>(cfg.people), Individual{});
    plans_.assign(people_.size(), Intent{});
    brain_.configure(cfg.hidden, 0);
    brain_.resize(people_.size());

    // Everyone starts in the open, near the middle of the clearing, on dry ground.
    const int mid = nature_.size() / 2;
    for (std::size_t i = 0; i < people_.size(); ++i) {
        Individual& p = people_[i];
        p.id = static_cast<AgentId>(i);
        p.rng = Rng(mix_seed(seed, kPeopleStream + i), i + 1);
        p.name = std::string(kNames[(i + seed) % kNames.size()]);
        auto trait = [&]() { return clamp01(0.5f + (p.rng.unit() + p.rng.unit() + p.rng.unit() - 1.5f) * 0.45f); };
        p.temperament = {trait(), trait(), trait(), trait(), trait()};
        p.personality = p.temperament;
        p.values = {0.3f + 0.5f * p.rng.unit(), 0.3f + 0.5f * p.rng.unit(), 0.2f + 0.6f * p.rng.unit(),
                    0.2f + 0.6f * p.rng.unit()};
        Vec2i pos{static_cast<std::int16_t>(mid + p.rng.range(-4, 4)), static_cast<std::int16_t>(mid + p.rng.range(-4, 4))};
        for (int k = 0; k < 50 && !nature_.walkable(pos); ++k)
            pos = {static_cast<std::int16_t>(mid + p.rng.range(-8, 8)), static_cast<std::int16_t>(mid + p.rng.range(-8, 8))};
        p.pos = pos;
        p.map.assign(nature_.cells().size(), static_cast<std::uint8_t>(Ground::Count));
        p.stripped.assign(nature_.cells().size(), 0);
        // Innate intuitions differ a little between people; the sign is not given.
        for (float& w : p.shelter.w_wet) w = (p.rng.unit() - 0.5f) * 0.2f;
        p.shelter.w_wet[0] = 0.5f;
        for (float& w : p.shelter.w_cold) w = (p.rng.unit() - 0.5f) * 0.2f;
        p.shelter.w_cold[0] = 0.4f;
        for (float& w : p.stability.w) w = (p.rng.unit() - 0.5f) * 0.4f;
        if (cfg.arm == Arm::Recipe) {
            // Prior knowledge condition: the true typical properties, known well, and the hut design (policy).
            for (std::size_t m = 0; m < kMatterCount; ++m)
                for (std::size_t q = 0; q < kPropertyCount; ++q) {
                    Belief& b = p.beliefs[m][q];
                    b.mean = typical(static_cast<Matter>(m))[q];
                    b.var = 0.002f;
                }
        }
        brain_.init_agent(p.id, mix_seed(seed, 0xB7A1Full + i), kInitScale);
        perceive(p);
    }
}

void Lab::log(const Individual& p, Act act, bool ok, std::string what) {
    if (events_.size() >= cfg_.max_events) events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(cfg_.max_events / 4));
    events_.push_back(LabEvent{tick_, p.id, act, ok, std::move(what)});
}

std::vector<Individual*> Lab::near(const Individual& p, int radius) {
    std::vector<Individual*> out;
    for (Individual& o : people_)
        if (o.alive && o.id != p.id && chebyshev(o.pos, p.pos) <= radius) out.push_back(&o);
    return out;
}

void Lab::perceive(Individual& p) {
    const int r = cfg_.perception;
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
            const Vec2i c{static_cast<std::int16_t>(p.pos.x + dx), static_cast<std::int16_t>(p.pos.y + dy)};
            if (!nature_.inside(c)) continue;
            p.map[nature_.index(c)] = static_cast<std::uint8_t>(nature_.cell(c).ground);
            p.stripped[nature_.index(c)] = nature_.cell(c).stock == 0 ? 1 : 0;
        }
}

void Lab::body(Individual& p) {
    Body& b = p.body;
    const auto act = static_cast<Act>(p.act);
    const bool asleep = act == Act::Sleep && p.busy > 0;
    const bool resting = asleep || (act == Act::Rest && p.busy > 0);
    b.hunger = clamp01(b.hunger + 1.0f / 108.0f);
    b.thirst = clamp01(b.thirst + 1.0f / 96.0f);
    b.energy = clamp01(b.energy + (asleep ? 1.0f / 42.0f : resting ? 0.0f : -1.0f / 96.0f));

    const Environment& env = nature_.env();
    const CellShelter s = structures_.shelter(nature_, p.pos);
    const bool fire = nature_.fire_near(p.pos, 2) != nullptr;
    const float wet_before = b.wet;
    if (env.raining()) {
        b.wet = clamp01(b.wet + 0.06f * (1.0f - s.rain));
        ++p.counters.rain_ticks;
        if (s.rain >= kShelteredRain) ++p.counters.rain_ticks_sheltered;
    } else {
        b.wet = clamp01(b.wet - 0.03f - (fire ? 0.06f : 0.0f));
    }
    const float felt = env.air_c + s.insulation * (20.0f - env.air_c) * 0.5f + (fire ? 8.0f : 0.0f) -
                       env.wind * (1.0f - s.wind) * 5.0f - b.wet * 4.0f + (resting ? 3.0f : 2.0f);
    // Comfortable from about 18 C felt; bare skin in the open starts to suffer below about 0 C felt.
    const float target = clamp01((felt + 6.0f) / 24.0f);
    b.warmth = clamp01(b.warmth + 0.15f * (target - b.warmth));
    if (b.warmth < 0.3f) ++p.counters.cold_ticks;

    const float harm = harm_of(b).total();
    if (harm > 0.0f) b.health = clamp01(b.health - harm);
    else if (b.hunger < 0.7f && b.thirst < 0.7f && b.warmth > 0.35f) b.health = clamp01(b.health + 0.002f);

    Emotion& e = p.emotion;
    e.fear = clamp01(e.fear * 0.97f + (harm > 0.0f ? 0.05f : 0.0f));
    e.joy = clamp01(e.joy * 0.95f);
    e.frustration = clamp01(e.frustration * 0.97f);
    e.valence = std::clamp(0.9f * e.valence + 0.1f * (e.joy - e.fear - e.frustration + (b.health - 0.5f) * 0.5f), -1.0f, 1.0f);
    e.arousal = clamp01(0.9f * e.arousal + 0.1f * (e.fear + e.joy + e.frustration));

    p.counters.wet_sum += b.wet;
    p.counters.warmth_sum += b.warmth;
    ++p.counters.lived_ticks;

    // While lying still a person can feel what the spot does to them: the shelter model learns from it.
    if (resting && learns()) {
        const ShelterFeatures x = perceived_shelter(p, p.pos);
        const float cold = clamp01(1.0f - target);
        if (env.raining()) {
            const float rate = clamp01((b.wet - wet_before) / 0.06f + (b.wet >= 1.0f ? 1.0f - s.rain : 0.0f));
            p.shelter.learn(x, rate, cold, cfg_.model_lr * 0.2f);
            // One cover of one kind: how much rain comes through is evidence about that matter.
            if (s.covers == 1 && !s.canopy && s.cover_matter != Matter::Count) {
                for (const Element& el : structures_.elements())
                    if (el.cell == p.pos && el.orientation == Orientation::Flat && el.z >= 1)
                        observe(p, el.piece, Property::Permeability, 0.02f, Method::Exposure, kNoAgent,
                                Provenance::Lived, clamp01(1.0f - s.rain));
            }
        } else {
            p.shelter.learn(x, -1.0f, cold, cfg_.model_lr * 0.2f);
        }
    }

    if (b.wet > 0.7f && wet_before <= 0.7f) {
        p.remember(tick_, EpisodeKind::Soaked, Provenance::Lived, 0.5f, -0.5f);
        bool has = false;
        for (const Goal& g : p.goals) has |= g.kind == GoalKind::StayDry;
        if (!has) p.goals.push_back(Goal{.kind = GoalKind::StayDry, .set = tick_});
        drift(p, &Personality::neuroticism, 0.004f);
    }
    if (b.warmth < 0.3f && p.counters.cold_ticks % 18 == 1) {
        p.remember(tick_, EpisodeKind::Cold, Provenance::Lived, 0.45f, -0.4f);
        bool has = false;
        for (const Goal& g : p.goals) has |= g.kind == GoalKind::StayWarm;
        if (!has) p.goals.push_back(Goal{.kind = GoalKind::StayWarm, .set = tick_});
    }
    if (b.health <= 0.0f) {
        p.alive = false;
        for (std::uint32_t h : p.hands) {
            nature_.piece(h).holder = kNoAgent;
            nature_.piece(h).pos = p.pos;
        }
        p.hands.clear();
        log(p, Act::Idle, true, "died");
    }

    // Sheltered from rain under a cover: the first time it is the person's own work, that is a discovery.
    if (env.raining() && s.rain >= kShelteredRain && resting) {
        std::vector<std::uint32_t> covers;
        bool own = false;
        for (const Element& el : structures_.elements())
            if (el.cell == p.pos && el.orientation == Orientation::Flat && el.z >= 1) {
                covers.push_back(el.id);
                own |= el.builder == p.id;
            }
        if (own) record(p, DiscoveryKind::Cover, s.cover_matter, Property::Permeability, 0, 0, s.rain, true, covers);
    }
}

void Lab::observe(Individual& p, std::uint32_t piece, Property q, float noise, Method m, AgentId source,
                  Provenance prov, float value_override) {
    const Piece& pc = nature_.piece(piece);
    const float truth = value_override >= 0.0f ? value_override : pc.props[idx(q)];
    const float sd = std::sqrt(noise);
    const float reading = clamp01(truth + (p.rng.unit() + p.rng.unit() + p.rng.unit() - 1.5f) * 2.0f * sd);
    Evidence ev;
    ev.id = p.new_id();
    ev.tick = tick_;
    ev.piece = piece;
    ev.matter = pc.matter;
    ev.property = q;
    ev.value = reading;
    ev.noise = noise;
    ev.method = m;
    ev.provenance = prov;
    ev.source = source;
    p.evidence.push_back(ev);
    if (p.evidence.size() > 600) p.evidence.erase(p.evidence.begin(), p.evidence.begin() + 100);
    if (!learns()) return;
    p.info_gain += update_belief(p.belief(pc.matter, q), reading, noise, prov, tick_);
    if (prov == Provenance::Lived) check_told(p, pc.matter, q, reading);
    after_belief(p, pc.matter, q, ev.id);
}

void Lab::check_told(Individual& p, Matter m, Property q, float lived) {
    for (auto it = p.evidence.rbegin(); it != p.evidence.rend(); ++it) {
        Evidence& e = *it;
        if (e.method != Method::Told || e.checked || e.matter != m || e.property != q) continue;
        e.checked = true;
        TrustIn& t = p.trust_in(e.source);
        if (std::abs(e.value - lived) < 0.15f) {
            t.good += 1.0f;
            drift(p, &Personality::agreeableness, 0.003f);
        } else {
            t.bad += 1.0f;
            drift(p, &Personality::agreeableness, -0.004f);
            p.remember(tick_, EpisodeKind::Contradicted, Provenance::Lived, 0.45f, -0.3f, e.source, m, q, lived);
        }
        return;
    }
}

void Lab::after_belief(Individual& p, Matter m, Property q, std::uint32_t evidence_id) {
    const Belief& b = p.belief(m, q);
    if (b.n < 3 || b.var > 0.01f || has_pair(p.discovered, m, q)) return;
    if (cfg_.arm == Arm::Recipe) return;  // knew it from the start
    if (m == Matter::Composite) return;    // every mixture differs: there is no single truth to check against
    set_pair(p.discovered, m, q);
    const float truth = typical(m)[idx(q)];
    const bool right = std::abs(b.mean - truth) < 0.15f;
    record(p, right ? DiscoveryKind::Property : DiscoveryKind::Misconception, m, q, b.mean, truth, 0.0f, right);
    Discovery& d = discoveries_.back();
    std::size_t told = 0;
    for (const Evidence& e : p.evidence)
        if (e.matter == m && e.property == q) {
            d.evidence.push_back(e.id);
            told += e.provenance == Provenance::Told;
        }
    if (told * 2 > d.evidence.size()) d.provenance = Provenance::Told;
    if (d.evidence.empty()) d.evidence.push_back(evidence_id);
}

void Lab::record(Individual& p, DiscoveryKind k, Matter m, Property q, float believed, float truth, float consequence,
                 bool verified, std::vector<std::uint32_t> elements) {
    if (k != DiscoveryKind::Property && k != DiscoveryKind::Misconception) {
        const auto bit = static_cast<std::uint8_t>(1u << static_cast<unsigned>(k));
        if (p.firsts & bit) return;
        p.firsts |= bit;
    }
    Discovery d;
    d.id = next_discovery_++;
    d.tick = tick_;
    d.author = p.id;
    d.kind = k;
    d.matter = m;
    d.property = q;
    d.believed = believed;
    d.truth = truth;
    d.consequence = consequence;
    d.verified = verified;
    d.elements = std::move(elements);
    discoveries_.push_back(std::move(d));
    const bool good = k != DiscoveryKind::Misconception;
    p.remember(tick_, good ? EpisodeKind::Discovery : EpisodeKind::Misconception, Provenance::Lived, 0.8f,
               good ? 0.6f : 0.0f, kNoAgent, m, q, consequence, discoveries_.back().id);
    if (good) {
        const bool property = k == DiscoveryKind::Property;
        p.emotion.joy = clamp01(p.emotion.joy + (property ? 0.1f : 0.4f));
        drift(p, &Personality::openness, property ? 0.001f : 0.01f);
    }
}

void Lab::settle_structures() {
    const auto falls = structures_.settle(nature_, tick_);
    for (const Collapse& c : falls) {
        for (Individual& p : people_) {
            if (!p.alive) continue;
            const bool own = p.id == c.builder;
            const bool saw = chebyshev(p.pos, c.cell) <= cfg_.perception;
            if (!own && !saw) continue;
            if (own) {
                ++p.counters.collapses_own;
                p.emotion.frustration = clamp01(p.emotion.frustration + 0.2f);
                p.remember(tick_, EpisodeKind::Collapse, Provenance::Lived, 0.5f, -0.3f, kNoAgent,
                           nature_.piece(c.piece).matter, Property::Count, static_cast<float>(c.reason), c.element);
            }
            if (!learns()) continue;
            for (PlacementMemory& m : p.placements)
                if (m.element == c.element && m.label < 0) {
                    m.label = 0;
                    p.stability.learn(m.x, 0.0f, own ? 1.0f : 0.5f, cfg_.model_lr);
                }
            if (!own) ++p.counters.watched;
            if (c.reason == FailReason::Overload) {
                // It broke under that load: a reading of what the support's matter can carry.
                observe(p, c.piece, Property::LoadCapacity, own ? 0.01f : 0.02f, Method::Structure, kNoAgent,
                        Provenance::Lived, clamp01(c.load_kg / kCapacityKg));
            }
        }
        log(people_[std::min<std::size_t>(c.builder, people_.size() - 1)], Act::Place, false,
            std::string("collapse ") + std::string(fail_name(c.reason)) + " " +
                std::string(matter_name(nature_.piece(c.piece).matter)));
    }

    // A tie that held against a wind the piece alone could not have resisted.
    const Environment& env = nature_.env();
    if (env.wind > 0.3f)
        for (const Element& e : structures_.elements()) {
            if (!structures_.tied(e) || e.z == 0 || e.builder >= people_.size()) continue;
            const Piece& pc = nature_.piece(e.piece);
            const float push = wind_push(env, pc, e.orientation, e.z);
            const float alone = pc.props[idx(Property::Mass)] * kMaxPieceKg * 1.5f;
            if (push > alone) record(people_[e.builder], DiscoveryKind::Binding, pc.matter, Property::Count, 0, 0, push - alone, true, {e.id});
        }
}

void Lab::daily() {
    const auto day = static_cast<std::uint32_t>(tick_ / kTicksPerDay);
    for (Individual& p : people_) {
        if (!p.alive) continue;
        // A placement still standing after a day counts as one that works.
        if (learns())
            for (PlacementMemory& m : p.placements)
                if (m.label < 0 && tick_ >= m.placed + kTicksPerDay && structures_.find(m.element)) {
                    m.label = 1;
                    p.stability.learn(m.x, 1.0f, 1.0f, cfg_.model_lr);
                }
        if (p.placements.size() > 200) p.placements.erase(p.placements.begin(), p.placements.begin() + 50);
        // Progress on staying dry or warm: how much less wet or cold the home is than the open, by the person's own model.
        if (p.home.x >= 0) {
            const ShelterFeatures x = perceived_shelter(p, p.home);
            const ShelterFeatures open{1.0f, 0, 1.0f, 0, 0, 0};
            for (Goal& g : p.goals) {
                const bool dry = g.kind == GoalKind::StayDry;
                const float base = dry ? p.shelter.wet(open) : p.shelter.cold(open);
                const float here = dry ? p.shelter.wet(x) : p.shelter.cold(x);
                g.progress = clamp01(base > 1e-3f ? 1.0f - here / base : 0.0f);
            }
        }
        if (p.body.wet < 0.2f && p.body.warmth > 0.5f) drift(p, &Personality::neuroticism, -0.002f);
        p.history.push_back(PersonalitySample{day, p.personality, belief_error(p),
                                              brain_.drift(p.id, mix_seed(seed_, 0xB7A1Full + p.id), kInitScale)});
    }
    // Bridges: a raised flat with no post under it that stood a whole day.
    for (const Element& e : structures_.elements()) {
        if (e.orientation != Orientation::Flat || e.z == 0 || e.layer != 0 || e.builder >= people_.size()) continue;
        if (structures_.at(e.cell, e.z - 1, Orientation::Upright) || tick_ < e.placed + kTicksPerDay) continue;
        record(people_[e.builder], DiscoveryKind::Bridge, nature_.piece(e.piece).matter, Property::Stiffness, 0, 0,
               nature_.piece(e.piece).props[idx(Property::Stiffness)], true, {e.id});
    }
}

void Lab::step() {
    nature_.step(tick_, [this](const Piece& pc) { return structures_.cover_of(nature_, pc.pos); });
    settle_structures();
    for (Individual& p : people_) {
        if (!p.alive) continue;
        body(p);
        if (!p.alive) continue;
        perceive(p);
    }
    for (std::size_t i = 0; i < people_.size(); ++i) {
        Individual& p = people_[i];
        if (!p.alive) continue;
        if (p.busy > 0) {
            --p.busy;
            continue;
        }
        Intent& plan = plans_[i];
        if (!plan.active) {
            close_transition(p);
            plan = decide(p.id);
            plan.active = true;
            open_transition(p, plan.act);
        }
        // Lying down happens on the spot itself; everything else can be done from next to it.
        const bool on_spot = plan.act == Act::Sleep || plan.act == Act::Rest;
        if (on_spot && chebyshev(p.pos, plan.cell) == 1 && nature_.walkable(plan.cell)) {
            p.pos = plan.cell;
            for (std::uint32_t h : p.hands) nature_.piece(h).pos = plan.cell;
        }
        const bool here = (on_spot ? p.pos == plan.cell || !nature_.walkable(plan.cell) : chebyshev(p.pos, plan.cell) <= 1) ||
                          plan.act == Act::Explore || plan.act == Act::Idle;
        if (!here) {
            // A goal that cannot be reached in a few hours is given up.
            if (++plan.walked > 18 || !walk_towards(p, plan.cell)) {
                plan.active = false;
                ++p.counters.failed_acts;
            }
            continue;
        }
        const Intent in = plan;
        plan.active = false;
        if (!execute(p.id, in)) ++p.counters.failed_acts;
    }
    ++tick_;
    if (tick_ % kTicksPerDay == 0) daily();
}

Harm harm_of(const Body& b) {
    Harm h;
    if (b.warmth < 0.2f) h.cold = 0.0025f * (0.2f - b.warmth) / 0.2f + 0.0005f;
    if (b.hunger > 0.95f) h.hunger = 0.003f;
    if (b.thirst > 0.95f) h.thirst = 0.003f;
    return h;
}

void Lab::run_days(int days) {
    const Tick end = tick_ + static_cast<Tick>(std::max(0, days)) * kTicksPerDay;
    while (tick_ < end) step();
}

bool Lab::walk_towards(Individual& p, Vec2i target) {
    if (chebyshev(p.pos, target) <= 1) return true;
    // Breadth-first search over walkable ground to any cell next to the target.
    const int n = nature_.size();
    std::vector<std::int32_t> came(static_cast<std::size_t>(n) * n, -1);
    std::vector<Vec2i> queue{p.pos};
    came[nature_.index(p.pos)] = static_cast<std::int32_t>(nature_.index(p.pos));
    Vec2i goal{-1, -1};
    for (std::size_t head = 0; head < queue.size() && goal.x < 0; ++head) {
        const Vec2i c = queue[head];
        for (int dy = -1; dy <= 1 && goal.x < 0; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                const Vec2i nb{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
                if (!nature_.walkable(nb) || came[nature_.index(nb)] >= 0) continue;
                came[nature_.index(nb)] = static_cast<std::int32_t>(nature_.index(c));
                if (chebyshev(nb, target) <= 1) {
                    goal = nb;
                    break;
                }
                queue.push_back(nb);
            }
    }
    if (goal.x < 0) return false;
    std::vector<Vec2i> path;
    for (Vec2i c = goal; !(c == p.pos);) {
        path.push_back(c);
        const auto from = static_cast<std::size_t>(came[nature_.index(c)]);
        c = Vec2i{static_cast<std::int16_t>(from % n), static_cast<std::int16_t>(from / n)};
    }
    const int steps = std::min(cfg_.walk, static_cast<int>(path.size()));
    p.pos = path[path.size() - static_cast<std::size_t>(steps)];
    for (std::uint32_t h : p.hands) nature_.piece(h).pos = p.pos;
    p.body.energy = clamp01(p.body.energy - 0.0004f * static_cast<float>(steps) * (1.0f + believed_kg(p, Matter::Count)));
    perceive(p);
    return true;
}

}  // namespace ase::genesis
