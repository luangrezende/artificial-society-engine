#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <thread>

#include <algorithm>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "../../apps/common/texts_pt.hpp"
#include "actions/actions.hpp"
#include "ase/host.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"
#include "world/buildings.hpp"
#include "world/world.hpp"

namespace ase {
namespace {

bool eventually(const std::function<bool()>& pred, std::chrono::milliseconds limit = std::chrono::seconds(10)) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

HostOptions options(int population = 10) {
    HostOptions o;
    o.config_json = config_to_json(test::small_config(population)).dump();
    return o;
}

std::uint64_t tick_of(const Host& h) { return h.frame()->tick; }

TEST(Host, PublishesAFrameAndSummaryBeforeTheClockRuns) {
    Host h(options());
    auto f = h.frame();
    ASSERT_TRUE(f);
    ASSERT_TRUE(h.summary());
    EXPECT_FALSE(h.running());
    EXPECT_EQ(f->agents.size(), 10u);
    const auto tiles = static_cast<std::size_t>(f->width) * static_cast<std::size_t>(f->height);
    EXPECT_EQ(f->terrain.size(), tiles);
    EXPECT_EQ(f->amount.size(), tiles);
    EXPECT_EQ(f->capacity.size(), tiles);
    EXPECT_EQ(h.summary()->total, 10u);
}

TEST(Host, TerrainNamesMatchTheEngine) {
    for (std::size_t i = 0; i < view::kTerrainNames.size(); ++i)
        EXPECT_EQ(view::kTerrainNames[i], to_string(static_cast<Terrain>(i)));
}

TEST(Host, BuildingMaterialsMirrorTheBuildingTable) {
    const auto rows = building_table();
    const auto materials = Host::building_materials();
    ASSERT_EQ(materials.size(), rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        EXPECT_EQ(materials[i].kind, rows[i].name);
        EXPECT_EQ(materials[i].wood, rows[i].cost.wood);
        EXPECT_EQ(materials[i].stone, rows[i].cost.stone);
        EXPECT_EQ(materials[i].brick, rows[i].cost.brick);
        EXPECT_EQ(materials[i].flats, rows[i].flats);
    }
    const auto apartment = std::ranges::find(materials, std::string("apartment"), &view::BuildingMaterials::kind);
    ASSERT_NE(apartment, materials.end());
    EXPECT_GT(apartment->brick, 0);
    EXPECT_GT(apartment->flats, 1);
}

TEST(Host, QueuedStepsRunWhilePaused) {
    Host h(options());
    h.step(5);
    EXPECT_TRUE(eventually([&] { return tick_of(h) == 5; }));
    EXPECT_FALSE(h.running());
}

TEST(Host, PlayAndPauseControlTheClock) {
    Host h(options());
    h.set_speed(0);
    h.play();
    EXPECT_TRUE(eventually([&] { return tick_of(h) > 3; }));
    h.pause();
    h.execute("step 0");  // waits for the tick in flight
    const auto t = tick_of(h);
    h.step(1);
    EXPECT_TRUE(eventually([&] { return tick_of(h) >= t + 1; }));
    h.execute("step 0");
    EXPECT_EQ(tick_of(h), t + 1);
    EXPECT_FALSE(h.running());
}

TEST(Host, LiveSettingReachesTheRunningWorld) {
    Host h(options());
    ASSERT_EQ(h.set("cognition.memory_items", std::int64_t{9}), "");
    ASSERT_EQ(h.set("communication.mode", std::string("limited")), "");
    EXPECT_TRUE(eventually([&] {
        auto j = nlohmann::json::parse(h.config_json(true));
        return j["cognition"]["memory_items"] == 9 && j["communication"]["mode"] == "limited";
    }));
    EXPECT_FALSE(h.restart_pending());
}

TEST(Host, LiveSettingIsRecordedInTheHistoryAtTheTickItTookEffect) {
    const auto cfg = test::small_config(10);
    HostOptions o;
    o.config_json = config_to_json(cfg).dump();
    {
        Host h(o);
        h.step(3);
        ASSERT_TRUE(eventually([&] { return tick_of(h) == 3; }));
        ASSERT_EQ(h.set("life.household_cap", std::int64_t{5}), "");
        ASSERT_TRUE(eventually([&] { return nlohmann::json::parse(h.config_json(true))["life"]["household_cap"] == 5; }));
        h.step(2);
        ASSERT_TRUE(eventually([&] { return tick_of(h) == 5; }));
    }
    const auto changes = EventLog::load_setting_changes(cfg.output_dir / "history.db");
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0].tick, 3u);
    const auto patch = nlohmann::json::parse(changes[0].patch);
    ASSERT_EQ(patch.size(), 1u);
    EXPECT_EQ(patch[0]["path"], "/life/household_cap");
    EXPECT_EQ(patch[0]["value"], 5);
}

