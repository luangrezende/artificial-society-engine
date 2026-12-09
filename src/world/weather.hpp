#pragma once

#include <array>
#include <cstdint>

#include "core/config.hpp"
#include "core/types.hpp"

namespace ase {

enum class Sky : std::uint8_t { Clear, Cloudy, Rain, Snow, Fog };
inline constexpr std::size_t kSkyCount = 5;
const char* to_string(Sky s);

enum class Season : std::uint8_t { Spring, Summer, Autumn, Winter };
const char* to_string(Season s);

inline constexpr int kSpellTicks = kTicksPerDay / 4;

struct Weather {
    Sky sky = Sky::Clear;
    std::uint32_t next_spell = 0;  // index of the next six-hour spell whose sky is still to be drawn
    std::array<std::uint32_t, kSkyCount> spells{};  // spells drawn so far, by sky
    std::uint32_t chills = 0;  // illnesses caught from exposure
};

// Position in the year, [0, 1): spring starts at 0, mid-summer is 0.375, mid-winter 0.875.
float year_phase(const WeatherConfig& cfg, Tick tick);
Season season_at(const WeatherConfig& cfg, Tick tick);
float air_temperature(const WeatherConfig& cfg, Sky sky, Tick tick);

// The sky of one spell depends only on the seed, the spell index and the sky before it.
Sky draw_sky(const WeatherConfig& cfg, std::uint64_t seed, std::uint32_t spell, Sky previous);
// Draws every spell that has started by `tick`.
void advance_weather(Weather& w, const WeatherConfig& cfg, std::uint64_t seed, Tick tick);

// How hard the weather bears on someone in the open, 0 (mild and dry) to 1 (freezing or soaked).
float exposure(Sky sky, float temperature_c);
// Share of the usual walking distance covered in a tick.
float walking_pace(Sky sky);
// Multiplies the regrowth chance of living ground (fields, bushes, grass, forest).
float growth_factor(Sky sky, float temperature_c);

}  // namespace ase
