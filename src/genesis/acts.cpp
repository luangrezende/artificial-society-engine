#include <algorithm>
#include <cmath>
#include <string>

#include "genesis/lab.hpp"

namespace ase::genesis {

namespace {

Method probe_method(Probe probe) {
    switch (probe) {
        case Probe::Bend: return Method::Bend;
        case Probe::Soak: return Method::Soak;
        case Probe::Burn: return Method::Burn;
        case Probe::Load:
        case Probe::Count: break;
    }
    return Method::Load;
}

bool holds(const Individual& p, std::uint32_t piece) {
    return std::find(p.hands.begin(), p.hands.end(), piece) != p.hands.end();
}

void release(Individual& p, std::uint32_t piece) { std::erase(p.hands, piece); }

}  // namespace

float Lab::believed_kg(const Individual& p, Matter m) const {
    if (m == Matter::Count) {
        float kg = 0.0f;
        for (std::uint32_t h : p.hands) kg += nature_.piece(h).props[idx(Property::Mass)] * kMaxPieceKg / 10.0f;
        return kg;
    }
    return p.belief(m, Property::Mass).mean * kMaxPieceKg;
}

ShelterFeatures Lab::perceived_shelter(const Individual& p, Vec2i cell) const {
    ShelterFeatures x{};
    x[0] = 1.0f;
    if (!nature_.inside(cell)) return x;
    float pass = 1.0f;
    float insul = 0.0f;
    int covers = 0;
    for (const Element& e : structures_.elements()) {
        if (!(e.cell == cell) || e.orientation != Orientation::Flat || e.z < 1) continue;
        const Matter m = nature_.piece(e.piece).matter;
        pass *= p.belief(m, Property::Permeability).mean;
        insul = std::max(insul, p.belief(m, Property::Insulation).mean);
        ++covers;
    }
    if (nature_.cell(cell).ground == Ground::Forest && p.map[nature_.index(cell)] == static_cast<std::uint8_t>(Ground::Forest)) {
        pass *= p.belief(Matter::Leaves, Property::Permeability).mean;
        insul = std::max(insul, p.belief(Matter::Leaves, Property::Insulation).mean * 0.6f);
        ++covers;
    }
    int sides = 0;
    for (std::size_t d = 0; d < 4; ++d) {
        const Vec2i nb{static_cast<std::int16_t>(cell.x + kDirStep[d].x), static_cast<std::int16_t>(cell.y + kDirStep[d].y)};
        if (nature_.inside(nb) && structures_.at(nb, 0, Orientation::Upright)) ++sides;
    }
    x[1] = covers > 0 ? 1.0f : 0.0f;
    x[2] = covers > 0 ? pass : 1.0f;
    x[3] = static_cast<float>(sides) / 4.0f;
    x[4] = covers > 0 ? insul : 0.0f;
    x[5] = nature_.fire_near(cell, 2) ? 1.0f : 0.0f;
    return x;
}

StructFeatures Lab::placement_features(const Individual& p, const PlacementView& v, Matter m, Vec2i cell) const {
    StructFeatures x{};
    x[0] = 1.0f;
    x[1] = v.orientation == Orientation::Upright ? 1.0f : 0.0f;
    x[2] = v.orientation == Orientation::Flat && v.z > 0 ? 1.0f : 0.0f;
    x[3] = v.rests_on_upright ? 1.0f : 0.0f;
    x[4] = v.rests_on_flat ? 1.0f : 0.0f;
    x[5] = static_cast<float>(std::min(v.neighbours_level, 2)) / 2.0f;
    x[6] = v.bridges ? 1.0f : 0.0f;
    x[7] = v.bound ? 1.0f : 0.0f;
    // What the person expects the support to carry, against what they believe the support's matter can carry.
    float ratio = 0.0f;
    if (v.z > 0) {
        const Element* support = nullptr;
        if (v.rests_on_flat && v.orientation == Orientation::Flat) support = structures_.at(cell, v.z, Orientation::Flat, 0);
        if (!support && v.rests_on_upright) support = structures_.at(cell, v.z - 1, Orientation::Upright);
        if (!support && v.rests_on_flat) support = structures_.at(cell, v.z, Orientation::Flat, 0);
        for (std::size_t d = 0; !support && d < 4; ++d) {
            const Vec2i nb{static_cast<std::int16_t>(cell.x + kDirStep[d].x), static_cast<std::int16_t>(cell.y + kDirStep[d].y)};
            support = structures_.at(nb, v.z - 1, Orientation::Upright);
        }
        if (support) {
            const float cap = p.belief(nature_.piece(support->piece).matter, Property::LoadCapacity).mean * kCapacityKg;
            ratio = std::min(2.0f, v.load_kg / std::max(cap, 1.0f));
        } else {
            ratio = 2.0f;
        }
    }
    x[8] = ratio / 2.0f;
    x[9] = m < Matter::Count ? p.belief(m, Property::Stiffness).mean : 0.5f;
    x[10] = static_cast<float>(v.z) / static_cast<float>(kMaxLevel);
    return x;
}

Vec2i Lab::nearest_source(const Individual& p, Matter m) const {
    Vec2i best{-1, -1};
    int best_d = 1 << 30;
    const int n = nature_.size();
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * n + x;
            const auto g = static_cast<Ground>(p.map[i]);
            if (g == Ground::Count || !Nature::yields(g, m)) continue;
            const Vec2i c{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            // A plant in sight shows what it has; one out of sight is as bare as when last seen.
            if (m != Matter::Earth) {
                const bool in_sight = chebyshev(c, p.pos) <= cfg_.perception;
                const bool bare = in_sight ? nature_.cell(c).stock == 0 : p.stripped[i] != 0;
                if (bare) continue;
            }
            if (m == Matter::Earth && structures_.at(c, 0, Orientation::Upright)) continue;
            const int d = chebyshev(c, p.pos);
            if (d < best_d) {
                best_d = d;
                best = c;
            }
        }
    return best;
}

std::uint32_t Lab::nearest_loose(const Individual& p, Matter m) const {
    std::uint32_t best = kNoPiece;
    int best_d = cfg_.perception + 1;
    for (const Piece& pc : nature_.pieces()) {
        if (pc.gone || pc.placed || pc.holder != kNoAgent || pc.matter != m || pc.wear >= 0.9f) continue;
        const int d = chebyshev(pc.pos, p.pos);
        if (d < best_d) {
            best_d = d;
            best = pc.id;
        }
    }
    return best;
}

Vec2i Lab::nearest_water_edge(const Individual& p) const {
    Vec2i best{-1, -1};
    int best_d = 1 << 30;
    const int n = nature_.size();
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            if (static_cast<Ground>(p.map[static_cast<std::size_t>(y) * n + x]) != Ground::Water) continue;
            const Vec2i c{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            const int d = chebyshev(c, p.pos);
            if (d < best_d) {
                best_d = d;
                best = c;
            }
        }
    return best;
}

bool Lab::drop_one(Individual& p) {
    if (p.hands.empty()) return false;
    const std::uint32_t h = p.hands.front();
    Piece& pc = nature_.piece(h);
    pc.holder = kNoAgent;
    pc.pos = p.pos;
    release(p, h);
    return true;
}

bool Lab::execute(AgentId a, const Intent& in) {
    Individual& p = people_[a];
    p.act = static_cast<std::uint8_t>(in.act);
    p.busy = 0;
    const Environment& env = nature_.env();
    auto spend = [&](float energy, std::uint16_t ticks) {
        p.body.energy = clamp01(p.body.energy - energy);
        p.busy = ticks > 0 ? static_cast<std::uint16_t>(ticks - 1) : 0;
    };
    auto fail = [&](std::string why) {
        log(p, in.act, false, std::move(why));
        p.emotion.frustration = clamp01(p.emotion.frustration + 0.05f);
        return false;
    };
    switch (in.act) {
        case Act::Idle: spend(0.0f, 1); return true;
        case Act::Explore: {
            const Vec2i t{static_cast<std::int16_t>(std::clamp(p.pos.x + p.rng.range(-10, 10), 0, nature_.size() - 1)),
                          static_cast<std::int16_t>(std::clamp(p.pos.y + p.rng.range(-10, 10), 0, nature_.size() - 1))};
            walk_towards(p, t);
            spend(0.004f, 1);
            return true;
        }
        case Act::Look: {
            if (in.piece == kNoPiece || chebyshev(nature_.piece(in.piece).pos, p.pos) > cfg_.perception) return fail("look: nothing there");
            const Piece& pc = nature_.piece(in.piece);
            observe(p, in.piece, Property::Density, 0.02f, Method::Look);
            observe(p, in.piece, Property::Flexibility, 0.03f, Method::Look);
            const float age_days = static_cast<float>(tick_ - pc.born) / kTicksPerDay;
            if (age_days >= 1.0f) observe(p, in.piece, Property::Durability, 0.02f, Method::Look);
            spend(0.001f, 1);
            log(p, in.act, true, "look " + std::string(matter_name(pc.matter)));
            return true;
        }
        case Act::Separate: {
            if (p.hands.size() >= 2) drop_one(p);
            const auto got = nature_.separate(in.cell, in.matter, p.id, tick_);
            if (!got) return fail("separate: " + std::string(matter_name(in.matter)) + " not here");
            p.hands.push_back(*got);
            observe(p, *got, Property::Mass, 0.0005f, Method::Heft);
            observe(p, *got, Property::Density, 0.01f, Method::Heft);
            spend(in.matter == Matter::Earth || in.matter == Matter::Stone ? 0.02f : 0.01f, in.matter == Matter::Food ? 1 : 2);
            log(p, in.act, true, "separate " + std::string(matter_name(in.matter)));
            return true;
        }
        case Act::Pick: {
            Piece& pc = nature_.piece(in.piece);
            if (pc.gone || pc.placed || pc.holder != kNoAgent || chebyshev(pc.pos, p.pos) > 1) return fail("pick: not free");
            if (p.hands.size() >= 2) drop_one(p);
            pc.holder = p.id;
            p.hands.push_back(pc.id);
            observe(p, pc.id, Property::Mass, 0.0005f, Method::Heft);
            spend(0.002f, 1);
            return true;
        }
        case Act::Drop: {
            if (!drop_one(p)) return fail("drop: empty hands");
            spend(0.0f, 1);
            return true;
        }
        case Act::Place: {
            if (!holds(p, in.piece)) return fail("place: not holding it");
            const Piece& pc = nature_.piece(in.piece);
            const float kg = pc.props[idx(Property::Mass)] * kMaxPieceKg;
            PlacementView v = structures_.view(nature_, in.cell, in.z, in.orientation, kg);
            v.bound = in.piece2 != kNoPiece;
            const auto el = structures_.place(nature_, in.piece, in.cell, in.z, in.orientation, p.id, tick_);
            if (!el) return fail("place: slot taken");
            release(p, in.piece);
            bool tied = false;
            if (in.piece2 != kNoPiece && holds(p, in.piece2)) {
                // Tie it to whatever it rests on or leans against.
                std::uint32_t partner = 0xFFFFFFFFu;
                for (const Element& e : structures_.elements())
                    if (e.id != *el && chebyshev(e.cell, in.cell) <= 1 && std::abs(static_cast<int>(e.z) - in.z) <= 1 &&
                        (partner == 0xFFFFFFFFu || chebyshev(e.cell, in.cell) == 0)) partner = e.id;
                if (partner != 0xFFFFFFFFu && structures_.bind(nature_, *el, partner, in.piece2)) {
                    release(p, in.piece2);
                    tied = true;
                    ++p.counters.binds;
                }
            }
            ++p.counters.placements;
            // The builder and anyone watching keep how it looked to them, to learn from what happens to it.
            for (Individual& w : people_) {
                if (!w.alive || (w.id != p.id && chebyshev(w.pos, in.cell) > cfg_.perception)) continue;
                PlacementView wv = v;
                wv.bound = tied;
                w.placements.push_back(PlacementMemory{*el, placement_features(w, wv, pc.matter, in.cell), tick_, -1, p.id});
            }
            settle_structures();
            const bool stood = structures_.find(*el) != nullptr;
            if (stood && learns())
                for (Individual& w : people_)
                    for (PlacementMemory& m : w.placements)
                        if (m.element == *el && m.label < 0) w.stability.learn(m.x, 1.0f, 0.3f, cfg_.model_lr);
            spend(0.01f + kg * 0.001f, 1);
            log(p, in.act, stood,
                std::string(stood ? "placed " : "fell ") + std::string(matter_name(pc.matter)) + " " +
                    std::string(orientation_name(in.orientation)) + " z" + std::to_string(in.z) + (tied ? " tied" : ""));
            return true;
        }
        case Act::Bind: {
            if (!holds(p, in.piece)) return fail("bind: no fibre in hand");
            if (!structures_.bind(nature_, in.element, in.element2, in.piece)) return fail("bind: cannot tie these");
            release(p, in.piece);
            ++p.counters.binds;
            spend(0.005f, 1);
            log(p, in.act, true, "tied");
            return true;
        }
        case Act::Test: {
            if (!holds(p, in.piece)) return fail("test: not holding it");
            Piece& pc = nature_.piece(in.piece);
            const Matter m = pc.matter;
            auto hypothesise = [&](Property q) {
                MatterHypothesis h;
                h.id = p.new_id();
                h.formed = tick_;
                h.matter = m;
                h.property = q;
                h.predicted = p.belief(m, q).mean;
                h.predicted_sd = std::sqrt(p.belief(m, q).var);
                p.hypotheses.push_back(h);
                return p.hypotheses.size() - 1;
            };
            auto resolve = [&](std::size_t hi) {
                MatterHypothesis& h = p.hypotheses[hi];
                const Evidence& e = p.evidence.back();
                h.observed = e.value;
                h.evidence = e.id;
                h.resolved = tick_;
                const bool held = std::abs(e.value - h.predicted) <= 2.0f * h.predicted_sd + 0.05f;
                h.state = held ? HypothesisState::Supported : HypothesisState::Refuted;
                p.remember(tick_, held ? EpisodeKind::HypothesisHeld : EpisodeKind::ChangedMind, Provenance::Lived,
                           held ? 0.3f : 0.55f, held ? 0.2f : 0.1f, kNoAgent, h.matter, h.property, e.value, h.id);
                if (held) drift(p, &Personality::conscientiousness, 0.002f);
                if (p.hypotheses.size() > 300) p.hypotheses.erase(p.hypotheses.begin(), p.hypotheses.begin() + 50);
            };
            std::vector<Individual*> watchers;
            if (in.other != kNoAgent && cfg_.social)
                for (Individual* o : near(p, cfg_.perception)) watchers.push_back(o);
            auto test = [&](Property q, float noise) {
                const std::size_t hi = hypothesise(q);
                observe(p, pc.id, q, noise, probe_method(in.probe));
                resolve(hi);
                for (Individual* o : watchers) {
                    observe(*o, pc.id, q, noise * 2.0f, Method::Watched, p.id, Provenance::Lived);
                    ++o->counters.watched;
                }
            };
            switch (in.probe) {
                case Probe::Bend:
                    test(Property::Flexibility, 0.003f);
                    test(Property::Stiffness, 0.006f);
                    test(Property::Strength, 0.01f);
                    if (pc.props[idx(Property::Strength)] < 0.3f && pc.props[idx(Property::Flexibility)] < 0.5f) pc.wear = 1.0f;
                    break;
                case Probe::Soak:
                    if (!nature_.near_water(p.pos)) return fail("soak: no water");
                    test(Property::Permeability, 0.004f);
                    pc.wet = 1.0f;
                    break;
                case Probe::Burn: {
                    Fire* f = nullptr;
                    for (Fire& x : nature_.fires())
                        if (x.fuel_hours > 0.0f && chebyshev(x.pos, p.pos) <= 1) f = &x;
                    if (!f) return fail("burn: no fire");
                    test(Property::Combustibility, 0.003f);
                    const float c = wetted(pc.props, pc.wet)[idx(Property::Combustibility)];
                    if (c > 0.5f) {
                        f->fuel_hours += c * pc.props[idx(Property::Mass)] * 16.0f;
                        pc.gone = true;
                        release(p, pc.id);
                    }
                    break;
                }
                case Probe::Load: {
                    if (in.piece2 == kNoPiece || !holds(p, in.piece2)) return fail("load: needs a second piece");
                    const Piece& weight = nature_.piece(in.piece2);
                    const float kg = weight.props[idx(Property::Mass)] * kMaxPieceKg;
                    test(Property::LoadCapacity, 0.01f);
                    if (kg > pc.props[idx(Property::LoadCapacity)] * kCapacityKg) pc.wear = std::min(1.0f, pc.wear + 0.5f);
                    break;
                }
                case Probe::Count: return fail("test: no probe");
            }
            ++p.counters.experiments;
            if (!watchers.empty()) ++p.counters.demonstrated;
            spend(0.006f, 1);
            log(p, in.act, true, std::string(probe_name(in.probe)) + " " + std::string(matter_name(m)));
            return true;
        }
        case Act::Kindle: {
            if (p.hands.size() < 2) return fail("kindle: needs two pieces");
            const Piece& a1 = nature_.piece(p.hands[0]);
            const Piece& a2 = nature_.piece(p.hands[1]);
            const float c1 = wetted(a1.props, a1.wet)[idx(Property::Combustibility)];
            const float c2 = wetted(a2.props, a2.wet)[idx(Property::Combustibility)];
            const float chance = c1 * c2 * 0.25f * (env.raining() ? 0.2f : 1.0f) * (1.0f - 0.5f * env.wind);
            spend(0.03f, 2);
            if (!p.rng.chance(chance)) return fail("kindle: no flame");
            Fire f;
            f.pos = p.pos;
            f.lit_by = p.id;
            f.lit = tick_;
            f.fuel_hours = (c1 * a1.props[idx(Property::Mass)] + c2 * a2.props[idx(Property::Mass)]) * 16.0f;
            for (std::uint32_t h : p.hands) nature_.piece(h).gone = true;
            p.hands.clear();
            nature_.fires().push_back(f);
            ++p.counters.fires;
            p.remember(tick_, EpisodeKind::Fire, Provenance::Lived, 0.8f, 0.6f);
            record(p, DiscoveryKind::Fire, a1.matter, Property::Combustibility, 0, 0, f.fuel_hours, true);
            log(p, in.act, true, "fire");
            return true;
        }
        case Act::Mix: {
            if (p.hands.size() < 2) return fail("mix: needs two pieces");
            if (!nature_.near_water(p.pos)) return fail("mix: needs water to work it");
            const std::uint32_t id1 = p.hands[0], id2 = p.hands[1];
            if (nature_.piece(id1).matter == nature_.piece(id2).matter) return fail("mix: same matter");
            const Properties pa = nature_.piece(id1).props, pb = nature_.piece(id2).props;
            const Properties props = mix(pa, pb);
            const float before = std::min(pa[idx(Property::Permeability)], pb[idx(Property::Permeability)]);
            // make_piece may move every piece: take references only after it.
            const std::uint32_t made = nature_.make_piece(Matter::Composite, props, p.pos, tick_);
            Piece& out = nature_.piece(made);
            out.parts = {id1, id2};
            out.holder = p.id;
            nature_.piece(id1).gone = nature_.piece(id2).gone = true;
            p.hands.clear();
            p.hands.push_back(made);
            observe(p, made, Property::Mass, 0.0005f, Method::Heft);
            ++p.counters.mixes;
            p.remember(tick_, EpisodeKind::Mixed, Provenance::Lived, 0.5f, 0.3f);
            record(p, DiscoveryKind::Mixture, Matter::Composite, Property::Permeability, 0, 0,
                   before - props[idx(Property::Permeability)], true);
            spend(0.02f, 3);
            log(p, in.act, true, "mixed");
            return true;
        }
        case Act::Eat: {
            auto it = std::find_if(p.hands.begin(), p.hands.end(),
                                   [&](std::uint32_t h) { return nature_.piece(h).matter == Matter::Food; });
            if (it == p.hands.end()) return fail("eat: no food");
            Piece& pc = nature_.piece(*it);
            pc.gone = true;
            p.hands.erase(it);
            p.body.hunger = clamp01(p.body.hunger - 0.35f);
            ++p.counters.eaten;
            spend(0.0f, 1);
            return true;
        }
        case Act::Drink: {
            if (!nature_.near_water(p.pos)) return fail("drink: no water");
            p.body.thirst = 0.0f;
            spend(0.0f, 1);
            return true;
        }
        case Act::Rest: spend(0.0f, 3); return true;
        case Act::Sleep: {
            if (p.home.x < 0 || chebyshev(p.home, p.pos) > 1) p.home = p.pos;
            const auto ticks = static_cast<std::uint16_t>(std::clamp(static_cast<int>((1.0f - p.body.energy) * 42.0f), 6, 54));
            spend(0.0f, ticks);
            return true;
        }
        case Act::Tell: {
            if (!cfg_.social || in.other == kNoAgent || in.other >= people_.size()) return fail("tell: nobody");
            Individual& o = people_[in.other];
            if (!o.alive || chebyshev(o.pos, p.pos) > 4) return fail("tell: too far");
            const Belief& b = p.belief(in.matter, in.property);
            TrustIn& heard_from = o.trust_in(p.id);
            Evidence ev;
            ev.id = o.new_id();
            ev.tick = tick_;
            ev.matter = in.matter;
            ev.property = in.property;
            ev.value = b.mean;
            ev.noise = b.var + 0.01f + (1.0f - heard_from.trust()) * 0.15f;
            ev.method = Method::Told;
            ev.provenance = Provenance::Told;
            ev.source = p.id;
            o.evidence.push_back(ev);
            if (learns()) {
                o.info_gain += update_belief(o.belief(in.matter, in.property), ev.value, ev.noise, Provenance::Told, tick_);
                after_belief(o, in.matter, in.property, ev.id);
            }
            o.remember(tick_, EpisodeKind::ToldBy, Provenance::Told, 0.25f, 0.1f, p.id, in.matter, in.property, b.mean);
            mark_told(p.trust_in(o.id), in.matter, in.property);
            ++p.counters.told;
            ++o.counters.heard;
            p.social_gain += 0.2f;
            o.social_gain += 0.1f;
            drift(p, &Personality::extraversion, 0.002f);
            spend(0.002f, 1);
            log(p, in.act, true, "tell " + o.name + " " + std::string(matter_name(in.matter)) + "." + std::string(property_name(in.property)));
            return true;
        }
        case Act::Teach: {
            if (!cfg_.social || in.other == kNoAgent || in.other >= people_.size()) return fail("teach: nobody");
            Individual& o = people_[in.other];
            if (!o.alive || chebyshev(o.pos, p.pos) > 4) return fail("teach: too far");
            int shown = 0;
            const float trust = o.trust_in(p.id).trust();
            for (auto it = p.placements.rbegin(); it != p.placements.rend() && shown < 4; ++it) {
                if (it->label < 0) continue;
                if (learns()) o.stability.learn(it->x, static_cast<float>(it->label), 0.5f * trust, cfg_.model_lr);
                ++shown;
            }
            if (shown == 0) return fail("teach: nothing learned yet");
            ++p.trust_in(o.id).taught;
            ++p.counters.taught;
            p.social_gain += 0.3f;
            o.remember(tick_, EpisodeKind::Taught, Provenance::Told, 0.4f, 0.2f, p.id);
            spend(0.004f, 2);
            log(p, in.act, true, "teach " + o.name);
            return true;
        }
        case Act::Demonstrate: {
            // A test done in front of someone: the same act, watched.
            Intent t = in;
            t.act = Act::Test;
            return execute(a, t);
        }
        case Act::Count: break;
    }
    return fail("unknown act");
}

}  // namespace ase::genesis
