#pragma once

#include <chrono>
#include <filesystem>
#include <random>
#include <string>

#include "core/config.hpp"
#include "core/rng.hpp"

namespace ase::test {

inline std::filesystem::path temp_dir(const std::string& name) {
    static Rng rng(std::random_device{}(), static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto p = std::filesystem::temp_directory_path() / ("ase-test-" + name + "-" + std::to_string(rng.next_u32()));
    std::filesystem::create_directories(p);
    return p;
}

inline EngineConfig small_config(int population = 10, std::uint64_t seed = 7) {
    EngineConfig c;
    c.name = "test";
    c.population.size = population;
    c.world.width = c.world.height = 64;
    c.simulation.seed = seed;
    c.simulation.autosave_every_days = 0;
    c.cognition.mode = CognitionMode::Baseline;
    c.output_dir = temp_dir("run");
    return c;
}

}  // namespace ase::test
