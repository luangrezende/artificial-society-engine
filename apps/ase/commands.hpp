#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/config.hpp"

namespace ase::app {

struct Args {
    std::string command = "repl";
    std::optional<std::filesystem::path> config;
    std::optional<int> days;
    std::optional<int> population;
    std::optional<std::string> mode;
    std::optional<std::uint64_t> seed;
    std::optional<std::filesystem::path> log;
    std::optional<std::filesystem::path> load;
    std::optional<std::filesystem::path> out;
    std::optional<std::string> sizes;
    std::vector<std::string> sets;  // key.path=value
    int requests = 64;
    bool quiet = false;
    bool no_log = false;  // run without history.db and export, for long runs at scale
};

Args parse_args(int argc, char** argv);
EngineConfig resolve_config(const Args& a);

int cmd_run(const Args& a);
int cmd_replay(const Args& a);
int cmd_bench_scale(const Args& a);
int cmd_bench_infer(const Args& a);
int cmd_bench_brain(const Args& a);
int cmd_bench_psyche(const Args& a);
int cmd_bench_observatory(const Args& a);
int cmd_sysinfo();
int cmd_export(const Args& a);
int cmd_repl(const Args& a);
int cmd_genesis_lab(const Args& a);

}  // namespace ase::app
