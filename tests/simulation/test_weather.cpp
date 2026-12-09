#include <gtest/gtest.h>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"
#include "world/weather.hpp"

using namespace ase;

namespace {

EngineConfig weather_config(int population = 10, std::uint64_t seed = 7) {
    auto cfg = test::small_config(population, seed);
    cfg.weather.enabled = true;
    return cfg;
}

std::unique_ptr<Simulation> make_sim(EngineConfig cfg) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

Tick at(const WeatherConfig& cfg, float year_phase, int hour) {
    const auto day = static_cast<Tick>(year_phase * static_cast<float>(cfg.season_days));
    return day * kTicksPerDay + static_cast<Tick>(hour) * kTicksPerHour;
}

std::array<std::uint32_t, kSkyCount> sky_counts(const WeatherConfig& cfg, std::uint64_t seed, std::uint32_t spells) {
    std::array<std::uint32_t, kSkyCount> n{};
    Sky sky = Sky::Clear;
    for (std::uint32_t i = 0; i < spells; ++i) {
        sky = draw_sky(cfg, seed, i, sky);
        ++n[static_cast<std::size_t>(sky)];
    }
    return n;
}

// A living adult standing in the open, away from home and from any building.
AgentId outdoors(WorldState& s) {
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.home[a] == kNoBuilding) continue;
        const Vec2i home = s.world.building(s.pop.home[a])->pos;
        for (int y = 0; y < s.world.height(); ++y)
            for (int x = 0; x < s.world.width(); ++x) {
                const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
                if (chebyshev(p, home) > 3 && s.world.at(p).building == kNoBuilding && passable(s.world, p)) {
                    s.pop.pos[a] = p;
                    return a;
                }
            }
    }
    return kNoAgent;
}

}  // namespace

TEST(Weather, IsOffByDefaultAndLeavesNoTrace) {
    auto sim = make_sim(test::small_config());
    sim->run_ticks(kTicksPerDay);
    EXPECT_FALSE(sim->state().cfg.weather.enabled);
    EXPECT_EQ(sim->frame().sky, -1);
    EXPECT_FALSE(config_to_json(sim->state().cfg).contains("weather"));
    EXPECT_FALSE(sim->metrics_json().contains("weather"));
    EXPECT_EQ(sim->state().world.weather.next_spell, 0u);
}

TEST(Weather, WinterIsColderThanSummerAndAfternoonWarmerThanDawn) {
    const WeatherConfig cfg{.enabled = true};
    EXPECT_LT(air_temperature(cfg, Sky::Clear, at(cfg, 0.875f, 15)), air_temperature(cfg, Sky::Clear, at(cfg, 0.375f, 15)));
    EXPECT_GT(air_temperature(cfg, Sky::Clear, at(cfg, 0.375f, 15)), air_temperature(cfg, Sky::Clear, at(cfg, 0.375f, 5)));
    EXPECT_LT(air_temperature(cfg, Sky::Rain, at(cfg, 0.375f, 15)), air_temperature(cfg, Sky::Clear, at(cfg, 0.375f, 15)));
    EXPECT_EQ(season_at(cfg, at(cfg, 0.1f, 12)), Season::Spring);
    EXPECT_EQ(season_at(cfg, at(cfg, 0.9f, 12)), Season::Winter);
}

TEST(Weather, SkyIsAPureFunctionOfSeedSpellAndPreviousSky) {
    const WeatherConfig cfg{.enabled = true};
    for (std::uint32_t spell = 0; spell < 200; ++spell)
        EXPECT_EQ(draw_sky(cfg, 9, spell, Sky::Cloudy), draw_sky(cfg, 9, spell, Sky::Cloudy));
    EXPECT_NE(sky_counts(cfg, 1, 400), sky_counts(cfg, 2, 400));
}

TEST(Weather, PrecipitationFallsAsSnowOnlyWhenFreezing) {
    WeatherConfig cold{.enabled = true, .mean_c = -15.0f, .season_c = 0.0f, .wetness = 1.0f, .persistence = 0.0f};
    WeatherConfig warm = cold;
    warm.mean_c = 25.0f;
    const auto c = sky_counts(cold, 3, 200), w = sky_counts(warm, 3, 200);
    EXPECT_EQ(c[static_cast<std::size_t>(Sky::Snow)], 200u);
    EXPECT_EQ(w[static_cast<std::size_t>(Sky::Rain)], 200u);
}

