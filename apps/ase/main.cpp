#include <exception>
#include <iostream>

#include "commands.hpp"

namespace {
constexpr const char* kUsage =
    "usage: ase [repl|run|replay|bench-scale|bench-infer|bench-brain|bench-psyche|bench-observatory|genesis-lab|export|sysinfo|help] [--config file.json] [--days N]\n"
    "           [--population N] [--mode baseline|hybrid|pure_llm] [--seed N] [--log history.db]\n"
    "           [--load society.snap] [--set life.fertility=0.3 ...] [--out dir] [--sizes 10,100,1000] [--requests N] [--quiet] [--no-log]\n";
}

int main(int argc, char** argv) {
    try {
        auto args = ase::app::parse_args(argc, argv);
        if (args.command == "help") {
            std::cout << kUsage;
            return 0;
        }
        if (args.command == "run") return ase::app::cmd_run(args);
        if (args.command == "replay") return ase::app::cmd_replay(args);
        if (args.command == "bench-scale") return ase::app::cmd_bench_scale(args);
        if (args.command == "bench-brain") return ase::app::cmd_bench_brain(args);
        if (args.command == "bench-psyche") return ase::app::cmd_bench_psyche(args);
        if (args.command == "bench-observatory") return ase::app::cmd_bench_observatory(args);
        if (args.command == "bench-infer") return ase::app::cmd_bench_infer(args);
        if (args.command == "sysinfo") return ase::app::cmd_sysinfo();
        if (args.command == "export") return ase::app::cmd_export(args);
        if (args.command == "repl") return ase::app::cmd_repl(args);
        if (args.command == "genesis-lab") return ase::app::cmd_genesis_lab(args);
        std::cerr << "unknown command: " << args.command << "\n" << kUsage;
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
