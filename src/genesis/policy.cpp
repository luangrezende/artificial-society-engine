#include <algorithm>
#include <cmath>

#include "genesis/lab.hpp"

namespace ase::genesis {

namespace {

constexpr float kTdClip = 2.0f;
constexpr float kWeightClip = 4.0f;
constexpr std::array<Matter, 5> kBuildMatter{Matter::Wood, Matter::Stone, Matter::Earth, Matter::Leaves, Matter::Fiber};

float matter_uncertainty(const Individual& p, Matter m) {
    float s = 0.0f;
    for (const Belief& b : p.beliefs[idx(m)]) s += b.var;
    return s / static_cast<float>(kPropertyCount) / kPriorVar;  // 1 = knows nothing, ~0 = knows it well
}

bool has_goal(const Individual& p, GoalKind k, float* progress = nullptr) {
    for (const Goal& g : p.goals)
        if (g.kind == k) {
            if (progress) *progress = g.progress;
            return true;
        }
    return false;
}

Vec2i offset(Vec2i c, int dx, int dy) { return {static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)}; }

}  // namespace

BrainInput Lab::brain_input(const Individual& p, Act act) const {
    BrainInput x{};
    const Body& b = p.body;
    const Environment& env = nature_.env();
    std::size_t i = 0;
    x[i++] = b.hunger;
    x[i++] = b.thirst;
    x[i++] = 1.0f - b.energy;
    x[i++] = 1.0f - b.warmth;
    x[i++] = b.wet;
    x[i++] = 1.0f - b.health;
    x[i++] = env.raining() ? 1.0f : 0.0f;
    x[i++] = env.wind;
    x[i++] = daylight(tick_) ? 1.0f : 0.0f;
    x[i++] = static_cast<float>(p.hands.size()) / 2.0f;
    x[i++] = p.home.x >= 0 ? clamp01(p.shelter.wet(perceived_shelter(p, p.home))) : 1.0f;
    x[i++] = mean_belief_var(p) / kPriorVar;
    int others = 0;
    for (const Individual& o : people_)
        if (o.alive && o.id != p.id && chebyshev(o.pos, p.pos) <= 4) ++others;
    x[i++] = std::min(1.0f, others / 3.0f);
    x[i++] = nature_.fire_near(p.pos, 3) ? 1.0f : 0.0f;
    x[i++] = has_goal(p, GoalKind::StayDry) ? 1.0f : 0.0f;
    x[i++] = has_goal(p, GoalKind::StayWarm) ? 1.0f : 0.0f;
    x[i++] = p.emotion.fear;
    x[i++] = p.emotion.frustration;
    x[kStateFeatures + static_cast<std::size_t>(act)] = 1.0f;
    return x;
}

void Lab::open_transition(Individual& p, Act act) {
    p.pending_x = brain_input(p, act);
    p.pending = true;
    p.pending_wellbeing = wellbeing(p);
    p.pending_act = static_cast<std::uint8_t>(act);
    p.info_gain = 0.0f;
    p.social_gain = 0.0f;
}

void Lab::close_transition(Individual& p) {
    if (!p.pending) return;
    p.pending = false;
    if (!learns()) return;
    // Each person values outcomes with their own weights: the body, what they came to know, being with others.
    const float r = (wellbeing(p) - p.pending_wellbeing) + p.values.knowledge * p.info_gain * 4.0f +
                    p.values.belonging * p.social_gain;
    float next = -1e9f;
    for (std::size_t a = 0; a < kActCount; ++a) next = std::max(next, brain_.forward(p.id, brain_input(p, static_cast<Act>(a))));
    brain_.train(p.id, p.pending_x, r + cfg_.gamma * next, cfg_.brain_lr, kTdClip, kWeightClip);
}

