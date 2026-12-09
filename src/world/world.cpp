#include "world/world.hpp"

#include <cmath>
#include <numbers>

#include "modern/modern.hpp"

namespace ase {

const char* to_string(Terrain t) {
    switch (t) {
        case Terrain::Grass: return "grass";
        case Terrain::Water: return "water";
        case Terrain::Forest: return "forest";
        case Terrain::Field: return "field";
        case Terrain::Rock: return "rock";
        case Terrain::Bush: return "berry_bushes";
    }
    return "?";
}

const char* to_string(BuildingKind k) {
    const auto i = static_cast<std::size_t>(k);
    return i < building_table().size() ? row_of(k).name.data() : "?";
}

Resource terrain_resource(Terrain t) {
    switch (t) {
        case Terrain::Water: return Resource::Water;
        case Terrain::Forest: return Resource::Wood;
        case Terrain::Field: return Resource::Food;
        case Terrain::Bush: return Resource::Food;
        case Terrain::Rock: return Resource::Stone;
        case Terrain::Grass: return Resource::Fiber;
    }
    return Resource::Count;
}

float SimClock::temperature_c() const {
    float t = static_cast<float>(minute_of_day()) / (24.0f * 60.0f);
    float seasonal = 3.0f * std::sin(static_cast<float>(day()) / 30.0f * 2.0f * std::numbers::pi_v<float>);
    return 17.0f + seasonal + 7.0f * std::sin((t - 0.375f) * 2.0f * std::numbers::pi_v<float>);
}

BuildingId World::add_building(BuildingKind kind, Vec2i pos, AgentId owner, Tick now) {
    auto id = static_cast<BuildingId>(buildings_.size());
    buildings_.push_back(Building{id, kind, pos, owner, now, {}});
    at(pos).building = id;
    if (kind == BuildingKind::Storehouse) storehouses_.push_back(id);
    return id;
}

void World::reindex() {
    storehouses_.clear();
    for (const auto& b : buildings_)
        if (b.kind == BuildingKind::Storehouse) storehouses_.push_back(b.id);
}

const Building* World::building_at(Vec2i p) const {
    if (!in_bounds(p)) return nullptr;
    auto id = at(p).building;
    return id == kNoBuilding ? nullptr : &buildings_[id];
}

bool passable(const World& w, Vec2i p) {
    return w.in_bounds(p);
}

namespace {

constexpr int kResidentsPerWell = 100;
constexpr int kResidentsPerStorehouse = 500;

float level_factor(ResourceLevel l) {
    switch (l) {
        case ResourceLevel::Scarce: return 0.4f;
        case ResourceLevel::Normal: return 1.0f;
        case ResourceLevel::Abundant: return 2.0f;
    }
    return 1.0f;
}

std::uint16_t base_capacity(Terrain t) {
    switch (t) {
        case Terrain::Water: return 200;
        case Terrain::Forest: return 12;
        case Terrain::Field: return 10;
        case Terrain::Bush: return 6;
        case Terrain::Rock: return 20;
        case Terrain::Grass: return 1;
    }
    return 0;
}

float regen_chance(Terrain t) {
    switch (t) {
        case Terrain::Field: return 0.10f;
        case Terrain::Bush: return 0.06f;
        case Terrain::Forest: return 0.02f;
        case Terrain::Grass: return 0.01f;
        default: return 0.0f;
    }
}

// Value noise on a coarse lattice, deterministic per seed.
class ValueNoise {
public:
    ValueNoise(std::uint64_t seed, int cell) : seed_(seed), cell_(cell) {}
    float operator()(int x, int y) const {
        float fx = static_cast<float>(x) / cell_, fy = static_cast<float>(y) / cell_;
        int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
        float tx = smooth(fx - x0), ty = smooth(fy - y0);
        float a = lattice(x0, y0), b = lattice(x0 + 1, y0), c = lattice(x0, y0 + 1), d = lattice(x0 + 1, y0 + 1);
        return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
    }

private:
    static float smooth(float t) { return t * t * (3 - 2 * t); }
    float lattice(int x, int y) const {
        std::uint64_t h = mix_seed(seed_, (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
                                              static_cast<std::uint32_t>(y));
        return static_cast<float>(h >> 40) / static_cast<float>(1ull << 24);
    }
    std::uint64_t seed_;
    int cell_;
};

void set_terrain(World& w, Vec2i p, Terrain t, float factor) {
    auto& tile = w.at(p);
    tile.terrain = t;
    std::uint16_t cap = base_capacity(t);
    if (t != Terrain::Water) cap = static_cast<std::uint16_t>(std::max(1.0f, std::round(cap * factor)));
    tile.capacity = cap;
    tile.amount = cap;
}

Vec2i clamp_to(const World& w, int x, int y) {
    return Vec2i{static_cast<std::int16_t>(std::clamp(x, 0, w.width() - 1)),
                 static_cast<std::int16_t>(std::clamp(y, 0, w.height() - 1))};
}

}  // namespace

void World::regenerate(Rng& rng, ResourceLedger& ledger, ResourceLevel level, float growth) {
    float f = level_factor(level);
    for (auto& t : tiles_) {
        if (t.amount >= t.capacity) continue;
        Resource r = terrain_resource(t.terrain);
        if (t.terrain == Terrain::Water) {
            std::uint16_t add = std::min<std::uint16_t>(20, static_cast<std::uint16_t>(t.capacity - t.amount));
            t.amount = static_cast<std::uint16_t>(t.amount + add);
            ledger.regenerated[idx(r)] += add;
            continue;
        }
        float p = regen_chance(t.terrain) * f;
        if (p > 0.0f && rng.chance(p * growth)) {
            ++t.amount;
            ledger.regenerated[idx(r)] += 1;
        }
    }
}

std::array<std::int64_t, kResourceCount> World::tile_stock() const {
    std::array<std::int64_t, kResourceCount> s{};
    for (const auto& t : tiles_) {
        Resource r = terrain_resource(t.terrain);
        if (r != Resource::Count) s[idx(r)] += t.amount;
    }
    return s;
}

std::array<std::int64_t, kResourceCount> World::storage_stock() const {
    std::array<std::int64_t, kResourceCount> s{};
    for (const auto& b : buildings_)
        for (std::size_t i = 0; i < kResourceCount; ++i) s[i] += b.storage[i];
    return s;
}

HomeAssignment generate_world(World& world, const EngineConfig& cfg, Rng& rng) {
    const int W = cfg.world.width, H = cfg.world.height;
    world = World(W, H);
    const float f = level_factor(cfg.world.resources);
    const std::uint64_t seed = cfg.simulation.seed;

    ValueNoise forest(mix_seed(seed, 1), 12), rock(mix_seed(seed, 2), 9), bush(mix_seed(seed, 3), 5);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            Terrain t = Terrain::Grass;
            if (forest(x, y) > 0.68f) t = Terrain::Forest;
            else if (rock(x, y) > 0.80f) t = Terrain::Rock;
            else if (bush(x, y) > 0.86f) t = Terrain::Bush;
            set_terrain(world, p, t, f);
        }

