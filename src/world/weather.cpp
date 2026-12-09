#include "world/weather.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/rng.hpp"

namespace ase {

namespace {

constexpr float kTau = 2.0f * std::numbers::pi_v<float>;
constexpr std::uint64_t kWeatherStream = 0x57EA7E1ull;

bool morning_spell(std::uint32_t spell) { return spell % 4 <= 1; }

}  // namespace

const char* to_string(Sky s) {
    switch (s) {
        case Sky::Clear: return "clear";
        case Sky::Cloudy: return "cloudy";
        case Sky::Rain: return "rain";
        case Sky::Snow: return "snow";
        case Sky::Fog: return "fog";
    }
    return "?";
}

const char* to_string(Season s) {
    switch (s) {
        case Season::Spring: return "spring";
        case Season::Summer: return "summer";
        case Season::Autumn: return "autumn";
        case Season::Winter: return "winter";
    }
    return "?";
}

float year_phase(const WeatherConfig& cfg, Tick tick) {
    const double days = static_cast<double>(tick) / kTicksPerDay;
    const double year = days / std::max(1, cfg.season_days);
    return static_cast<float>(year - std::floor(year));
}

Season season_at(const WeatherConfig& cfg, Tick tick) {
    return static_cast<Season>(std::min(3, static_cast<int>(year_phase(cfg, tick) * 4.0f)));
}

float air_temperature(const WeatherConfig& cfg, Sky sky, Tick tick) {
    float swing = 1.0f, offset = 0.0f;
    switch (sky) {
        case Sky::Clear: break;
        case Sky::Cloudy: swing = 0.6f; offset = -0.5f; break;
        case Sky::Rain: swing = 0.35f; offset = -2.0f; break;
        case Sky::Snow: swing = 0.4f; offset = -2.5f; break;
        case Sky::Fog: swing = 0.5f; offset = -1.0f; break;
    }
    const float t = static_cast<float>(tick % kTicksPerDay) / kTicksPerDay;
    const float season = cfg.season_c * std::sin(kTau * (year_phase(cfg, tick) - 0.125f));
    return cfg.mean_c + season + swing * cfg.day_c * std::sin(kTau * (t - 0.375f)) + offset;
}

Sky draw_sky(const WeatherConfig& cfg, std::uint64_t seed, std::uint32_t spell, Sky previous) {
    Rng rng(mix_seed(seed, kWeatherStream), spell);
    const Tick middle = static_cast<Tick>(spell) * kSpellTicks + kSpellTicks / 2;
    const bool freezing = air_temperature(cfg, Sky::Rain, middle) < 1.0f;
    const float keep = rng.unit();
    const float draw = rng.unit();
    if (keep < cfg.persistence && (previous != Sky::Fog || morning_spell(spell))) {
        if (previous == Sky::Rain || previous == Sky::Snow) return freezing ? Sky::Snow : Sky::Rain;
        return previous;
    }
    if (draw < cfg.wetness) return freezing ? Sky::Snow : Sky::Rain;
    const float dry = (draw - cfg.wetness) / std::max(1e-6f, 1.0f - cfg.wetness);
    if (morning_spell(spell) && dry < 0.15f) return Sky::Fog;
    return dry < 0.6f ? Sky::Clear : Sky::Cloudy;
}

void advance_weather(Weather& w, const WeatherConfig& cfg, std::uint64_t seed, Tick tick) {
    const auto spell = static_cast<std::uint32_t>(tick / kSpellTicks);
    while (w.next_spell <= spell) {
        w.sky = draw_sky(cfg, seed, w.next_spell, w.sky);
        ++w.spells[static_cast<std::size_t>(w.sky)];
        ++w.next_spell;
    }
}

float exposure(Sky sky, float temperature_c) {
    const float cold = std::clamp((8.0f - temperature_c) / 16.0f, 0.0f, 1.0f) * 0.7f;
    float wet = 0.0f;
    if (sky == Sky::Rain) wet = 0.45f;
    else if (sky == Sky::Snow) wet = 0.35f;
    else if (sky == Sky::Fog) wet = 0.05f;
    return std::clamp(cold + wet, 0.0f, 1.0f);
}

float walking_pace(Sky sky) {
    switch (sky) {
        case Sky::Rain: return 0.85f;
        case Sky::Snow: return 0.6f;
        case Sky::Fog: return 0.9f;
        default: return 1.0f;
    }
}

float growth_factor(Sky sky, float temperature_c) {
    if (temperature_c < 0.0f || sky == Sky::Snow) return 0.0f;
    if (temperature_c < 5.0f) return 0.4f;
    if (sky == Sky::Rain) return 1.4f;
    return 1.0f;
}

}  // namespace ase