Intent Lab::decide(AgentId a) {
    Individual& p = people_[a];
    std::vector<Intent> opts;
    auto add = [&](Intent in, float score) {
        in.score = score;
        opts.push_back(in);
    };
    const Environment& env = nature_.env();
    const Body& b = p.body;
    const bool day = daylight(tick_);

    // A need with no known way to meet it makes a person search.
    float search = 0.0f;
    if (nature_.near_water(p.pos)) add(Intent{.act = Act::Drink, .cell = p.pos}, b.thirst * 2.2f);
    else if (b.thirst > 0.3f) {
        const Vec2i w = nearest_water_edge(p);
        if (w.x >= 0) add(Intent{.act = Act::Drink, .cell = w}, b.thirst * 2.0f);
        else search = std::max(search, b.thirst * 1.8f);
    }
    const bool food = std::any_of(p.hands.begin(), p.hands.end(), [&](std::uint32_t h) { return nature_.piece(h).matter == Matter::Food; });
    if (food) add(Intent{.act = Act::Eat, .cell = p.pos}, b.hunger * 2.2f);
    else if (b.hunger > 0.3f) {
        const std::uint32_t loose = nearest_loose(p, Matter::Food);
        if (loose != kNoPiece) add(Intent{.act = Act::Pick, .cell = nature_.piece(loose).pos, .piece = loose}, b.hunger * 1.7f);
        else {
            const Vec2i src = nearest_source(p, Matter::Food);
            if (src.x >= 0) add(Intent{.act = Act::Separate, .cell = src, .matter = Matter::Food}, b.hunger * 1.6f);
            else search = std::max(search, b.hunger * 1.5f);
        }
    }

    // Where to lie down: the known spot the person expects to keep them driest and warmest, home preferred.
    auto spot_cost = [&](Vec2i c) {
        const ShelterFeatures x = perceived_shelter(p, c);
        return p.shelter.wet(x) * p.values.safety + p.shelter.cold(x) * p.values.comfort;
    };
    Vec2i spot = p.home.x >= 0 ? p.home : p.pos;
    float spot_c = spot_cost(spot) - 0.05f;
    for (const Element& e : structures_.elements()) {
        if (e.orientation != Orientation::Flat || e.z < 1 || chebyshev(e.cell, p.pos) > 12) continue;
        bool taken = false;
        for (const Individual& o : people_)
            if (o.id != p.id && o.alive && o.pos == e.cell && static_cast<Act>(o.act) == Act::Sleep && o.busy > 0) taken = true;
        if (taken) continue;
        const float c = spot_cost(e.cell);
        if (c < spot_c) {
            spot_c = c;
            spot = e.cell;
        }
    }
    // Trees one has seen nearby are places too.
    const int n = nature_.size();
    for (int dy = -8; dy <= 8; ++dy)
        for (int dx = -8; dx <= 8; ++dx) {
            const Vec2i c = offset(p.pos, dx, dy);
            if (!nature_.inside(c) || p.map[static_cast<std::size_t>(c.y) * n + c.x] != static_cast<std::uint8_t>(Ground::Forest)) continue;
            const float cost = spot_cost(c) + 0.002f * static_cast<float>(chebyshev(c, p.pos));
            if (cost < spot_c) {
                spot_c = cost;
                spot = c;
            }
        }
    add(Intent{.act = Act::Sleep, .cell = spot}, day ? (1.0f - b.energy) * 1.4f - 0.3f : 1.2f + (1.0f - b.energy));
    if (env.raining() && b.wet > 0.15f)
        add(Intent{.act = Act::Rest, .cell = spot}, p.values.safety * (b.wet + 0.3f) * (spot_c < spot_cost(p.pos) - 0.05f ? 2.0f : 0.4f));
    add(Intent{.act = Act::Rest, .cell = p.pos}, 0.05f + (1.0f - b.energy) * 0.4f);

    if (day && !(env.raining() && env.wind > 0.6f)) {
        if (cfg_.arm == Arm::Recipe) add_recipe_options(p, opts);
        else add_build_options(p, opts);
    }
    if (day) add_test_options(p, opts);
    if (day && cfg_.social) add_social_options(p, opts);

    // Rubbing two pieces together by a cold person who expects them to burn.
    if (p.hands.size() == 2 && b.warmth < 0.6f) {
        float comb = 0.0f;
        for (std::uint32_t h : p.hands) comb += p.belief(nature_.piece(h).matter, Property::Combustibility).mean * 0.5f;
        add(Intent{.act = Act::Kindle, .cell = p.pos}, (1.0f - b.warmth) * p.values.comfort * comb * 1.2f + p.personality.openness * 0.05f);
    }
    if (p.hands.size() == 2 && nature_.piece(p.hands[0]).matter != nature_.piece(p.hands[1]).matter) {
        const Vec2i w = nature_.near_water(p.pos) ? p.pos : nearest_water_edge(p);
        if (w.x >= 0)
            add(Intent{.act = Act::Mix, .cell = w},
                p.personality.openness * p.values.knowledge * 0.25f * matter_uncertainty(p, Matter::Composite));
    }
    int unknown = 0;
    for (std::uint8_t g : p.map) unknown += g == static_cast<std::uint8_t>(Ground::Count);
    add(Intent{.act = Act::Explore, .cell = p.pos},
        search + 0.05f + p.personality.openness * 0.3f * static_cast<float>(unknown) / static_cast<float>(p.map.size()));

    // Innate drives plus what this person's own network has come to expect, plus noise.
    Intent best;
    float best_s = -1e9f;
    for (const Intent& in : opts) {
        const float q = brain_.forward(p.id, brain_input(p, in.act));
        float u = std::max(p.rng.unit(), 1e-6f);
        const float noise = -std::log(-std::log(u)) * cfg_.temperature;
        const float s = in.score + cfg_.influence * q + noise;
        if (s > best_s) {
            best_s = s;
            best = in;
        }
    }
    ++p.counters.decisions;
    return best;
}