TEST(Weather, DryClimateNeverRainsAndWetnessSetsTheShareOfWetSpells) {
    WeatherConfig dry{.enabled = true, .wetness = 0.0f, .persistence = 0.0f};
    const auto d = sky_counts(dry, 5, 1000);
    EXPECT_EQ(d[static_cast<std::size_t>(Sky::Rain)] + d[static_cast<std::size_t>(Sky::Snow)], 0u);
    WeatherConfig half = dry;
    half.wetness = 0.5f;
    const auto h = sky_counts(half, 5, 4000);
    const double wet = (h[static_cast<std::size_t>(Sky::Rain)] + h[static_cast<std::size_t>(Sky::Snow)]) / 4000.0;
    EXPECT_NEAR(wet, 0.5, 0.05);
}

TEST(Weather, FogFormsOnlyInTheMorningSpells) {
    WeatherConfig cfg{.enabled = true, .wetness = 0.0f, .persistence = 0.0f};
    for (std::uint32_t spell = 0; spell < 2000; ++spell)
        if (spell % 4 >= 2) EXPECT_NE(draw_sky(cfg, 11, spell, Sky::Clear), Sky::Fog) << spell;
}

TEST(Weather, AdvanceDrawsEveryStartedSpellOnce) {
    const WeatherConfig cfg{.enabled = true};
    Weather w;
    advance_weather(w, cfg, 4, 0);
    EXPECT_EQ(w.next_spell, 1u);
    advance_weather(w, cfg, 4, 3 * kTicksPerDay - 1);
    EXPECT_EQ(w.next_spell, 12u);
    std::uint32_t total = 0;
    for (auto n : w.spells) total += n;
    EXPECT_EQ(total, 12u);
}

TEST(Weather, SnowSlowsWalkingAndFrostStopsRegrowth) {
    EXPECT_LT(walking_pace(Sky::Snow), walking_pace(Sky::Rain));
    EXPECT_LT(walking_pace(Sky::Rain), walking_pace(Sky::Clear));
    EXPECT_EQ(growth_factor(Sky::Clear, -2.0f), 0.0f);
    EXPECT_EQ(growth_factor(Sky::Snow, 2.0f), 0.0f);
    EXPECT_GT(growth_factor(Sky::Rain, 18.0f), growth_factor(Sky::Clear, 18.0f));
    EXPECT_EQ(growth_factor(Sky::Clear, 18.0f), 1.0f);
}

TEST(Weather, FrozenGroundGrowsNothingBack) {
    auto sim = make_sim(test::small_config());
    World& w = sim->state().world;
    for (auto& t : w.tiles())
        if (t.terrain == Terrain::Field || t.terrain == Terrain::Bush) t.amount = 0;
    const auto before = w.tile_stock();
    Rng rng(1);
    ResourceLedger ledger;
    for (int i = 0; i < 50; ++i) w.regenerate(rng, ledger, ResourceLevel::Normal, 0.0f);
    EXPECT_EQ(ledger.regenerated[idx(Resource::Food)], 0);
    EXPECT_EQ(w.tile_stock()[idx(Resource::Food)], before[idx(Resource::Food)]);
}

TEST(Weather, FreezingOpenAirHurtsAndSaddensButAHomeShelters) {
    auto cfg = weather_config();
    cfg.weather.mean_c = -20.0f;
    cfg.weather.season_c = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    s.world.weather.sky = Sky::Snow;
    const AgentId out = outdoors(s);
    ASSERT_NE(out, kNoAgent);
    AgentId in = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (a != out && s.pop.alive[a] && s.pop.home[a] != kNoBuilding) { in = a; break; }
    ASSERT_NE(in, kNoAgent);
    s.pop.pos[in] = s.world.building(s.pop.home[in])->pos;
    for (AgentId a : {out, in}) {
        s.pop.health[a] = 50.0f;
        s.pop.emotions[a].happiness = 0.8f;
    }
    for (int i = 0; i < 30; ++i) {
        for (AgentId a : {out, in}) s.pop.needs[a] = Needs{};
        tick_needs(s);
    }
    EXPECT_LT(s.pop.health[out], 50.0f);
    EXPECT_GT(s.pop.health[in], 50.0f);
    EXPECT_LT(s.pop.emotions[out].happiness, s.pop.emotions[in].happiness);
}

