#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include "genesis/lab.hpp"

namespace ase {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Vec2i, x, y)
}

namespace ase::genesis {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Cell, ground, stock, stock_max)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Piece, id, matter, props, pos, holder, placed, gone, wet, wear, born, parts)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Fire, pos, fuel_hours, lit_by, lit)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Element, id, piece, cell, z, orientation, layer, bound_to, binding, builder, placed)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Belief, mean, var, n, provenance, first, last)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Evidence, id, tick, piece, matter, property, value, noise, method, provenance, source, checked)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(StabilityModel, w, updates, loss_ema)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ShelterModel, w_wet, w_cold, updates, wet_err_ema, cold_err_ema)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PlacementMemory, element, x, placed, label, builder)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Personality, openness, conscientiousness, extraversion, agreeableness, neuroticism)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Values, safety, comfort, knowledge, belonging)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Body, hunger, thirst, energy, warmth, wet, health)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Emotion, valence, arousal, fear, joy, frustration)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Episode, id, tick, kind, provenance, other, matter, property, value, importance, valence, ref)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Goal, kind, set, progress)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(MatterHypothesis, id, formed, resolved, matter, property, predicted, predicted_sd, observed, state, evidence)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TrustIn, other, good, bad, told_mask, taught)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PersonalitySample, day, p, belief_error, brain_drift)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Individual::Counters, decisions, experiments, placements, collapses_own, binds, told, heard, taught,
                                   demonstrated, watched, fires, mixes, eaten, rain_ticks, rain_ticks_sheltered, cold_ticks,
                                   failed_acts, wet_sum, warmth_sum, lived_ticks)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Intent, act, cell, piece, piece2, matter, property, probe, z, orientation, other, element,
                                   element2, score, active, walked)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Discovery, id, tick, author, kind, matter, property, believed, truth, consequence, provenance,
                                   verified, evidence, elements)