TEST(Host, StepCommandAppliesAPendingLiveSettingBeforeItsFirstTick) {
    const auto cfg = test::small_config(10);
    HostOptions o;
    o.config_json = config_to_json(cfg).dump();
    {
        Host h(o);
        h.execute("step 3");
        ASSERT_EQ(h.set("life.household_cap", std::int64_t{6}), "");
        h.execute("step 2");
    }
    const auto changes = EventLog::load_setting_changes(cfg.output_dir / "history.db");
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0].tick, 3u);
}

TEST(Host, RestartSettingWaitsForANewWorld) {
    Host h(options());
    ASSERT_EQ(h.set("population", std::int64_t{12}), "");
    EXPECT_TRUE(h.restart_pending());
    EXPECT_EQ(h.frame()->agents.size(), 10u);
    EXPECT_EQ(nlohmann::json::parse(h.config_json(true))["population"], 10);
    h.restart();
    EXPECT_FALSE(h.restart_pending());
    EXPECT_EQ(h.frame()->agents.size(), 12u);
    EXPECT_EQ(tick_of(h), 0u);
}

TEST(Host, DiscardDropsOnlyStagedRestartValues) {
    Host h(options());
    ASSERT_EQ(h.set("population", std::int64_t{14}), "");
    ASSERT_EQ(h.set("cognition.memory_items", std::int64_t{8}), "");
    h.discard_staged();
    EXPECT_FALSE(h.restart_pending());
    auto all = h.settings();
    auto pop = std::ranges::find(all, std::string("population"), &Setting::key);
    EXPECT_EQ(std::get<std::int64_t>(pop->value), 10);
    auto mem = std::ranges::find(all, std::string("cognition.memory_items"), &Setting::key);
    EXPECT_EQ(std::get<std::int64_t>(mem->value), 8);
}

TEST(Host, SettingsReportStagedAndRunningValues) {
    Host h(options());
    ASSERT_EQ(h.set("population", std::int64_t{14}), "");
    auto all = h.settings();
    auto pop = std::ranges::find(all, std::string("population"), &Setting::key);
    EXPECT_EQ(std::get<std::int64_t>(pop->value), 14);
    EXPECT_EQ(std::get<std::int64_t>(pop->running), 10);
}

TEST(Host, RejectsInvalidSettings) {
    Host h(options());
    EXPECT_NE(h.set("world.width", std::int64_t{8}), "");
    EXPECT_NE(h.set("cognition.mode", std::string("telepathy")), "");
    EXPECT_NE(h.set("population", std::string("many")), "");
    EXPECT_NE(h.set("no.such.key", true), "");
    EXPECT_NE(h.set("cognition.inference.temperature", 9.0), "");
    EXPECT_FALSE(h.restart_pending());
}