    // Meandering river two tiles wide.
    int rx = W * 7 / 10;
    for (int y = 0; y < H; ++y) {
        rx = std::clamp(rx + rng.range(-1, 1), W / 2, W - 3);
        set_terrain(world, clamp_to(world, rx, y), Terrain::Water, f);
        set_terrain(world, clamp_to(world, rx + 1, y), Terrain::Water, f);
    }

    HomeAssignment homes;
    homes.homes.assign(static_cast<std::size_t>(cfg.population.size), kNoBuilding);
    Vec2i center = clamp_to(world, W * 2 / 5, H / 2);
    world.set_plaza(center);

    if (cfg.world.scenario == "genesis") return homes;
    if (modern_scenario(cfg)) {
        modern_generate(world, cfg, rng, homes);
        return homes;
    }

    // Clear the village core so buildings sit on grass.
    const int core = std::max(6, static_cast<int>(std::sqrt(cfg.population.size)) + 6);
    for (int y = -core; y <= core; ++y)
        for (int x = -core; x <= core; ++x) {
            Vec2i p = clamp_to(world, center.x + x, center.y + y);
            if (world.at(p).terrain != Terrain::Water) set_terrain(world, p, Terrain::Grass, f);
        }

    world.add_building(BuildingKind::Plaza, center, kNoAgent, 0);
    BuildingId store = world.add_building(BuildingKind::Storehouse, clamp_to(world, center.x + 2, center.y), kNoAgent, 0);
    Vec2i well = clamp_to(world, center.x - 2, center.y);
    set_terrain(world, well, Terrain::Water, f);
    world.at(well).capacity = world.at(well).amount = 60;
    world.add_building(BuildingKind::Well, well, kNoAgent, 0);
    // A well refills ~480 water a day, about what 100 villagers drink; larger villages get more wells.
    const int wells = (cfg.population.size + kResidentsPerWell - 1) / kResidentsPerWell;
    const int well_ring = std::max(4, core * 2 / 3);
    for (int k = 1; k < wells; ++k) {
        double angle = 2.0 * std::numbers::pi * (k - 1) / (wells - 1);
        for (int r = well_ring; r <= core; ++r) {
            Vec2i p = clamp_to(world, center.x + static_cast<int>(std::lround(r * std::cos(angle))),
                               center.y + static_cast<int>(std::lround(r * std::sin(angle))));
            auto& tile = world.at(p);
            if (tile.building != kNoBuilding || tile.terrain == Terrain::Water) continue;
            set_terrain(world, p, Terrain::Water, f);
            tile.capacity = tile.amount = 60;
            world.add_building(BuildingKind::Well, p, kNoAgent, 0);
            break;
        }
    }