TEST(Weather, LongExposureBringsAChillInTheModernVillage) {
    auto cfg = weather_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease_arrival = 0.0f;
    cfg.weather.chill_per_hour = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    AgentId a = kNoAgent;
    for (AgentId b = 0; b < s.pop.size(); ++b)
        if (s.pop.alive[b] && !s.modern.people[b].sick()) { a = b; break; }
    ASSERT_NE(a, kNoAgent);
    for (int i = 0; i < kTicksPerDay && !s.modern.people[a].sick(); ++i) {
        s.world.clock.tick = static_cast<Tick>(i);
        modern_exposure(s, a, 1.0f);
    }
    EXPECT_TRUE(s.modern.people[a].sick());
    EXPECT_EQ(s.world.weather.chills, 1u);
}

TEST(Weather, NoExposureNoChill) {
    auto cfg = weather_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.weather.chill_per_hour = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    for (int i = 0; i < kTicksPerDay; ++i)
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.alive[a]) modern_exposure(s, a, 0.0f);
    EXPECT_EQ(s.world.weather.chills, 0u);
}

TEST(Weather, SameSeedGivesTheSameWorldAndTheFrameShowsTheSky) {
    auto a = make_sim(weather_config());
    auto b = make_sim(weather_config());
    a->run_ticks(2 * kTicksPerDay);
    b->run_ticks(2 * kTicksPerDay);
    EXPECT_EQ(state_hash(a->state()), state_hash(b->state()));
    EXPECT_EQ(a->state().world.weather.next_spell, 8u);
    const auto f = a->frame();
    EXPECT_EQ(f.sky, static_cast<int>(a->state().world.weather.sky));
    EXPECT_FLOAT_EQ(f.temperature_c, air_temperature(a->state()));
    const auto m = a->metrics_json();
    ASSERT_TRUE(m.contains("weather"));
    EXPECT_EQ(m["weather"]["sky"], to_string(a->state().world.weather.sky));
}

TEST(Weather, SnapshotKeepsTheSkyAndItsHistory) {
    auto sim = make_sim(weather_config());
    sim->run_ticks(3 * kTicksPerDay + 7);
    const auto dir = test::temp_dir("weather-snap");
    save_snapshot(sim->state(), dir / "w.snap");
    WorldState loaded;
    load_snapshot(loaded, dir / "w.snap");
    EXPECT_TRUE(loaded.cfg.weather.enabled);
    EXPECT_EQ(loaded.world.weather.sky, sim->state().world.weather.sky);
    EXPECT_EQ(loaded.world.weather.next_spell, sim->state().world.weather.next_spell);
    EXPECT_EQ(loaded.world.weather.spells, sim->state().world.weather.spells);
    EXPECT_EQ(state_hash(loaded), state_hash(sim->state()));
}

TEST(Weather, TheInhabitantsFeelTheSeasonAndTheSky) {
    auto on = make_sim(weather_config());
    auto& s = on->state();
    s.world.weather.sky = Sky::Rain;
    const ObservationLimits lim{};
    const auto prompt = render_prompt(observe(s, 0, Trigger::Morning, lim));
    EXPECT_NE(prompt.find("raining"), std::string::npos);
    EXPECT_NE(prompt.find("spring"), std::string::npos);

    auto off = make_sim(test::small_config());
    const auto plain = render_prompt(observe(off->state(), 0, Trigger::Morning, lim));
    EXPECT_EQ(plain.find("raining"), std::string::npos);
    EXPECT_EQ(plain.find("spring"), std::string::npos);
}

TEST(Weather, ConfigRoundTripsAndRejectsNonsense) {
    auto cfg = weather_config();
    cfg.weather.wetness = 0.45f;
    const auto back = config_from_json(config_to_json(cfg));
    EXPECT_TRUE(back.weather.enabled);
    EXPECT_FLOAT_EQ(back.weather.wetness, 0.45f);
    auto j = config_to_json(cfg);
    j["weather"]["wetness"] = 1.5f;
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
    j["weather"]["wetness"] = 0.3f;
    j["weather"]["season_days"] = 0;
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
}

TEST(Weather, AModernVillageFileHasWeatherUnlessItTurnsItOff) {
    nlohmann::json modern = {{"world", {{"scenario", "modern_village"}}}};
    EXPECT_TRUE(config_from_json(modern).weather.enabled);
    modern["weather"] = {{"enabled", false}};
    const auto off = config_from_json(modern);
    EXPECT_FALSE(off.weather.enabled);
    EXPECT_FALSE(config_from_json(config_to_json(off)).weather.enabled);
    EXPECT_FALSE(config_from_json(nlohmann::json{{"world", {{"scenario", "established_village"}}}}).weather.enabled);
}