TEST(Host, SettingsExposeEveryKeyWithItsValue) {
    Host h(options());
    auto all = h.settings();
    ASSERT_FALSE(all.empty());
    auto it = std::ranges::find(all, std::string("population"), &Setting::key);
    ASSERT_NE(it, all.end());
    EXPECT_EQ(std::get<std::int64_t>(it->value), 10);
    EXPECT_EQ(it->apply, SettingApply::Restart);
    it = std::ranges::find(all, std::string("cognition.saturation"), &Setting::key);
    ASSERT_NE(it, all.end());
    EXPECT_EQ(it->apply, SettingApply::Live);
    EXPECT_FALSE(it->options.empty());
}

TEST(Host, ExecuteRunsTheReplCommands) {
    Host h(options());
    EXPECT_NE(h.execute("help").find("inspect agent"), std::string::npos);
    h.execute("step 3");
    EXPECT_EQ(tick_of(h), 3u);
    const auto inspect = h.execute("inspect agent 0");
    EXPECT_FALSE(inspect.empty());
    EXPECT_EQ(inspect.find("error"), std::string::npos) << inspect;
    EXPECT_NE(h.execute("teleport").find("unknown command"), std::string::npos);
    EXPECT_NE(h.execute("set cognition.memory_items 7").find("next tick"), std::string::npos);
    EXPECT_NE(h.execute("set population lots").find("error"), std::string::npos);
}

TEST(Host, WatchRepublishesAReadOnlyCommand) {
    Host h(options());
    const auto name = h.frame()->name(1);
    h.watch("inspect agent 1");
    EXPECT_TRUE(eventually([&] {
        auto out = h.watch_output();
        return out && out->find(name) != std::string::npos;
    }));
    h.watch({});
    EXPECT_FALSE(h.watch_output());
}

TEST(Host, WatchAgentPublishesStructuredDetail) {
    Host h(options());
    h.execute("step 30");
    const auto name = h.frame()->name(2);
    h.watch_agent(2);
    ASSERT_TRUE(eventually([&] { return h.agent_detail() != nullptr; }));
    const auto d = h.agent_detail();
    EXPECT_EQ(d->id, 2u);
    EXPECT_EQ(d->name, name);
    EXPECT_EQ(d->personality.size(), 13u);
    EXPECT_EQ(d->emotions.front().name, "happiness");
    EXPECT_FALSE(d->skills.empty());
    EXPECT_FALSE(d->action.empty());
    EXPECT_FALSE(d->prompt_user.empty());
    EXPECT_FALSE(d->allowed_actions.empty());
    ASSERT_FALSE(d->decisions.empty());
    for (const auto& r : d->decisions) {
        EXPECT_EQ(r.action.find('{'), std::string::npos) << "decision JSON leaked into the action name";
        EXPECT_FALSE(r.source.empty());
    }
    for (std::size_t i = 1; i < d->memories.size(); ++i) EXPECT_GE(d->memories[i - 1].tick, d->memories[i].tick);
    h.watch_agent(-1);
    EXPECT_FALSE(h.agent_detail());
}

