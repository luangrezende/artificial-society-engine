#include "ase/genesis_host.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "genesis/lab.hpp"
#include "world/weather.hpp"

namespace ase {

namespace {

namespace gv = view::genesis;
namespace gn = genesis;
using nlohmann::json;

json read_json(const std::filesystem::path& p) {
    std::ifstream in(p);
    if (!in) throw std::runtime_error("cannot open " + p.string());
    return json::parse(in, nullptr, true, true);
}

std::int32_t agent(AgentId a) { return a == kNoAgent ? gv::kNobody : static_cast<std::int32_t>(a); }

std::string str(std::string_view s) { return std::string(s); }

gv::Piece piece_view(const gn::Piece& p) {
    return {.id = p.id,
            .matter = static_cast<std::uint8_t>(p.matter),
            .x = p.pos.x,
            .y = p.pos.y,
            .holder = agent(p.holder),
            .wet = p.wet,
            .wear = p.wear};
}

gv::Element element_view(const gn::Nature& n, const gn::Element& e) {
    const gn::Piece& p = n.piece(e.piece);
    return {.id = e.id,
            .piece = e.piece,
            .matter = static_cast<std::uint8_t>(p.matter),
            .x = e.cell.x,
            .y = e.cell.y,
            .z = e.z,
            .layer = e.layer,
            .flat = e.orientation == gn::Orientation::Flat,
            .tied = e.binding != gn::kNoPiece,
            .builder = agent(e.builder),
            .placed = e.placed,
            .wear = p.wear};
}

gv::Shelter shelter_view(const gn::Lab& lab, Vec2i c) {
    const gn::CellShelter s = lab.structures().shelter(lab.nature(), c);
    return {.x = c.x,
            .y = c.y,
            .rain = s.rain,
            .wind = s.wind,
            .insulation = s.insulation,
            .sides = static_cast<std::uint8_t>(s.sides),
            .covers = static_cast<std::uint8_t>(s.covers),
            .canopy = s.canopy,
            .capacity = s.rain >= gn::kShelteredRain ? lab.structures().capacity(lab.nature(), c) : 0};
}

gv::Traits traits(const gn::Personality& p) {
    return {p.openness, p.conscientiousness, p.extraversion, p.agreeableness, p.neuroticism};
}

gv::Person person_view(const gn::Lab& lab, const gn::Individual& p) {
    gv::Person v;
    v.id = static_cast<std::int32_t>(p.id);
    v.name = p.name;
    v.alive = p.alive;
    v.x = p.pos.x;
    v.y = p.pos.y;
    v.home_x = p.home.x;
    v.home_y = p.home.y;
    v.home_sheltered = p.home.x >= 0 && lab.structures().shelter(lab.nature(), p.home).rain >= gn::kShelteredRain;
    v.act = str(gn::act_name(static_cast<gn::Act>(p.act)));
    v.busy = p.busy > 0;
    v.hunger = p.body.hunger;
    v.thirst = p.body.thirst;
    v.energy = p.body.energy;
    v.warmth = p.body.warmth;
    v.wet = p.body.wet;
    v.health = p.body.health;
    v.valence = p.emotion.valence;
    v.fear = p.emotion.fear;
    v.joy = p.emotion.joy;
    v.frustration = p.emotion.frustration;
    v.carrying = static_cast<std::uint8_t>(p.hands.size());
    for (const gn::Discovery& d : lab.discoveries())
        if (d.author == p.id) {
            ++v.discoveries;
            v.misconceptions += d.kind == gn::DiscoveryKind::Misconception;
        }
    int pairs = 0;
    v.belief_error = gn::belief_error(p, &pairs);
    v.known_pairs = pairs;
    return v;
}

}  // namespace

struct GenesisHost::Impl {
    gn::Lab lab;
    bool playing = false;
    double tps = 36.0;
    double owed = 0.0;  // ticks owed by the clock and not run yet
    std::shared_ptr<const gv::Frame> frame;
    Tick frame_tick = kNever;
};

GenesisHost::GenesisHost(GenesisOptions opts) : impl_(std::make_unique<Impl>()) {
    impl_->tps = opts.ticks_per_second;
    if (opts.load) {
        impl_->lab.load(read_json(*opts.load));
        return;
    }
    json root = opts.config.empty() ? json::object() : read_json(opts.config);
    if (!root.contains("genesis_lab")) root["genesis_lab"] = json::object();
    for (const std::string& s : opts.sets) gn::apply_setting(root, s);
    impl_->lab.init(gn::lab_config_from_json(root), opts.seed.value_or(root.value("seed", std::uint64_t{1})));
}

GenesisHost::~GenesisHost() = default;

void GenesisHost::play() { impl_->playing = true; }
void GenesisHost::pause() {
    impl_->playing = false;
    impl_->owed = 0;
}
bool GenesisHost::running() const { return impl_->playing; }
void GenesisHost::set_speed(double ticks_per_second) {
    impl_->tps = std::max(0.0, ticks_per_second);
    impl_->owed = 0;
}
double GenesisHost::speed() const { return impl_->tps; }

void GenesisHost::advance(double wall_seconds, double budget_ms) {
    if (!impl_->playing) return;
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    auto spent_ms = [&] { return std::chrono::duration<double, std::milli>(clock::now() - start).count(); };
    if (impl_->tps <= 0.0) {
        while (spent_ms() < budget_ms) impl_->lab.step();
        return;
    }
    // A slow frame does not make the clock race afterwards: at most a second of ticks is ever owed.
    impl_->owed = std::min(impl_->owed + wall_seconds * impl_->tps, std::max(1.0, impl_->tps));
    while (impl_->owed >= 1.0 && spent_ms() < budget_ms) {
        impl_->lab.step();
        impl_->owed -= 1.0;
    }
}

void GenesisHost::step(std::uint64_t ticks) {
    for (std::uint64_t i = 0; i < ticks; ++i) impl_->lab.step();
}

std::shared_ptr<const gv::Frame> GenesisHost::frame() {
    const gn::Lab& lab = impl_->lab;
    if (impl_->frame && impl_->frame_tick == lab.tick()) return impl_->frame;
    auto f = std::make_shared<gv::Frame>();
    const gn::Nature& n = lab.nature();
    f->tick = lab.tick();
    f->day = static_cast<std::int32_t>(lab.tick() / kTicksPerDay);
    f->minute = static_cast<std::int32_t>(lab.tick() % kTicksPerDay) * (24 * 60 / kTicksPerDay);
    f->seed = lab.seed();
    f->arm = str(gn::arm_name(lab.config().arm));
    f->social = lab.config().social;
    f->size = n.size();
    for (std::size_t g = 0; g < static_cast<std::size_t>(gn::Ground::Count); ++g)
        f->grounds.push_back(str(gn::ground_name(static_cast<gn::Ground>(g))));
    for (std::size_t m = 0; m < gn::kMatterCount; ++m) f->matters.push_back(str(gn::matter_name(static_cast<gn::Matter>(m))));
    for (std::size_t q = 0; q < gn::kPropertyCount; ++q)
        f->properties.push_back(str(gn::property_name(static_cast<gn::Property>(q))));
    f->cells.reserve(n.cells().size());
    for (const gn::Cell& c : n.cells()) f->cells.push_back({static_cast<std::uint8_t>(c.ground), c.stock, c.stock_max});
    for (const gn::Piece& p : n.pieces())
        if (!p.gone && !p.placed) f->loose.push_back(piece_view(p));
    std::vector<Vec2i> covered;
    for (const gn::Element& e : lab.structures().elements()) {
        f->elements.push_back(element_view(n, e));
        if (e.orientation == gn::Orientation::Flat && e.z >= 1 &&
            std::find(covered.begin(), covered.end(), e.cell) == covered.end())
            covered.push_back(e.cell);
    }
    for (const gn::Individual& p : lab.people())
        if (p.home.x >= 0 && std::find(covered.begin(), covered.end(), p.home) == covered.end()) covered.push_back(p.home);
    for (Vec2i c : covered) f->shelters.push_back(shelter_view(lab, c));
    for (const gn::Fire& fire : n.fires())
        if (fire.fuel_hours > 0.0f) f->fires.push_back({fire.pos.x, fire.pos.y, fire.fuel_hours, agent(fire.lit_by)});
    const gn::Environment& env = n.env();
    f->sky = to_string(env.weather.sky);
    f->raining = env.raining();
    f->air_c = env.air_c;
    f->wind = env.wind;
    f->wind_from = static_cast<std::uint8_t>(env.wind_from);
    f->season = to_string(season_at(env.climate, lab.tick()));
    for (const gn::Individual& p : lab.people()) f->people.push_back(person_view(lab, p));
    const auto& ev = lab.events();
    for (std::size_t i = ev.size() > 300 ? ev.size() - 300 : 0; i < ev.size(); ++i)
        f->events.push_back({ev[i].tick, agent(ev[i].who), str(gn::act_name(ev[i].act)), ev[i].ok, ev[i].what});
    for (const gn::Discovery& d : lab.discoveries())
        f->discoveries.push_back({.id = d.id,
                                  .tick = d.tick,
                                  .author = agent(d.author),
                                  .kind = str(gn::discovery_name(d.kind)),
                                  .matter = d.matter < gn::Matter::Count ? str(gn::matter_name(d.matter)) : std::string(),
                                  .property = d.property < gn::Property::Count ? str(gn::property_name(d.property)) : std::string(),
                                  .believed = d.believed,
                                  .truth = d.truth,
                                  .consequence = d.consequence,
                                  .provenance = to_string(d.provenance),
                                  .verified = d.verified,
                                  .evidence = static_cast<std::uint32_t>(d.evidence.size()),
                                  .elements = static_cast<std::uint32_t>(d.elements.size())});
    impl_->frame = std::move(f);
    impl_->frame_tick = lab.tick();
    return impl_->frame;
}

std::optional<gv::PersonDetail> GenesisHost::person(std::int32_t id) const {
    const gn::Lab& lab = impl_->lab;
    if (id < 0 || static_cast<std::size_t>(id) >= lab.people().size()) return std::nullopt;
    const gn::Individual& p = lab.people()[static_cast<std::size_t>(id)];
    gv::PersonDetail d;
    d.person = person_view(lab, p);
    d.temperament = traits(p.temperament);
    d.personality = traits(p.personality);
    d.safety = p.values.safety;
    d.comfort = p.values.comfort;
    d.knowledge = p.values.knowledge;
    d.belonging = p.values.belonging;
    d.beliefs.resize(gn::kMatterCount);
    for (std::size_t m = 0; m < gn::kMatterCount; ++m) {
        const auto matter = static_cast<gn::Matter>(m);
        for (std::size_t q = 0; q < gn::kPropertyCount; ++q) {
            const gn::Belief& b = p.beliefs[m][q];
            d.beliefs[m].push_back({.mean = b.mean,
                                    .sd = std::sqrt(b.var),
                                    .truth = gn::typical(matter)[q],
                                    .n = b.n,
                                    .provenance = b.provenance});
        }
    }
    for (const gn::Discovery& dis : lab.discoveries())
        if (dis.author == p.id && dis.matter < gn::Matter::Count && dis.property < gn::Property::Count &&
            (dis.kind == gn::DiscoveryKind::Property || dis.kind == gn::DiscoveryKind::Misconception))
            d.beliefs[gn::idx(dis.matter)][gn::idx(dis.property)].recorded = dis.kind == gn::DiscoveryKind::Property ? 1 : 2;
    for (auto it = p.evidence.rbegin(); it != p.evidence.rend() && d.evidence.size() < 200; ++it)
        d.evidence.push_back({.id = it->id,
                              .tick = it->tick,
                              .matter = str(gn::matter_name(it->matter)),
                              .property = str(gn::property_name(it->property)),
                              .method = str(gn::method_name(it->method)),
                              .provenance = to_string(it->provenance),
                              .value = it->value,
                              .noise = it->noise,
                              .source = agent(it->source),
                              .piece = it->piece});
    for (std::size_t i = 0; i < gn::kStructFeatures; ++i) d.stability.push_back({gn::struct_feature_name(i), p.stability.w[i]});
    d.stability_updates = p.stability.updates;
    d.stability_loss = p.stability.loss_ema;
    for (std::size_t i = 0; i < gn::kShelterFeatures; ++i) {
        d.shelter_wet.push_back({gn::shelter_feature_name(i), p.shelter.w_wet[i]});
        d.shelter_cold.push_back({gn::shelter_feature_name(i), p.shelter.w_cold[i]});
    }
    d.shelter_updates = p.shelter.updates;
    d.shelter_wet_error = p.shelter.wet_err_ema;
    d.shelter_cold_error = p.shelter.cold_err_ema;
    for (const gn::Goal& g : p.goals) d.goals.emplace_back(str(gn::goal_name(g.kind)), g.progress);
    for (auto it = p.hypotheses.rbegin(); it != p.hypotheses.rend() && d.hypotheses.size() < 60; ++it) {
        const char* state = it->state == gn::HypothesisState::Supported ? "supported"
                            : it->state == gn::HypothesisState::Refuted ? "refuted"
                                                                        : "open";
        d.hypotheses.push_back({.formed = it->formed,
                                .resolved = it->resolved,
                                .matter = str(gn::matter_name(it->matter)),
                                .property = str(gn::property_name(it->property)),
                                .state = state,
                                .predicted = it->predicted,
                                .predicted_sd = it->predicted_sd,
                                .observed = it->observed});
    }
    for (auto it = p.life.rbegin(); it != p.life.rend() && d.life.size() < 200; ++it)
        d.life.push_back({.tick = it->tick,
                          .kind = str(gn::episode_name(it->kind)),
                          .provenance = to_string(it->provenance),
                          .matter = it->matter < gn::Matter::Count ? str(gn::matter_name(it->matter)) : std::string(),
                          .property = it->property < gn::Property::Count ? str(gn::property_name(it->property)) : std::string(),
                          .other = agent(it->other),
                          .value = it->value,
                          .importance = it->importance,
                          .valence = it->valence});
    for (const gn::TrustIn& t : p.trust) {
        std::uint32_t told = 0;
        for (std::uint64_t w : t.told_mask) told += static_cast<std::uint32_t>(std::popcount(w));
        d.trust.push_back({agent(t.other), t.trust(), t.good, t.bad, t.taught, told});
    }
    for (const gn::PersonalitySample& s : p.history) d.history.push_back({s.day, traits(s.p), s.belief_error, s.brain_drift});
    d.carrying = p.hands;
    d.has_home = p.home.x >= 0;
    if (d.has_home) d.home = shelter_view(lab, p.home);
    d.brain_drift = lab.brain().drift(p.id, mix_seed(lab.seed(), 0xB7A1Full + p.id), gn::kInitScale);
    d.brain_updates = lab.brain().stats(p.id).updates;
    const auto& c = p.counters;
    d.decisions = c.decisions;
    d.experiments = c.experiments;
    d.placements = c.placements;
    d.collapses_own = c.collapses_own;
    d.binds = c.binds;
    d.told = c.told;
    d.heard = c.heard;
    d.taught = c.taught;
    d.demonstrated = c.demonstrated;
    d.watched = c.watched;
    d.fires = c.fires;
    d.mixes = c.mixes;
    d.eaten = c.eaten;
    d.failed_acts = c.failed_acts;
    d.rain_sheltered_share = c.rain_ticks ? static_cast<float>(c.rain_ticks_sheltered) / static_cast<float>(c.rain_ticks) : 0.0f;
    return d;
}

std::optional<gv::CellDetail> GenesisHost::cell(int x, int y) const {
    const gn::Lab& lab = impl_->lab;
    const Vec2i c{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
    if (!lab.nature().inside(c)) return std::nullopt;
    gv::CellDetail d;
    d.x = c.x;
    d.y = c.y;
    const gn::Cell& g = lab.nature().cell(c);
    d.ground = {static_cast<std::uint8_t>(g.ground), g.stock, g.stock_max};
    for (const gn::Piece& p : lab.nature().pieces())
        if (!p.gone && !p.placed && p.holder == kNoAgent && p.pos == c) d.loose.push_back(piece_view(p));
    for (const gn::Element& e : lab.structures().elements())
        if (e.cell == c) d.elements.push_back(element_view(lab.nature(), e));
    std::sort(d.elements.begin(), d.elements.end(), [](const gv::Element& a, const gv::Element& b) {
        return a.z != b.z ? a.z < b.z : a.layer < b.layer;
    });
    d.shelter = shelter_view(lab, c);
    for (const gn::Individual& p : lab.people()) {
        if (p.alive && p.pos == c) d.people.push_back(static_cast<std::int32_t>(p.id));
        if (p.home == c) d.homes.push_back(static_cast<std::int32_t>(p.id));
    }
    return d;
}

void GenesisHost::save(const std::filesystem::path& file) const {
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file);
    if (!out) throw std::runtime_error("cannot write " + file.string());
    out << impl_->lab.save().dump();
}

std::uint64_t GenesisHost::state_hash() const { return impl_->lab.state_hash(); }
std::uint64_t GenesisHost::tick() const { return impl_->lab.tick(); }

}  // namespace ase
