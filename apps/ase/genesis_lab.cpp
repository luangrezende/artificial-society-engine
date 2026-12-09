#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>

#include <nlohmann/json.hpp>

#include "commands.hpp"
#include "genesis/lab.hpp"

namespace ase::app {

namespace {

using nlohmann::json;

json read_json(const std::filesystem::path& p) {
    std::ifstream in(p);
    if (!in) throw std::runtime_error("cannot open " + p.string());
    return json::parse(in);
}

void write_json(const std::filesystem::path& p, const json& j, int indent) {
    std::ofstream out(p);
    if (!out) throw std::runtime_error("cannot write " + p.string());
    out << j.dump(indent);
}

// One row per simulated day: what stands at the end of the day and the people's counters so far. Counters are
// cumulative so a reader can take any window by difference (rain sheltered over days 181-360, for example).
json day_row(const json& summary) {
    static constexpr const char* kMeans[] = {"home_rain_cover", "home_built_roof", "home_canopy_only", "health", "belief_error_all",
                                             "belief_pairs_known", "stability_loss", "brain_drift"};
    static constexpr const char* kCounters[] = {"rain_ticks", "rain_ticks_sheltered", "lived_ticks", "cold_ticks", "placements",
                                                "collapses_own", "told", "taught", "experiments", "eaten", "failed_acts"};
    const json& people = summary.at("people");
    json row = {{"day", summary.at("days")},
                {"alive", summary.at("alive")},
                {"elements_standing", summary.at("elements_standing")},
                {"discoveries", summary.at("discoveries").size()},
                {"misconceptions", summary.at("discoveries_by_kind").value("misconception", 0)}};
    for (const char* k : kMeans) row[k] = summary.at("means").at(k);
    double trust = 0;
    for (const json& p : people) trust += p.at("mean_trust").get<double>();
    row["mean_trust"] = people.empty() ? 0.0 : trust / static_cast<double>(people.size());
    json sums = json::object();
    double wet = 0, warmth = 0;
    for (const char* k : kCounters) {
        double s = 0;
        for (const json& p : people) s += p.at("counters").at(k).get<double>();
        sums[k] = s;
    }
    for (const json& p : people) {
        wet += p.at("counters").at("wet_sum").get<double>();
        warmth += p.at("counters").at("warmth_sum").get<double>();
    }
    sums["wet_sum"] = wet;
    sums["warmth_sum"] = warmth;
    row["counters"] = sums;
    return row;
}

}  // namespace

int cmd_genesis_lab(const Args& a) {
    genesis::Lab lab;
    const auto t0 = std::chrono::steady_clock::now();
    if (a.load) {
        if (a.config || !a.sets.empty() || a.population || a.seed)
            throw std::runtime_error("--load continues a saved lab as it was: --config, --set, --population and --seed do not apply");
        lab.load(read_json(*a.load));
    } else {
        json root = a.config ? read_json(*a.config) : json::object();
        if (!root.contains("genesis_lab")) root["genesis_lab"] = json::object();
        for (const std::string& s : a.sets) genesis::apply_setting(root, s);
        if (a.population) root["genesis_lab"]["people"] = *a.population;
        const auto cfg = genesis::lab_config_from_json(root);
        const std::uint64_t seed = a.seed.value_or(root.value("seed", std::uint64_t{1}));
        lab.init(cfg, seed);
    }
    const int days = a.days.value_or(10);
    json daily = json::array();
    std::vector<bool> was_alive;
    for (const genesis::Individual& p : lab.people()) was_alive.push_back(p.alive);
    for (int d = 0; d < days; ++d) {
        double air_sum = 0, air_min = 1e9;
        for (int t = 0; t < kTicksPerDay; ++t) {
            lab.step();
            air_sum += lab.nature().env().air_c;
            air_min = std::min<double>(air_min, lab.nature().env().air_c);
        }
        json row = day_row(lab.summary());
        row["air_c_mean"] = air_sum / kTicksPerDay;
        row["air_c_min"] = air_min;
        int food = 0;
        const int n = lab.nature().size();
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const genesis::Cell& cell = lab.nature().cell(Vec2i{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)});
                if (cell.ground == genesis::Ground::Bush) food += cell.stock;
            }
        row["bush_food_stock"] = food;
        json died = json::array();
        for (std::size_t i = 0; i < lab.people().size(); ++i) {
            const genesis::Individual& p = lab.people()[i];
            if (p.alive || !was_alive[i]) continue;
            was_alive[i] = false;
            const genesis::Harm h = genesis::harm_of(p.body);
            died.push_back({{"id", p.id}, {"name", p.name}, {"cold", h.cold > 0}, {"hunger", h.hunger > 0}, {"thirst", h.thirst > 0},
                            {"warmth", p.body.warmth}, {"hunger_level", p.body.hunger}, {"thirst_level", p.body.thirst}});
        }
        row["died"] = std::move(died);
        daily.push_back(std::move(row));
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    json summary = lab.summary();
    summary["wall_seconds"] = secs;
    summary["daily"] = std::move(daily);
    if (a.out) {
        std::filesystem::create_directories(*a.out);
        write_json(*a.out / "summary.json", summary, 1);
        write_json(*a.out / "lab.json", lab.save(), -1);
    }
    if (!a.quiet) {
        const auto& m = summary.at("means");
        std::printf("genesis-lab arm=%s people=%d seed=%llu days=%.1f alive=%d hash=%016llx (%.1fs)\n",
                    summary["config"]["arm"].get<std::string>().c_str(), lab.config().people,
                    static_cast<unsigned long long>(lab.seed()), summary["days"].get<double>(), summary["alive"].get<int>(),
                    static_cast<unsigned long long>(lab.state_hash()), secs);
        std::printf("  sheltered in rain %.2f | home rain cover %.2f | wet %.2f | warmth %.2f | belief error %.3f | discoveries %.1f\n",
                    m["rain_sheltered_share"].get<double>(), m["home_rain_cover"].get<double>(), m["mean_wet"].get<double>(),
                    m["mean_warmth"].get<double>(), m["belief_error_all"].get<double>(), m["discoveries"].get<double>());
        for (const auto& p : summary.at("people"))
            std::printf("  %-8s %s health %.2f cover %.2f sheltered %.2f known %2d err %.3f disc %d exp %u placed %u fell %u told %u\n",
                        p["name"].get<std::string>().c_str(), p["alive"].get<bool>() ? "alive" : "dead ",
                        p["health"].get<double>(), p["home_rain_cover"].get<double>(), p["rain_sheltered_share"].get<double>(),
                        p["belief_pairs_known"].get<int>(), p["belief_error_known"].get<double>(), p["discoveries"].get<int>(),
                        p["counters"]["experiments"].get<unsigned>(), p["counters"]["placements"].get<unsigned>(),
                        p["counters"]["collapses_own"].get<unsigned>(), p["counters"]["told"].get<unsigned>());
    }
    return 0;
}

}  // namespace ase::app