namespace {

using nlohmann::json;

json person_state(const Individual& p) {
    return {{"id", p.id},
            {"name", p.name},
            {"temperament", p.temperament},
            {"personality", p.personality},
            {"values", p.values},
            {"body", p.body},
            {"emotion", p.emotion},
            {"alive", p.alive},
            {"pos", p.pos},
            {"home", p.home},
            {"hands", p.hands},
            {"busy", p.busy},
            {"act", p.act},
            {"next_ids", p.next_ids},
            {"beliefs", p.beliefs},
            {"evidence", p.evidence},
            {"stability", p.stability},
            {"shelter", p.shelter},
            {"placements", p.placements},
            {"hypotheses", p.hypotheses},
            {"goals", p.goals},
            {"life", p.life},
            {"trust", p.trust},
            {"map", p.map},
            {"stripped", p.stripped},
            {"history", p.history},
            {"discovered", p.discovered},
            {"firsts", p.firsts},
            {"pending_x", p.pending_x},
            {"pending", p.pending},
            {"pending_wellbeing", p.pending_wellbeing},
            {"pending_act", p.pending_act},
            {"info_gain", p.info_gain},
            {"social_gain", p.social_gain},
            {"counters", p.counters},
            {"rng", {p.rng.state(), p.rng.inc()}}};
}

void person_load(const json& j, Individual& p) {
    j.at("id").get_to(p.id);
    j.at("name").get_to(p.name);
    j.at("temperament").get_to(p.temperament);
    j.at("personality").get_to(p.personality);
    j.at("values").get_to(p.values);
    j.at("body").get_to(p.body);
    j.at("emotion").get_to(p.emotion);
    j.at("alive").get_to(p.alive);
    j.at("pos").get_to(p.pos);
    j.at("home").get_to(p.home);
    j.at("hands").get_to(p.hands);
    j.at("busy").get_to(p.busy);
    j.at("act").get_to(p.act);
    j.at("next_ids").get_to(p.next_ids);
    j.at("beliefs").get_to(p.beliefs);
    j.at("evidence").get_to(p.evidence);
    j.at("stability").get_to(p.stability);
    j.at("shelter").get_to(p.shelter);
    j.at("placements").get_to(p.placements);
    j.at("hypotheses").get_to(p.hypotheses);
    j.at("goals").get_to(p.goals);
    j.at("life").get_to(p.life);
    j.at("trust").get_to(p.trust);
    j.at("map").get_to(p.map);
    if (j.contains("stripped")) j.at("stripped").get_to(p.stripped);
    else p.stripped.assign(p.map.size(), 0);
    if (p.stripped.size() != p.map.size()) throw std::runtime_error("genesis lab person: stripped and map differ in size");
    j.at("history").get_to(p.history);
    j.at("discovered").get_to(p.discovered);
    j.at("firsts").get_to(p.firsts);
    j.at("pending_x").get_to(p.pending_x);
    j.at("pending").get_to(p.pending);
    j.at("pending_wellbeing").get_to(p.pending_wellbeing);
    j.at("pending_act").get_to(p.pending_act);
    j.at("info_gain").get_to(p.info_gain);
    j.at("social_gain").get_to(p.social_gain);
    j.at("counters").get_to(p.counters);
    const auto r = j.at("rng");
    p.rng.restore(r.at(0).get<std::uint64_t>(), r.at(1).get<std::uint64_t>());
}

std::uint64_t fnv1a(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

// Error over every pair, unknown ones counting as the uninformed guess: comparable across arms.
float belief_error_all(const Individual& p) {
    float err = 0.0f;
    for (std::size_t m = 0; m + 1 < kMatterCount; ++m)  // composites have no single truth
        for (std::size_t q = 0; q < kPropertyCount; ++q)
            err += std::abs(p.beliefs[m][q].mean - typical(static_cast<Matter>(m))[q]);
    return err / static_cast<float>((kMatterCount - 1) * kPropertyCount);
}

}  // namespace

json Lab::save() const {
    json j;
    j["format"] = "ase-genesis-lab";
    j["version"] = 2;
    j["config"] = to_json(cfg_);
    j["seed"] = seed_;
    j["tick"] = tick_;
    j["nature"] = {{"size", nature_.size()},
                   {"seed", nature_.seed()},
                   {"cells", nature_.cells()},
                   {"pieces", nature_.pieces()},
                   {"fires", nature_.fires()},
                   {"env",
                    {{"sky", nature_.env().weather.sky},
                     {"next_spell", nature_.env().weather.next_spell},
                     {"spells", nature_.env().weather.spells},
                     {"air_c", nature_.env().air_c},
                     {"wind", nature_.env().wind},
                     {"wind_from", nature_.env().wind_from},
                     {"wind_spell", nature_.env().wind_spell}}}};
    j["structures"] = {{"elements", structures_.elements()}, {"next_id", structures_.next_id()}};
    json people = json::array();
    for (const Individual& p : people_) people.push_back(person_state(p));
    j["people"] = std::move(people);
    j["plans"] = plans_;
    j["brain"] = {{"hidden", brain_.hidden()}, {"arena", brain_.arena()}};
    json stats = json::array();
    for (const BrainStats& s : brain_.all_stats())
        stats.push_back({s.updates, s.decisions, s.td_ema, s.last_td, s.total_abs_delta});
    j["brain"]["stats"] = std::move(stats);
    j["discoveries"] = discoveries_;
    j["next_discovery"] = next_discovery_;
    return j;
}

void Lab::load(const json& j) {
    if (j.value("format", std::string{}) != "ase-genesis-lab") throw std::runtime_error("not a genesis lab file");
    if (const int v = j.value("version", 0); v != 1 && v != 2) throw std::runtime_error("unsupported genesis lab version");
    cfg_ = lab_config_from_json(j.at("config"));
    seed_ = j.at("seed").get<std::uint64_t>();
    tick_ = j.at("tick").get<Tick>();
    const json& n = j.at("nature");
    nature_.set_config(cfg_.nature);
    nature_.set_size(n.at("size").get<int>());
    nature_.set_seed(n.at("seed").get<std::uint64_t>());
    n.at("cells").get_to(nature_.cells());
    n.at("pieces").get_to(nature_.pieces());
    n.at("fires").get_to(nature_.fires());
    Environment& env = nature_.env();
    env = Environment{};
    env.climate = cfg_.nature.climate;
    const json& e = n.at("env");
    e.at("sky").get_to(env.weather.sky);
    e.at("next_spell").get_to(env.weather.next_spell);
    e.at("spells").get_to(env.weather.spells);
    e.at("air_c").get_to(env.air_c);
    e.at("wind").get_to(env.wind);
    e.at("wind_from").get_to(env.wind_from);
    e.at("wind_spell").get_to(env.wind_spell);
    structures_ = Structures{};
    j.at("structures").at("elements").get_to(structures_.elements());
    structures_.set_next_id(j.at("structures").at("next_id").get<std::uint32_t>());
    people_.clear();
    for (const json& pj : j.at("people")) {
        Individual p;
        person_load(pj, p);
        people_.push_back(std::move(p));
    }
    j.at("plans").get_to(plans_);
    brain_.configure(j.at("brain").at("hidden").get<int>(), 0);
    brain_.resize(people_.size());
    j.at("brain").at("arena").get_to(brain_.arena());
    const json& stats = j.at("brain").at("stats");
    for (std::size_t i = 0; i < stats.size() && i < brain_.size(); ++i) {
        BrainStats& s = brain_.stats(static_cast<AgentId>(i));
        s.updates = stats[i][0].get<std::uint32_t>();
        s.decisions = stats[i][1].get<std::uint32_t>();
        s.td_ema = stats[i][2].get<float>();
        s.last_td = stats[i][3].get<float>();
        s.total_abs_delta = stats[i][4].get<double>();
    }
    j.at("discoveries").get_to(discoveries_);
    next_discovery_ = j.at("next_discovery").get<std::uint32_t>();
    events_.clear();
}

std::uint64_t Lab::state_hash() const { return fnv1a(save().dump()); }

json Lab::person_json(const Individual& p) const {
    int pairs = 0;
    const float err = belief_error(p, &pairs);
    const CellShelter home = p.home.x >= 0 ? structures_.shelter(nature_, p.home) : CellShelter{};
    int supported = 0, refuted = 0;
    for (const MatterHypothesis& h : p.hypotheses) {
        supported += h.state == HypothesisState::Supported;
        refuted += h.state == HypothesisState::Refuted;
    }
    float trust = 0.0f;
    for (const TrustIn& t : p.trust) trust += t.trust();
    int own_elements = 0;
    bool roof = false;
    for (const Element& e : structures_.elements()) {
        own_elements += e.builder == p.id;
        roof |= p.home.x >= 0 && e.cell == p.home && e.orientation == Orientation::Flat && e.z >= 1;
    }
    int discoveries = 0, verified = 0, misconceptions = 0;
    for (const Discovery& d : discoveries_)
        if (d.author == p.id) {
            ++discoveries;
            verified += d.verified;
            misconceptions += d.kind == DiscoveryKind::Misconception;
        }
    json beliefs = json::object();
    for (std::size_t m = 0; m < kMatterCount; ++m)
        for (std::size_t q = 0; q < kPropertyCount; ++q) {
            const Belief& b = p.beliefs[m][q];
            if (b.n == 0) continue;
            beliefs[std::string(matter_name(static_cast<Matter>(m))) + "." + std::string(property_name(static_cast<Property>(q)))] = {
                {"mean", b.mean}, {"sd", std::sqrt(b.var)}, {"n", b.n}, {"truth", typical(static_cast<Matter>(m))[q]}};
        }
    const auto& c = p.counters;
    return {{"id", p.id},
            {"name", p.name},
            {"alive", p.alive},
            {"health", p.body.health},
            {"temperament", p.temperament},
            {"personality", p.personality},
            {"values", p.values},
            {"belief_pairs_known", pairs},
            {"belief_error_known", err},
            {"belief_error_all", belief_error_all(p)},
            {"beliefs", beliefs},
            {"stability_updates", p.stability.updates},
            {"stability_loss", p.stability.loss_ema},
            {"shelter_updates", p.shelter.updates},
            {"shelter_wet_error", p.shelter.wet_err_ema},
            {"brain_drift", brain_.drift(p.id, mix_seed(seed_, 0xB7A1Full + p.id), kInitScale)},
            {"brain_updates", brain_.stats(p.id).updates},
            {"home_rain_cover", home.rain},
            {"home_wind_cover", home.wind},
            {"home_insulation", home.insulation},
            {"home_built_roof", roof ? 1.0f : 0.0f},
            {"home_canopy_only", home.canopy && !roof ? 1.0f : 0.0f},
            {"home_capacity", p.home.x >= 0 ? structures_.capacity(nature_, p.home) : 0},
            {"standing_elements", own_elements},
            {"rain_sheltered_share", c.rain_ticks ? static_cast<float>(c.rain_ticks_sheltered) / c.rain_ticks : 0.0f},
            {"mean_wet", c.lived_ticks ? c.wet_sum / c.lived_ticks : 0.0f},
            {"mean_warmth", c.lived_ticks ? c.warmth_sum / c.lived_ticks : 0.0f},
            {"cold_ticks", c.cold_ticks},
            {"hypotheses_supported", supported},
            {"hypotheses_refuted", refuted},
            {"mean_trust", p.trust.empty() ? 0.0f : trust / static_cast<float>(p.trust.size())},
            {"discoveries", discoveries},
            {"discoveries_verified", verified},
            {"misconceptions", misconceptions},
            {"episodes", p.life.size()},
            {"counters", c}};
}

json Lab::summary() const {
    json people = json::array();
    for (const Individual& p : people_) people.push_back(person_json(p));
    json disc = json::array();
    std::array<int, static_cast<std::size_t>(DiscoveryKind::Count)> kinds{};
    for (const Discovery& d : discoveries_) {
        ++kinds[static_cast<std::size_t>(d.kind)];
        disc.push_back({{"id", d.id},
                        {"day", static_cast<double>(d.tick) / kTicksPerDay},
                        {"author", d.author},
                        {"kind", std::string(discovery_name(d.kind))},
                        {"matter", std::string(matter_name(d.matter))},
                        {"property", std::string(property_name(d.property))},
                        {"believed", d.believed},
                        {"truth", d.truth},
                        {"consequence", d.consequence},
                        {"provenance", to_string(d.provenance)},
                        {"verified", d.verified},
                        {"evidence", d.evidence.size()},
                        {"elements", d.elements}});
    }
    json by_kind = json::object();
    for (std::size_t k = 0; k < kinds.size(); ++k) by_kind[std::string(discovery_name(static_cast<DiscoveryKind>(k)))] = kinds[k];
    auto mean = [&](const char* key) {
        double s = 0.0;
        int n = 0;
        for (const json& p : people) {
            s += p.at(key).get<double>();
            ++n;
        }
        return n ? s / n : 0.0;
    };
    int alive = 0;
    for (const Individual& p : people_) alive += p.alive;
    json recent = json::array();
    for (std::size_t i = events_.size() > 300 ? events_.size() - 300 : 0; i < events_.size(); ++i) {
        const LabEvent& e = events_[i];
        recent.push_back({{"t", e.tick}, {"who", e.who}, {"act", std::string(act_name(e.act))}, {"ok", e.ok}, {"what", e.what}});
    }
    int structures_standing = static_cast<int>(structures_.elements().size());
    return {{"format", "ase-genesis-lab-summary"},
            {"config", to_json(cfg_)},
            {"seed", seed_},
            {"days", static_cast<double>(tick_) / kTicksPerDay},
            {"state_hash", state_hash()},
            {"alive", alive},
            {"elements_standing", structures_standing},
            {"means",
             {{"rain_sheltered_share", mean("rain_sheltered_share")},
              {"home_rain_cover", mean("home_rain_cover")},
              {"home_wind_cover", mean("home_wind_cover")},
              {"home_insulation", mean("home_insulation")},
              {"home_built_roof", mean("home_built_roof")},
              {"home_canopy_only", mean("home_canopy_only")},
              {"mean_wet", mean("mean_wet")},
              {"mean_warmth", mean("mean_warmth")},
              {"health", mean("health")},
              {"belief_error_all", mean("belief_error_all")},
              {"belief_pairs_known", mean("belief_pairs_known")},
              {"stability_loss", mean("stability_loss")},
              {"brain_drift", mean("brain_drift")},
              {"discoveries", mean("discoveries")}}},
            {"discoveries_by_kind", by_kind},
            {"discoveries", disc},
            {"events", recent},
            {"people", people}};
}

void apply_setting(nlohmann::json& root, std::string_view key_value) {
    const auto eq = key_value.find('=');
    if (eq == std::string_view::npos) throw std::runtime_error("setting needs key=value: " + std::string(key_value));
    std::string_view key = key_value.substr(0, eq);
    const std::string raw(key_value.substr(eq + 1));
    constexpr std::string_view kPrefix = "genesis_lab.";
    if (key.starts_with(kPrefix)) key.remove_prefix(kPrefix.size());
    json value;
    try {
        value = json::parse(raw);
    } catch (const json::exception&) {
        value = raw;
    }
    json* node = &root["genesis_lab"];
    for (;;) {
        const auto dot = key.find('.');
        const std::string part(key.substr(0, dot));
        if (dot == std::string_view::npos) {
            (*node)[part] = value;
            return;
        }
        node = &(*node)[part];
        key.remove_prefix(dot + 1);
    }
}

}  // namespace ase::genesis
