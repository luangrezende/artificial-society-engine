#include <iostream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "ase/host.hpp"
#include "commands.hpp"

namespace ase::app {

int cmd_repl(const Args& a) {
    HostOptions opts;
    opts.config_json = config_to_json(resolve_config(a)).dump();
    opts.snapshot = a.load;
    Host host(std::move(opts));

    std::cout << host.execute("stats");
    std::cout << "type 'help' for commands. The clock is paused; 'start' runs it.\n";
    std::string line;
    while (std::cout << "> " << std::flush, std::getline(std::cin, line)) {
        if (auto err = host.take_error(); !err.empty()) std::cout << "simulation stopped: " << err << "\n";
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        if (cmd == "exit" || cmd == "quit") break;
        std::cout << host.execute(line);
    }
    host.pause();
    return 0;
}

}  // namespace ase::app