TEST(Host, ReadRunsComparesFinishedWorldsAndToleratesOlderSummaries) {
    const auto root = test::temp_dir("runs");
    auto cfg = test::small_config(6, 11);
    cfg.output_dir = root / "05c" / "seed-11";
    {
        SimulationOptions o;
        o.autosave = false;
        Simulation sim(cfg, std::move(o));
        sim.initialize();
        sim.run_ticks(kTicksPerDay + 1);
        const nlohmann::json summary = {{"name", cfg.name},
                                        {"config", config_to_json(cfg)},
                                        {"wall_seconds", 0.5},
                                        {"state_hash", std::format("{:016x}", state_hash(sim.state()))},
                                        {"conservation_ok", sim.conservation_ok()},
                                        {"metrics", sim.metrics_json()}};
        std::ofstream(cfg.output_dir / "summary.json") << summary.dump();
    }
    std::filesystem::create_directories(root / "old");
    std::ofstream(root / "old" / "summary.json") << R"({"name": "old", "config": {"population": 30, "cognition": {"mode": "hybrid"}}, "metrics": {"alive": 28}})";
    std::filesystem::create_directories(root / "broken");
    std::ofstream(root / "broken" / "summary.json") << "{ not json";
    std::filesystem::create_directories(root / "a" / "b" / "c" / "d");
    std::ofstream(root / "a" / "b" / "c" / "d" / "summary.json") << R"({"name": "too deep"})";

    const auto runs = Host::read_runs(root);
    ASSERT_EQ(runs.size(), 2u);
    const auto& fresh = runs[0];
    EXPECT_EQ(fresh.path, "05c/seed-11");
    EXPECT_EQ(fresh.seed, 11);
    EXPECT_EQ(fresh.population, 6);
    EXPECT_EQ(fresh.mode, "baseline");
    EXPECT_EQ(fresh.day, 1);
    EXPECT_GE(fresh.alive, 0);
    EXPECT_GE(fresh.deaths, 0);
    EXPECT_EQ(fresh.conservation_ok, 1);
    EXPECT_EQ(fresh.state_hash.size(), 16u);
    EXPECT_FALSE(std::isnan(fresh.valid_rate));
    const auto& old = runs[1];
    EXPECT_EQ(old.path, "old");
    EXPECT_EQ(old.population, 30);
    EXPECT_EQ(old.alive, 28);
    EXPECT_EQ(old.births, -1);
    EXPECT_TRUE(std::isnan(old.wall_seconds));
    EXPECT_EQ(old.conservation_ok, -1);
    EXPECT_TRUE(Host::read_runs(root / "missing").empty());
}

TEST(Host, FailedRestartKeepsTheCurrentWorld) {
    Host h(options());
    h.execute("step 4");
    ASSERT_EQ(h.set("cognition.mode", std::string("hybrid")), "");
    ASSERT_EQ(h.set("cognition.inference.url", std::string("http://127.0.0.1:1")), "");
    ASSERT_EQ(h.set("cognition.inference.timeout_ms", std::int64_t{1000}), "");
    EXPECT_THROW(h.restart(), std::runtime_error);
    EXPECT_EQ(tick_of(h), 4u);
    EXPECT_TRUE(h.restart_pending());
    EXPECT_EQ(h.execute("inspect agent 0").find("error"), std::string::npos);
}

TEST(Host, FrameJsonCarriesTheWholeView) {
    Host h(options());
    auto f = h.frame();
    auto j = nlohmann::json::parse(frame_to_json(*f));
    EXPECT_EQ(j["width"], f->width);
    EXPECT_EQ(j["terrain"].size(), f->terrain.size());
    EXPECT_EQ(j["amount"].size(), f->amount.size());
    ASSERT_EQ(j["agents"].size(), f->agents.size());
    EXPECT_EQ(j["agents"][0]["name"], f->name(0));
    EXPECT_EQ(j["buildings"].size(), f->buildings.size());
    EXPECT_EQ(j["terrain_names"].size(), view::kTerrainNames.size());
}