void Lab::add_build_options(Individual& p, std::vector<Intent>& out) {
    float dry_progress = 0.0f, warm_progress = 0.0f;
    const bool dry = has_goal(p, GoalKind::StayDry, &dry_progress);
    const bool warm = has_goal(p, GoalKind::StayWarm, &warm_progress);
    const float drive = 0.15f * p.personality.openness + (dry ? p.values.safety * (1.0f - dry_progress) : 0.0f) +
                        (warm ? 0.5f * p.values.comfort * (1.0f - warm_progress) : 0.0f);
    if (drive < 0.05f) return;
    const Vec2i home = p.home.x >= 0 ? p.home : p.pos;
    const ShelterFeatures before = perceived_shelter(p, home);
    const float wet_b = p.shelter.wet(before), cold_b = p.shelter.cold(before);
    std::array<Vec2i, 5> cells{home, offset(home, 0, -1), offset(home, 1, 0), offset(home, 0, 1), offset(home, -1, 0)};
    const bool has_fiber = std::any_of(p.hands.begin(), p.hands.end(), [&](std::uint32_t h) { return nature_.piece(h).matter == Matter::Fiber; });

    struct Best {
        float value = 0.0f;
        Intent in{};
    };
    // Value of placing one piece of matter m, judged with the person's own beliefs and models only.
    auto evaluate = [&](Matter m, std::uint32_t piece, bool can_tie) {
        Best best;
        for (const Vec2i c : cells) {
            if (!nature_.walkable(c)) continue;
            for (int o = 0; o < 2; ++o) {
                const auto orient = static_cast<Orientation>(o);
                for (int z = 0; z <= 2; ++z) {
                    if (!structures_.slot_free(nature_, c, z, orient)) continue;
                    if (orient == Orientation::Upright && z > 0 && !structures_.at(c, z - 1, Orientation::Upright)) continue;
                    if (orient == Orientation::Flat && z == 0) continue;
                    if (orient == Orientation::Upright && z > 1) continue;
                    for (int tie = 0; tie <= (can_tie ? 1 : 0); ++tie) {
                        PlacementView v = structures_.view(nature_, c, z, orient, believed_kg(p, m));
                        v.bound = tie == 1;
                        const float ps = p.stability.predict(placement_features(p, v, m, c));
                        ShelterFeatures after = before;
                        if (c == home && orient == Orientation::Flat && z >= 1) {
                            after[1] = 1.0f;
                            after[2] = before[2] * p.belief(m, Property::Permeability).mean;
                            after[4] = std::max(before[4], p.belief(m, Property::Insulation).mean);
                        } else if (!(c == home) && orient == Orientation::Upright && z == 0) {
                            after[3] = std::min(1.0f, before[3] + 0.25f);
                        }
                        const float gain = (wet_b - p.shelter.wet(after)) * p.values.safety +
                                           (cold_b - p.shelter.cold(after)) * p.values.comfort * 0.6f;
                        const float value = drive * ps * gain * 3.0f + p.personality.openness * 0.25f * ps * (1.0f - ps);
                        if (value > best.value) {
                            best.value = value;
                            best.in = Intent{.act = Act::Place, .cell = c, .piece = piece, .matter = m, .z = z, .orientation = orient};
                            best.in.piece2 = kNoPiece;
                            if (tie == 1)
                                for (std::uint32_t h : p.hands)
                                    if (h != piece && nature_.piece(h).matter == Matter::Fiber) best.in.piece2 = h;
                        }
                    }
                }
            }
        }
        return best;
    };

    for (std::uint32_t h : p.hands) {
        const Matter m = nature_.piece(h).matter;
        if (m == Matter::Food) continue;
        Best b = evaluate(m, h, has_fiber && m != Matter::Fiber);
        if (b.value > 0.0f) {
            b.in.score = b.value;
            out.push_back(b.in);
        }
    }
    if (p.hands.size() >= 2) return;
    // What to fetch: the matter whose best placement this person values most, plus curiosity about unknown matter.
    Matter pick = Matter::Count;
    float pick_v = 0.0f;
    // Fibre is worth what tying is expected to add to the best placement of something else.
    float tie_gain = 0.0f;
    for (const Matter m : kBuildMatter)
        if (m != Matter::Fiber) tie_gain = std::max(tie_gain, evaluate(m, kNoPiece, true).value - evaluate(m, kNoPiece, false).value);
    for (const Matter m : kBuildMatter) {
        float v = m == Matter::Fiber ? (has_fiber ? 0.0f : tie_gain) : evaluate(m, kNoPiece, has_fiber).value;
        v += p.personality.openness * p.values.knowledge * 0.12f * matter_uncertainty(p, m);
        if (v > pick_v) {
            pick_v = v;
            pick = m;
        }
    }
    if (pick == Matter::Count) return;
    const std::uint32_t loose = nearest_loose(p, pick);
    if (loose != kNoPiece) {
        out.push_back(Intent{.act = Act::Pick, .cell = nature_.piece(loose).pos, .piece = loose, .matter = pick, .score = pick_v * 0.9f});
        return;
    }
    const Vec2i src = nearest_source(p, pick);
    if (src.x >= 0)
        out.push_back(Intent{.act = Act::Separate, .cell = src, .matter = pick,
                             .score = pick_v * 0.8f - 0.004f * static_cast<float>(chebyshev(src, p.pos))});
}

