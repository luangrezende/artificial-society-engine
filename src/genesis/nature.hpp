#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "core/types.hpp"
#include "genesis/matter.hpp"
#include "world/weather.hpp"

namespace ase::genesis {

// One cell is one metre. Ground decides what can be separated from it; nothing on it is a named resource.
enum class Ground : std::uint8_t { Grass, Water, Forest, Rock, Bush, Bare, Count };
std::string_view ground_name(Ground g);

struct Cell {
    Ground ground = Ground::Grass;
    std::uint8_t stock = 0;      // pieces that can still be separated from this cell
    std::uint8_t stock_max = 0;  // what regrowth refills towards
};

inline constexpr std::uint32_t kNoPiece = 0xFFFFFFFFu;

struct Piece {
    std::uint32_t id = kNoPiece;
    Matter matter = Matter::Count;
    Properties props{};      // engine truth for this very piece
    Vec2i pos{};
    AgentId holder = kNoAgent;
    bool placed = false;     // part of a structure
    bool gone = false;       // eaten, burned, mixed into something else
    float wet = 0.0f;        // 0 dry .. 1 soaked
    float wear = 0.0f;       // 0 sound .. 1 broken
    Tick born = 0;
    std::array<std::uint32_t, 2> parts{kNoPiece, kNoPiece};  // what a composite was mixed from
};

struct Fire {
    Vec2i pos{};
    float fuel_hours = 0.0f;
    AgentId lit_by = kNoAgent;
    Tick lit = 0;
};

enum class Dir : std::uint8_t { North, East, South, West };
inline constexpr std::array<Vec2i, 4> kDirStep{{{0, -1}, {1, 0}, {0, 1}, {-1, 0}}};

struct Environment {
    WeatherConfig climate{};
    Weather weather{};
    float air_c = 12.0f;
    float wind = 0.0f;  // 0 calm .. 1 gale
    Dir wind_from = Dir::West;
    std::uint32_t wind_spell = 0xFFFFFFFFu;
    bool raining() const { return weather.sky == Sky::Rain || weather.sky == Sky::Snow; }
};

bool daylight(Tick tick);
float hour_of(Tick tick);

struct NatureConfig {
    int size = 40;
    float forest = 0.16f, bush = 0.12f, rock = 0.06f, water = 0.06f;
    float piece_spread = 0.08f;
    float regrow_per_hour = 0.04f;  // chance per depleted living cell and hour to regrow one piece
    WeatherConfig climate{.enabled = true, .season_days = 30, .mean_c = 10.0f, .season_c = 8.0f, .day_c = 6.0f,
                          .wetness = 0.35f, .persistence = 0.65f, .chill_per_hour = 0.0f};
};

// The physical universe of the lab: ground, loose pieces, fire, weather. Knows every truth; decides nothing for
// anyone.
class Nature {
public:
    void generate(const NatureConfig& cfg, std::uint64_t seed);

    int size() const { return size_; }
    bool inside(Vec2i p) const { return p.x >= 0 && p.y >= 0 && p.x < size_ && p.y < size_; }
    Cell& cell(Vec2i p) { return cells_[index(p)]; }
    const Cell& cell(Vec2i p) const { return cells_[index(p)]; }
    std::size_t index(Vec2i p) const { return static_cast<std::size_t>(p.y) * size_ + p.x; }
    bool walkable(Vec2i p) const { return inside(p) && cell(p).ground != Ground::Water; }
    bool near_water(Vec2i p) const;

    // What separating a piece from this ground gives, if `want` can come from it.
    static bool yields(Ground g, Matter want);
    // Separates one piece from the ground at p (harvest, cut, dig). Digging grass or bare ground gives earth.
    std::optional<std::uint32_t> separate(Vec2i p, Matter want, AgentId by, Tick now);
    std::uint32_t make_piece(Matter m, const Properties& props, Vec2i pos, Tick now);

    Piece& piece(std::uint32_t id) { return pieces_[id]; }
    const Piece& piece(std::uint32_t id) const { return pieces_[id]; }
    std::vector<Piece>& pieces() { return pieces_; }
    const std::vector<Piece>& pieces() const { return pieces_; }
    std::vector<Fire>& fires() { return fires_; }
    const std::vector<Fire>& fires() const { return fires_; }
    const Fire* fire_near(Vec2i p, int radius) const;
    std::vector<Cell>& cells() { return cells_; }
    const std::vector<Cell>& cells() const { return cells_; }

    Environment& env() { return env_; }
    const Environment& env() const { return env_; }
    std::uint64_t seed() const { return seed_; }
    const NatureConfig& config() const { return cfg_; }
    void set_size(int s) { size_ = s; }
    void set_seed(std::uint64_t s) { seed_ = s; }
    void set_config(const NatureConfig& c) { cfg_ = c; }

    // Weather and wind for `now`; `covered(cell)` says how much rain reaches a loose piece lying there.
    template <class CoverFn>
    void step(Tick now, CoverFn covered);

private:
    void advance_air(Tick now);
    void hourly(Tick now);

    int size_ = 0;
    std::uint64_t seed_ = 0;
    NatureConfig cfg_{};
    std::vector<Cell> cells_;
    std::vector<Piece> pieces_;
    std::vector<Fire> fires_;
    Environment env_{};
};

template <class CoverFn>
void Nature::step(Tick now, CoverFn covered) {
    advance_air(now);
    const bool rain = env_.raining();
    for (Piece& p : pieces_) {
        if (p.gone || p.holder != kNoAgent) continue;
        const float shield = covered(p);
        if (rain) p.wet = std::min(1.0f, p.wet + 0.08f * (1.0f - shield) * p.props[idx(Property::Permeability)] + 0.01f * (1.0f - shield));
        else p.wet = std::max(0.0f, p.wet - (env_.air_c > 15.0f ? 0.02f : 0.01f));
        // Decay is faster when wet and for matter that does not last.
        const float durability = p.props[idx(Property::Durability)];
        p.wear = std::min(1.0f, p.wear + (1.0f - durability) * (0.0004f + 0.0012f * p.wet));
    }
    for (Fire& f : fires_) {
        if (f.fuel_hours <= 0.0f) continue;
        f.fuel_hours -= 1.0f / kTicksPerHour * (rain ? 3.0f : 1.0f) * (1.0f + env_.wind);
    }
    if (now % kTicksPerHour == 0) hourly(now);
}

}  // namespace ase::genesis