TEST(Host, TownInfoListsEstablishmentsAndMaterialPrices) {
    auto cfg = test::small_config(10);
    cfg.world.scenario = "modern_village";
    const auto path = std::filesystem::temp_directory_path() / "ase_host_establishments.snap";
    {
        SimulationOptions so;
        so.write_log = false;
        so.autosave = false;
        Simulation sim(cfg, std::move(so));
        sim.initialize();
        auto& s = sim.state();
        AgentId owner = kNoAgent;
        for (AgentId a = 0; a < s.pop.size() && owner == kNoAgent; ++a)
            if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.modern.people[a].job != Occupation::Shopkeeper) owner = a;
        ASSERT_NE(owner, kNoAgent);
        auto grant = [&](AgentId a, std::int64_t money) {
            s.modern.ledger.initial += money - s.modern.people[a].money;
            s.modern.people[a].money = money;
        };
        auto site = [&](BuildingKind kind, AgentId by) {
            const auto spot = free_spot_near(s, s.world.plaza(), 10);
            EXPECT_TRUE(spot.has_value());
            const BuildingId id = s.world.add_building(kind, *spot, by, 0);
            s.world.building(id)->complete = false;
            return id;
        };
        std::vector<AgentId> others;
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (a != owner && s.pop.alive[a] && s.modern.people[a].job != Occupation::Shopkeeper) others.push_back(a);
        ASSERT_GE(others.size(), 3u);
        grant(owner, 5000);
        const BuildingId open_id = site(BuildingKind::Sawmill, owner);
        finish_site(s, owner, *s.world.building(open_id), 0);
        s.modern.people[others[0]].job = Occupation::Sawyer;
        s.modern.people[others[0]].workplace = open_id;
        s.world.building(open_id)->storage[idx(Resource::Wood)] = 7;
        s.ledger.imported[idx(Resource::Wood)] += 7;

        grant(others[1], 5000);
        const BuildingId closed_id = site(BuildingKind::Quarry, others[1]);
        finish_site(s, others[1], *s.world.building(closed_id), 0);
        for (auto& e : s.modern.establishments)
            if (e.building == closed_id) {
                s.modern.people[others[1]].money += e.cash;
                e.cash = 0;
                e.closed_day = 0;
            }
        s.modern.people[others[1]].workplace = closed_id;

        grant(others[2], 5000);
        begin_production_site(s, others[2], site(BuildingKind::Sawmill, others[2]));
        ASSERT_EQ(s.modern.establishments.size(), 3u);
        save_snapshot(s, path);
    }
    HostOptions o;
    o.config_json = config_to_json(cfg).dump();
    o.snapshot = path;
    Host h(o);
    h.watch_society(true);
    ASSERT_TRUE(eventually([&] { return h.society() != nullptr; }));
    const auto& town = h.society()->town;
    ASSERT_TRUE(town.on);
    ASSERT_EQ(town.establishments.size(), 2u) << "the site still being built is not listed";
    const auto& running = town.establishments[0];
    EXPECT_EQ(running.kind, "sawmill");
    EXPECT_FALSE(running.owner.empty());
    EXPECT_TRUE(running.open);
    EXPECT_EQ(running.cash, 1500);
    EXPECT_EQ(running.workers, 1);
    EXPECT_EQ(running.stock, 7);
    const auto& shut = town.establishments[1];
    EXPECT_EQ(shut.kind, "quarry");
    EXPECT_FALSE(shut.open);
    EXPECT_EQ(shut.workers, 0);
    EXPECT_EQ(shut.cash, 0);
    EXPECT_GT(town.material_price[0], 0);
    EXPECT_GT(town.material_import[0], 0);
    std::filesystem::remove(path);
}