void Lab::add_recipe_options(Individual& p, std::vector<Intent>& out) {
    // The known design: two posts, a beam across, a leaf thatch weighed down by a stone, two side walls.
    if (p.home.x < 0) p.home = p.pos;
    const Vec2i h = p.home;
    struct Step {
        Vec2i cell;
        int z;
        Orientation o;
        Matter m;
        int flats;  // for roof layers: how many flats the slot must hold after this step
    };
    const std::array<Step, 7> steps{{{offset(h, -1, 0), 0, Orientation::Upright, Matter::Wood, 0},
                                     {offset(h, 1, 0), 0, Orientation::Upright, Matter::Wood, 0},
                                     {h, 1, Orientation::Flat, Matter::Wood, 1},
                                     {h, 1, Orientation::Flat, Matter::Leaves, 2},
                                     {h, 1, Orientation::Flat, Matter::Stone, 3},
                                     {offset(h, 0, -1), 0, Orientation::Upright, Matter::Stone, 0},
                                     {offset(h, 0, 1), 0, Orientation::Upright, Matter::Stone, 0}}};
    for (const Step& s : steps) {
        if (!nature_.walkable(s.cell)) continue;
        bool done = false;
        if (s.o == Orientation::Upright) done = structures_.at(s.cell, s.z, s.o) != nullptr;
        else {
            int flats = 0;
            for (const Element& e : structures_.elements())
                if (e.cell == s.cell && e.z == s.z && e.orientation == Orientation::Flat) ++flats;
            done = flats >= s.flats;
        }
        if (done) continue;
        const float score = 0.4f + p.values.safety * 0.5f;
        for (std::uint32_t piece : p.hands)
            if (nature_.piece(piece).matter == s.m) {
                out.push_back(Intent{.act = Act::Place, .cell = s.cell, .piece = piece, .matter = s.m, .z = s.z,
                                     .orientation = s.o, .score = score});
                return;
            }
        const std::uint32_t loose = nearest_loose(p, s.m);
        if (loose != kNoPiece) {
            out.push_back(Intent{.act = Act::Pick, .cell = nature_.piece(loose).pos, .piece = loose, .matter = s.m, .score = score * 0.9f});
            return;
        }
        const Vec2i src = nearest_source(p, s.m);
        if (src.x >= 0) out.push_back(Intent{.act = Act::Separate, .cell = src, .matter = s.m, .score = score * 0.85f});
        return;
    }
}