    // Fields south of the plaza.
    for (int y = 3; y <= 3 + core / 2; ++y)
        for (int x = -core / 2; x <= core / 2; ++x) {
            Vec2i p = clamp_to(world, center.x + x, center.y + y + core / 2);
            if (world.at(p).terrain == Terrain::Grass && world.at(p).building == kNoBuilding)
                set_terrain(world, p, Terrain::Field, f);
        }

    // Houses on rings around the plaza; owners assigned in order. A big village gets a storehouse among every
    // kResidentsPerStorehouse people's houses, so nobody walks across the whole village to reach one.
    const int pop = cfg.population.size;
    const int house_count = std::max(1, static_cast<int>(std::round(pop * cfg.world.houses_per_agent)));
    const int per_house = (pop + house_count - 1) / house_count;
    const int storehouses = (pop + kResidentsPerStorehouse - 1) / kResidentsPerStorehouse;
    const int houses_per_store = std::max(1, house_count / std::max(1, storehouses));
    std::vector<BuildingId> stores{store};
    int placed = 0;
    for (int ring = 3; placed < house_count && ring < std::max(W, H); ring += 2) {
        for (int i = 0; i < ring * 8 && placed < house_count; i += 2) {
            int side = i / (ring * 2), off = i % (ring * 2) - ring;
            int x = side == 0 ? off : side == 1 ? ring : side == 2 ? -off : -ring;
            int y = side == 0 ? -ring : side == 1 ? off : side == 2 ? ring : -off;
            Vec2i p = clamp_to(world, center.x + x, center.y - std::abs(y));
            auto& tile = world.at(p);
            if (tile.building != kNoBuilding || tile.terrain == Terrain::Water) continue;
            set_terrain(world, p, Terrain::Grass, f);
            if (static_cast<int>(stores.size()) < storehouses && placed >= houses_per_store * static_cast<int>(stores.size())) {
                stores.push_back(world.add_building(BuildingKind::Storehouse, p, kNoAgent, 0));
                continue;
            }
            AgentId owner = static_cast<AgentId>(placed * per_house);
            BuildingId h = world.add_building(BuildingKind::House, p, owner < static_cast<AgentId>(pop) ? owner : kNoAgent, 0);
            for (int k = 0; k < per_house; ++k) {
                int a = placed * per_house + k;
                if (a < pop) homes.homes[static_cast<std::size_t>(a)] = h;
            }
            ++placed;
        }
    }

    const float per = f * static_cast<float>(pop) / static_cast<float>(stores.size());
    for (BuildingId id : stores) {
        auto& st = world.building(id)->storage;
        st[idx(Resource::Food)] = static_cast<std::uint16_t>(std::min(60000.0f, 3.0f * per));
        st[idx(Resource::Wood)] = static_cast<std::uint16_t>(std::min(60000.0f, 2.0f * per));
        st[idx(Resource::Stone)] = static_cast<std::uint16_t>(std::min(60000.0f, 1.0f * per));
    }
    return homes;
}

void place_terrain(World& w, Vec2i p, Terrain t, ResourceLevel level) { set_terrain(w, p, t, level_factor(level)); }

std::uint16_t World::sow(Vec2i p, ResourceLevel level) {
    const std::uint16_t fibre = at(p).amount;
    set_terrain(*this, p, Terrain::Field, level_factor(level));
    at(p).amount = 0;
    return fibre;
}

void World::settle_wear() {
    for (auto& t : tiles_) {
        const bool open = t.building == kNoBuilding && (t.terrain == Terrain::Grass || t.terrain == Terrain::Bush || t.terrain == Terrain::Field);
        if (open && t.road == kNoRoad && t.wear >= kTrackWear) t.road = kTrack;
        else if (t.road == kTrack && t.wear < kTrackFades) t.road = kNoRoad;
        t.wear = static_cast<std::uint16_t>(t.wear / 2);
    }
}

}  // namespace ase