TEST(Host, TownInfoListsShopsWithPricesAndService) {
    auto cfg = test::small_config(10);
    cfg.world.scenario = "modern_village";
    const auto path = std::filesystem::temp_directory_path() / "ase_host_shops.snap";
    {
        SimulationOptions so;
        so.write_log = false;
        so.autosave = false;
        Simulation sim(cfg, std::move(so));
        sim.initialize();
        auto& s = sim.state();
        auto open_shop = [&](BuildingKind kind, Vec2i at) {
            Establishment e;
            e.building = s.world.add_building(kind, at, kNoAgent, s.now());
            e.opened_day = 0;
            s.modern.establishments.push_back(e);
            return s.modern.establishments.size() - 1;
        };
        const auto spot = free_spot_near(s, s.world.plaza(), 10);
        ASSERT_TRUE(spot.has_value());
        const std::size_t bakery = open_shop(BuildingKind::Bakery, *spot);
        const auto spot2 = free_spot_near(s, *spot, 12);
        ASSERT_TRUE(spot2.has_value());
        const std::size_t shop = open_shop(BuildingKind::Shop, *spot2);
        auto& b = shelf_of(s, bakery);
        b.stock[static_cast<std::size_t>(Good::Bread)] = 14;
        b.price[static_cast<std::size_t>(Good::Bread)] = 7;
        b.served_yesterday = 23;
        s.modern.establishments[bakery].day_revenue = 120;
        auto& w = shelf_of(s, shop);
        w.stock[static_cast<std::size_t>(Good::Clothes)] = 3;
        w.price[static_cast<std::size_t>(Good::Clothes)] = 66;
        w.stock[static_cast<std::size_t>(Good::Household)] = 5;
        w.price[static_cast<std::size_t>(Good::Household)] = 95;
        auto& made = s.modern.commerce.ledger.made;
        made[static_cast<std::size_t>(Good::Bread)] += 14;
        made[static_cast<std::size_t>(Good::Clothes)] += 3;
        made[static_cast<std::size_t>(Good::Household)] += 5;
        save_snapshot(s, path);
    }
    HostOptions o;
    o.config_json = config_to_json(cfg).dump();
    o.snapshot = path;
    Host h(o);
    h.watch_society(true);
    ASSERT_TRUE(eventually([&] { return h.society() != nullptr; }));
    const auto& town = h.society()->town;
    ASSERT_EQ(town.establishments.size(), 2u);
    const auto& bakery = town.establishments[0];
    EXPECT_EQ(bakery.kind, "bakery");
    EXPECT_TRUE(bakery.commerce);
    EXPECT_EQ(bakery.stock, 14);
    EXPECT_EQ(bakery.shelf[0], 14);
    EXPECT_EQ(bakery.prices[0], 7);
    EXPECT_EQ(bakery.prices[2], 0) << "a bakery sells no clothes";
    EXPECT_GT(bakery.target[0], 0);
    EXPECT_EQ(bakery.target[2], 0);
    EXPECT_EQ(bakery.served_yesterday, 23);
    EXPECT_EQ(bakery.sales, 120);
    EXPECT_EQ(bakery.serves, 60);
    const auto& shop = town.establishments[1];
    EXPECT_EQ(shop.kind, "shop");
    EXPECT_EQ(shop.stock, 8);
    EXPECT_EQ(shop.shelf[2], 3);
    EXPECT_EQ(shop.prices[3], 95);
    EXPECT_GT(shop.target[2], 0);
    EXPECT_GT(shop.target[3], 0);
    EXPECT_EQ(shop.served_yesterday, 0);
    EXPECT_EQ(pt::building("bakery"), "padaria");
    EXPECT_EQ(pt::building("restaurant"), "restaurante");
    EXPECT_EQ(pt::building("shop"), "loja");
    EXPECT_EQ(pt::occupation("baker"), "Padeiro");
    EXPECT_EQ(pt::occupation("cook"), "Cozinheiro");
    EXPECT_EQ(pt::occupation("shop_assistant"), "Vendedor");
    EXPECT_EQ(pt::good_name(0), "pão");
    EXPECT_EQ(pt::good_name(1), "refeição");
    EXPECT_EQ(pt::good_name(2), "roupa");
    EXPECT_EQ(pt::good_name(3), "utilidades");
    std::filesystem::remove(path);
}

