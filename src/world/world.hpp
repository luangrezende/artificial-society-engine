#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/rng.hpp"
#include "core/types.hpp"
#include "world/buildings.hpp"
#include "world/weather.hpp"

namespace ase {

enum class Terrain : std::uint8_t { Grass, Water, Forest, Field, Rock, Bush };

const char* to_string(Terrain t);
const char* to_string(BuildingKind k);

struct Tile {
    Terrain terrain = Terrain::Grass;
    BuildingId building = kNoBuilding;
    std::uint16_t amount = 0;  // harvestable units of the tile's resource
    std::uint16_t capacity = 0;
    std::uint16_t wear = 0;  // recent foot traffic
    std::uint8_t road = 0;   // kNoRoad, kTrack or kPaved
};

inline constexpr std::uint8_t kNoRoad = 0, kTrack = 1, kPaved = 2;
inline constexpr std::uint16_t kTrackWear = 40;  // daily wear at which open ground turns into a track
inline constexpr std::uint16_t kTrackFades = 3;  // below this a track grows back over

struct Building {
    BuildingId id = kNoBuilding;
    BuildingKind kind = BuildingKind::House;
    Vec2i pos;
    AgentId owner = kNoAgent;  // kNoAgent = communal
    Tick built_at = 0;
    Inventory storage{};
    bool complete = true;       // a site until materials and labour are in
    std::uint16_t labour = 0;   // agent-ticks of work done
    Inventory delivered{};      // materials built in so far
};

// Which resource a terrain yields when gathered; Count = nothing.
Resource terrain_resource(Terrain t);

class SimClock {
public:
    Tick tick = 0;
    int day() const { return static_cast<int>(tick / kTicksPerDay); }
    int minute_of_day() const { return static_cast<int>(tick % kTicksPerDay) * kMinutesPerTick; }
    int hour() const { return minute_of_day() / 60; }
    bool is_night() const { int h = hour(); return h < 6 || h >= 21; }
    float temperature_c() const;
};

// Conservation ledger: stock(t) == stock(0) + regenerated - consumed - transformed.
struct ResourceLedger {
    std::array<std::int64_t, kResourceCount> initial{};
    std::array<std::int64_t, kResourceCount> regenerated{};
    std::array<std::int64_t, kResourceCount> consumed{};
    std::array<std::int64_t, kResourceCount> transformed{};
    std::array<std::int64_t, kResourceCount> imported{};  // brought in from outside the map (modern market, tap water)
    std::array<std::int64_t, kResourceCount> expected() const {
        std::array<std::int64_t, kResourceCount> e{};
        for (std::size_t i = 0; i < kResourceCount; ++i)
            e[i] = initial[i] + regenerated[i] + imported[i] - consumed[i] - transformed[i];
        return e;
    }
};

class World {
public:
    World() = default;
    World(int width, int height) : width_(width), height_(height), tiles_(static_cast<std::size_t>(width) * height) {}

    int width() const { return width_; }
    int height() const { return height_; }
    bool in_bounds(Vec2i p) const { return p.x >= 0 && p.y >= 0 && p.x < width_ && p.y < height_; }
    Tile& at(Vec2i p) { return tiles_[static_cast<std::size_t>(p.y) * width_ + p.x]; }
    const Tile& at(Vec2i p) const { return tiles_[static_cast<std::size_t>(p.y) * width_ + p.x]; }
    std::vector<Tile>& tiles() { return tiles_; }
    const std::vector<Tile>& tiles() const { return tiles_; }

    std::vector<Building>& buildings() { return buildings_; }
    const std::vector<Building>& buildings() const { return buildings_; }
    BuildingId add_building(BuildingKind kind, Vec2i pos, AgentId owner, Tick now);
    // Storehouses in building order, finished or not; rebuild after replacing buildings() wholesale.
    const std::vector<BuildingId>& storehouses() const { return storehouses_; }
    void reindex();
    const Building* building_at(Vec2i p) const;
    Building* building(BuildingId id) { return id < buildings_.size() ? &buildings_[id] : nullptr; }
    const Building* building(BuildingId id) const { return id < buildings_.size() ? &buildings_[id] : nullptr; }

    Vec2i plaza() const { return plaza_; }
    void set_plaza(Vec2i p) { plaza_ = p; }

    // Regrowth: runs at low frequency, records produced units in the ledger; `growth` scales the regrowth chance.
    void regenerate(Rng& rng, ResourceLedger& ledger, ResourceLevel level, float growth = 1.0f);

    std::array<std::int64_t, kResourceCount> tile_stock() const;
    std::array<std::int64_t, kResourceCount> storage_stock() const;

    // Once a day: traffic wear fades, heavily walked open ground becomes a track, unused tracks grow over.
    void settle_wear();
    // Turns open ground into a field that starts empty and regrows; returns the fibre that stood there.
    std::uint16_t sow(Vec2i p, ResourceLevel level);
    // Movement cost of entering a tile; roads are cheaper, water is a slow wade.
    float step_cost(Vec2i p) const {
        const Tile& t = at(p);
        if (t.road == kPaved) return 0.5f;
        if (t.road == kTrack) return 0.75f;
        switch (t.terrain) {
            case Terrain::Water: return 4.0f;
            case Terrain::Forest: case Terrain::Rock: return 1.5f;
            default: return 1.0f;
        }
    }

    SimClock clock;
    Weather weather;  // drawn only when weather.enabled

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<Tile> tiles_;
    std::vector<Building> buildings_;
    std::vector<BuildingId> storehouses_;
    Vec2i plaza_{};
};

struct HomeAssignment {
    std::vector<BuildingId> homes;  // per agent, kNoBuilding = homeless
};

// Procedural generation from seed. Returns per-agent home assignment.
HomeAssignment generate_world(World& world, const EngineConfig& cfg, Rng& rng);

bool passable(const World& w, Vec2i p);
// Sets a tile's terrain with the stock and regrowth ceiling that terrain has at this resource level.
void place_terrain(World& w, Vec2i p, Terrain t, ResourceLevel level);

}  // namespace ase