void Lab::add_test_options(Individual& p, std::vector<Intent>& out) {
    const float curious = p.personality.openness * p.values.knowledge;
    Individual* watcher = nullptr;
    for (Individual* o : near(p, 3)) {
        watcher = o;
        break;
    }
    for (std::size_t k = 0; k < p.hands.size(); ++k) {
        const std::uint32_t h = p.hands[k];
        const Matter m = nature_.piece(h).matter;
        auto var = [&](Property q) { return p.belief(m, q).var / kPriorVar; };
        struct Option {
            Probe probe;
            float unknown;
            Vec2i cell;
            bool ok;
        };
        const Vec2i water = nature_.near_water(p.pos) ? p.pos : nearest_water_edge(p);
        const Fire* fire = nature_.fire_near(p.pos, 12);
        const std::array<Option, 4> probes{{
            {Probe::Bend, (var(Property::Flexibility) + var(Property::Stiffness) + var(Property::Strength)) / 3.0f, p.pos, true},
            {Probe::Soak, var(Property::Permeability), water, water.x >= 0},
            {Probe::Burn, var(Property::Combustibility), fire ? fire->pos : p.pos, fire != nullptr},
            {Probe::Load, var(Property::LoadCapacity), p.pos, p.hands.size() == 2},
        }};
        for (const Option& o : probes) {
            if (!o.ok || o.unknown < 0.05f) continue;
            Intent in{.act = Act::Test, .cell = o.cell, .piece = h, .matter = m, .probe = o.probe};
            if (o.probe == Probe::Load) in.piece2 = p.hands[1 - k];
            float score = curious * 0.7f * o.unknown;
            if (watcher && cfg_.social && p.personality.extraversion > 0.4f) {
                in.act = Act::Demonstrate;
                in.other = watcher->id;
                score *= 1.0f + 0.5f * p.personality.extraversion;
            }
            in.score = score;
            out.push_back(in);
        }
    }
    // A look at a piece nearby costs little and says something about its density, flexibility and wear.
    std::uint32_t target = kNoPiece;
    float target_v = 0.0f;
    for (const Piece& pc : nature_.pieces()) {
        if (pc.gone || pc.holder != kNoAgent || chebyshev(pc.pos, p.pos) > 3) continue;
        const float v = (p.belief(pc.matter, Property::Density).var + p.belief(pc.matter, Property::Flexibility).var +
                         p.belief(pc.matter, Property::Durability).var) / (3.0f * kPriorVar);
        if (v > target_v) {
            target_v = v;
            target = pc.id;
        }
    }
    if (target != kNoPiece && target_v > 0.1f)
        out.push_back(Intent{.act = Act::Look, .cell = nature_.piece(target).pos, .piece = target, .score = curious * 0.3f * target_v});
}

void Lab::add_social_options(Individual& p, std::vector<Intent>& out) {
    const auto others = near(p, 4);
    if (others.empty()) return;
    const float sociable = p.personality.extraversion * p.personality.agreeableness * p.values.belonging;
    int asked = 0;
    for (Individual* o : others) {
        if (++asked > 3) break;
        TrustIn& t = p.trust_in(o->id);
        Matter bm = Matter::Count;
        Property bq = Property::Count;
        float best = 0.0f;
        for (std::size_t m = 0; m < kMatterCount; ++m)
            for (std::size_t q = 0; q < kPropertyCount; ++q) {
                const Belief& bel = p.beliefs[m][q];
                if (bel.n < 2 || bel.var > 0.02f || told_before(t, static_cast<Matter>(m), static_cast<Property>(q))) continue;
                const float conf = 1.0f - bel.var / kPriorVar;
                if (conf > best) {
                    best = conf;
                    bm = static_cast<Matter>(m);
                    bq = static_cast<Property>(q);
                }
            }
        if (bm != Matter::Count)
            out.push_back(Intent{.act = Act::Tell, .cell = o->pos, .matter = bm, .property = bq, .other = o->id, .score = sociable * 0.8f * best});
        int labelled = 0;
        for (const PlacementMemory& m : p.placements) labelled += m.label >= 0 ? 1 : 0;
        if (labelled >= 3 && t.taught < 3)
            out.push_back(Intent{.act = Act::Teach, .cell = o->pos, .other = o->id,
                                 .score = p.personality.agreeableness * p.values.belonging * 0.5f});
    }
}

}  // namespace ase::genesis