TEST(Host, TownInfoListsHomesWithCapacityAndRent) {
    auto cfg = test::small_config(12);
    cfg.world.scenario = "modern_village";
    const auto path = std::filesystem::temp_directory_path() / "ase_host_homes.snap";
    std::int64_t block = -1;
    int over = 0, homeless = 0, seekers = -1;
    {
        SimulationOptions so;
        so.write_log = false;
        so.autosave = false;
        Simulation sim(cfg, std::move(so));
        sim.initialize();
        auto& s = sim.state();
        std::vector<AgentId> grown;
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) grown.push_back(a);
        ASSERT_GE(grown.size(), 3u);
        const auto lot = housing_lot(s, s.world.plaza());
        ASSERT_TRUE(lot.has_value());
        const BuildingId id = s.world.add_building(BuildingKind::Apartment, *lot, grown[0], s.now());
        block = id;
        open_flats(s, *s.world.building(id));
        for (std::uint8_t f = 0; f < 2; ++f) {
            const AgentId tenant = grown[f + 1u];
            for (std::size_t i = 0; i < leases(s).size(); ++i)
                if (leases(s)[i].building == id && leases(s)[i].flat == f) sign_lease(s, i, tenant);
            s.pop.home[tenant] = id;
            s.pop.flat[tenant] = f;
        }
        // Flat 0 holds four; five live there.
        int moved = 0;
        for (AgentId a = 0; a < s.pop.size() && moved < 4; ++a)
            if (s.pop.alive[a] && a != grown[0] && a != grown[1] && a != grown[2]) {
                s.pop.home[a] = id;
                s.pop.flat[a] = 0;
                ++moved;
            }
        ASSERT_EQ(moved, 4);
        const BuildingId site = s.world.add_building(BuildingKind::HouseSmall, *housing_lot(s, s.world.plaza()), grown[0], s.now());
        s.world.building(site)->complete = false;
        for (const auto& b : s.world.buildings())
            if (b.complete && row_of(b.kind).family == Family::Housing)
                for (std::uint8_t f = 0; f < row_of(b.kind).flats; ++f) over += std::max(0, residents(s, b.id, f) - home_capacity(s, b.id));
        for (AgentId a = 0; a < s.pop.size(); ++a) homeless += s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.pop.home[a] == kNoBuilding;
        seekers = home_seekers(s);
        save_snapshot(s, path);
    }
    HostOptions o;
    o.config_json = config_to_json(cfg).dump();
    o.snapshot = path;
    Host h(o);
    h.watch_society(true);
    ASSERT_TRUE(eventually([&] { return h.society() != nullptr; }));
    const auto& town = h.society()->town;
    ASSERT_TRUE(town.on);
    const auto it = std::ranges::find_if(town.homes, [&](const view::HomeInfo& x) { return x.building == block; });
    ASSERT_NE(it, town.homes.end());
    EXPECT_EQ(it->kind, "apartment");
    EXPECT_FALSE(it->owner.empty());
    EXPECT_EQ(it->capacity, 24);
    EXPECT_EQ(it->flats, 6);
    EXPECT_EQ(it->flats_let, 2);
    EXPECT_EQ(it->residents, 6);
    EXPECT_GT(it->rent, 0);
    EXPECT_TRUE(std::ranges::none_of(town.homes, [](const view::HomeInfo& x) { return x.kind == "house_small"; }))
        << "an unfinished site is not a home";
    for (const auto& x : town.homes)
        if (x.kind == "house") EXPECT_EQ(x.capacity, 6);
    EXPECT_GE(over, 1);
    EXPECT_EQ(town.over_capacity, over);
    EXPECT_EQ(town.homeless, homeless);
    EXPECT_EQ(town.home_seekers, seekers);
    std::filesystem::remove(path);
}

TEST(Host, HomeTooltipReadsKindOwnerPlacesAndForABlockFlatsAndRent) {
    EXPECT_EQ(pt::home_tooltip(pt::place("apartment", {}), "Ana Silva", 6, 24, 6, 2, 11),
              "Prédio de apartamentos\nDono: Ana Silva\n6 de 24 lugares\nApartamentos alugados: 2 de 6\nAluguel: R$ 11 por dia");
    EXPECT_EQ(pt::home_tooltip(pt::place("house_small", {}), "", 2, 3, 1, 0, 0), "Casa pequena\nDono: ninguém\n2 de 3 lugares");
}

}  // namespace
}  // namespace ase
