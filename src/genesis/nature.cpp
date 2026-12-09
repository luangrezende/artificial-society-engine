#include "genesis/nature.hpp"

#include <algorithm>
#include <cmath>

#include "core/rng.hpp"

namespace ase::genesis {

namespace {

constexpr std::uint64_t kTerrainStream = 0x7E44A1Dull;
constexpr std::uint64_t kWindStream = 0x3171D5ull;

std::uint8_t stock_for(Ground g) {
    switch (g) {
        case Ground::Forest: return 8;
        case Ground::Bush: return 5;
        case Ground::Rock: return 6;
        default: return 0;
    }
}

}  // namespace

std::string_view ground_name(Ground g) {
    switch (g) {
        case Ground::Grass: return "grass";
        case Ground::Water: return "water";
        case Ground::Forest: return "forest";
        case Ground::Rock: return "rock";
        case Ground::Bush: return "bush";
        case Ground::Bare: return "bare";
        case Ground::Count: break;
    }
    return "?";
}

float hour_of(Tick tick) { return static_cast<float>(tick % kTicksPerDay) / kTicksPerHour; }

bool daylight(Tick tick) {
    const float h = hour_of(tick);
    return h >= 6.0f && h < 19.0f;
}

void Nature::generate(const NatureConfig& cfg, std::uint64_t seed) {
    cfg_ = cfg;
    seed_ = seed;
    size_ = std::max(12, cfg.size);
    cells_.assign(static_cast<std::size_t>(size_) * size_, Cell{});
    pieces_.clear();
    fires_.clear();
    Rng rng(mix_seed(seed, kTerrainStream), 1);

    // A pond: the one place water can be drunk and things can be soaked.
    const float cx = static_cast<float>(rng.range(size_ / 5, size_ / 3));
    const float cy = static_cast<float>(rng.range(size_ / 4, size_ - size_ / 4));
    const float r = std::sqrt(cfg.water * size_ * size_ / 3.14159f);
    // Patches grow around random centres so each kind of ground clusters as it does in nature.
    auto patch = [&](Ground g, float share) {
        const int target = static_cast<int>(share * size_ * size_);
        int placed = 0;
        for (int tries = 0; placed < target && tries < target * 40; ++tries) {
            Vec2i c{static_cast<std::int16_t>(rng.below(static_cast<std::uint32_t>(size_))),
                    static_cast<std::int16_t>(rng.below(static_cast<std::uint32_t>(size_)))};
            const int rad = rng.range(1, 3);
            for (int dy = -rad; dy <= rad && placed < target; ++dy)
                for (int dx = -rad; dx <= rad && placed < target; ++dx) {
                    Vec2i p{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
                    if (!inside(p) || dx * dx + dy * dy > rad * rad || cell(p).ground != Ground::Grass) continue;
                    if (rng.chance(0.25f)) continue;
                    cell(p).ground = g;
                    ++placed;
                }
        }
    };
    for (int y = 0; y < size_; ++y)
        for (int x = 0; x < size_; ++x) {
            const float dx = static_cast<float>(x) - cx, dy = static_cast<float>(y) - cy;
            if (dx * dx + dy * dy <= r * r) cells_[static_cast<std::size_t>(y) * size_ + x].ground = Ground::Water;
        }
    patch(Ground::Forest, cfg.forest);
    patch(Ground::Bush, cfg.bush);
    patch(Ground::Rock, cfg.rock);
    for (Cell& c : cells_) c.stock = c.stock_max = stock_for(c.ground);

    env_ = Environment{};
    env_.climate = cfg.climate;
    advance_air(0);
}

bool Nature::near_water(Vec2i p) const {
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            Vec2i q{static_cast<std::int16_t>(p.x + dx), static_cast<std::int16_t>(p.y + dy)};
            if (inside(q) && cell(q).ground == Ground::Water) return true;
        }
    return false;
}

bool Nature::yields(Ground g, Matter want) {
    switch (g) {
        case Ground::Forest: return want == Matter::Wood || want == Matter::Leaves;
        case Ground::Bush: return want == Matter::Food || want == Matter::Fiber || want == Matter::Leaves;
        case Ground::Rock: return want == Matter::Stone;
        case Ground::Grass:
        case Ground::Bare: return want == Matter::Earth;
        default: return false;
    }
}

std::optional<std::uint32_t> Nature::separate(Vec2i p, Matter want, AgentId by, Tick now) {
    if (!inside(p)) return std::nullopt;
    Cell& c = cell(p);
    if (!yields(c.ground, want)) return std::nullopt;
    const bool dig = want == Matter::Earth;
    if (!dig && c.stock == 0) return std::nullopt;
    if (!dig) --c.stock;
    else c.ground = Ground::Bare;
    const auto id = static_cast<std::uint32_t>(pieces_.size());
    const std::uint32_t piece = make_piece(want, vary(want, seed_, id, cfg_.piece_spread), p, now);
    pieces_[piece].holder = by;
    return piece;
}

std::uint32_t Nature::make_piece(Matter m, const Properties& props, Vec2i pos, Tick now) {
    Piece pc;
    pc.id = static_cast<std::uint32_t>(pieces_.size());
    pc.matter = m;
    pc.props = props;
    pc.pos = pos;
    pc.born = now;
    pieces_.push_back(pc);
    return pc.id;
}

const Fire* Nature::fire_near(Vec2i p, int radius) const {
    for (const Fire& f : fires_)
        if (f.fuel_hours > 0.0f && chebyshev(f.pos, p) <= radius) return &f;
    return nullptr;
}

void Nature::advance_air(Tick now) {
    advance_weather(env_.weather, env_.climate, seed_, now);
    env_.air_c = air_temperature(env_.climate, env_.weather.sky, now);
    const auto spell = static_cast<std::uint32_t>(now / kSpellTicks);
    if (spell != env_.wind_spell) {
        Rng rng(mix_seed(seed_, kWindStream), spell);
        const float base = rng.unit();
        const float keep = rng.unit();
        // Mostly light air, sometimes strong, rarely a gale; storms bring more.
        const float gust = base * base * base;
        float w = env_.wind_spell == 0xFFFFFFFFu || keep > 0.6f ? gust : 0.5f * (env_.wind + gust);
        if (env_.raining()) w = std::min(1.0f, w + 0.15f);
        env_.wind = w;
        if (rng.chance(0.3f)) env_.wind_from = static_cast<Dir>(rng.below(4));
        env_.wind_spell = spell;
    }
}

void Nature::hourly(Tick now) {
    Rng rng(mix_seed(seed_, 0x9E0ull), now);
    const float grow = growth_factor(env_.weather.sky, env_.air_c);
    for (Cell& c : cells_) {
        if (c.stock < c.stock_max && rng.chance(cfg_.regrow_per_hour * grow)) ++c.stock;
        // Bare ground slowly grows grass again.
        if (c.ground == Ground::Bare && rng.chance(0.004f * grow)) c.ground = Ground::Grass;
    }
    std::erase_if(fires_, [](const Fire& f) { return f.fuel_hours <= 0.0f; });
}

}  // namespace ase::genesis
