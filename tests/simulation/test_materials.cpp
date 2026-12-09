#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "actions/actions.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

std::unique_ptr<Simulation> make_sim(EngineConfig cfg) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

EngineConfig modern_config(std::uint64_t seed = 42) {
    auto cfg = test::small_config(10, seed);
    cfg.world.scenario = "modern_village";
    return cfg;
}

}  // namespace

TEST(Materials, LedgerBalancesAtStart) {
    auto sim = make_sim(modern_config());
    const auto& s = sim->state();
    ASSERT_TRUE(s.modern.active());
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_EQ(modern_brick_total(s), 0);
    EXPECT_EQ(modern_clay_total(s), 0);
}

TEST(Materials, HeldIndexSeparatesBrickFromClay) {
    EXPECT_NE(held_index(Material::Brick), held_index(Material::Clay));
    EXPECT_EQ(held_index(Material::Brick), 0u);
    EXPECT_EQ(held_index(Material::Clay), 1u);
}

TEST(Materials, TotalsFollowWhatPeopleAndMarketHold) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.modern.people[0].held[held_index(Material::Brick)] = 5;
    s.modern.people[1].held[held_index(Material::Clay)] = 7;
    s.modern.market.brick_stock = 3;
    EXPECT_EQ(modern_brick_total(s), 8);
    EXPECT_EQ(modern_clay_total(s), 7);
    EXPECT_FALSE(modern_materials_ok(s));
    s.modern.materials.brick_made = 8;
    s.modern.materials.clay_dug = 7;
    EXPECT_TRUE(modern_materials_ok(s));
    s.modern.materials.brick_used = 2;
    EXPECT_FALSE(modern_materials_ok(s));
}

TEST(Materials, SnapshotRoundTripKeepsMaterialState) {
    auto sim = make_sim(modern_config(3));
    auto& s = sim->state();
    s.modern.people[0].held = {4, 2};
    s.modern.people[1].held = {1, 0};
    s.modern.market.brick_stock = 6;
    s.modern.market.material_price = {5, 9, 11};
    s.modern.market.cost_basis = {4, 8, 10};
    s.modern.materials.brick_made = 11;
    s.modern.materials.clay_dug = 5;
    s.modern.materials.clay_used = 3;
    ASSERT_TRUE(modern_materials_ok(s));
    const auto before = state_hash(s);
    const auto path = test::temp_dir("materials-snap") / "s.snap";
    sim->save(path);
    auto other = make_sim(test::small_config(3, 99));
    other->load(path);
    const auto& o = other->state().modern;
    EXPECT_EQ(o.people[0].held, (std::array<std::uint16_t, 2>{4, 2}));
    EXPECT_EQ(o.people[1].held, (std::array<std::uint16_t, 2>{1, 0}));
    EXPECT_EQ(o.market.brick_stock, 6);
    EXPECT_EQ(o.market.material_price, (std::array<std::int32_t, kTradedMaterials>{5, 9, 11}));
    EXPECT_EQ(o.market.cost_basis, (std::array<std::int32_t, kTradedMaterials>{4, 8, 10}));
    EXPECT_EQ(o.materials.brick_made, 11);
    EXPECT_EQ(o.materials.clay_dug, 5);
    EXPECT_EQ(o.materials.clay_used, 3);
    EXPECT_EQ(state_hash(other->state()), before);
}

TEST(Materials, HeldIndexRejectsMaterialsThatArePeopleNeverHold) {
    EXPECT_THROW(held_index(Material::Wood), std::invalid_argument);
    EXPECT_THROW(held_index(Material::Stone), std::invalid_argument);
    EXPECT_THROW(held_index(Material::Count), std::invalid_argument);
}

TEST(Materials, HashSeesMaterialState) {
    auto sim = make_sim(modern_config());
    const auto base = state_hash(sim->state());
    auto changes = [&](auto&& perturb) {
        auto other = make_sim(modern_config());
        perturb(other->state().modern);
        return state_hash(other->state()) != base;
    };
    EXPECT_TRUE(changes([](ModernSystem& m) { m.people[0].held[0] = 1; }));
    EXPECT_TRUE(changes([](ModernSystem& m) { m.people[0].held[1] = 1; }));
    EXPECT_TRUE(changes([](ModernSystem& m) { m.market.brick_stock = 1; }));
    EXPECT_TRUE(changes([](ModernSystem& m) { m.market.material_price[2] += 1; }));
    EXPECT_TRUE(changes([](ModernSystem& m) { m.market.cost_basis[1] = 7; }));
    EXPECT_TRUE(changes([](ModernSystem& m) { m.materials.brick_imported = 1; }));
}

TEST(Materials, ImportOnlyPriceSitsAboveBase) {
    auto cfg = modern_config(1);
    cfg.modern.production = false;
    auto sim = make_sim(std::move(cfg));
    sim->run_ticks(10 * kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_GE(material_price(s, Material::Wood), 8 * 140 / 100);
    EXPECT_GE(material_price(s, Material::Stone), 14);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
}

namespace {

AgentId shopkeeper_of(const WorldState& s) {
    for (AgentId a = 0; a < s.modern.people.size(); ++a)
        if (s.modern.people[a].job == Occupation::Shopkeeper) return a;
    return kNoAgent;
}

}  // namespace

TEST(Materials, RestockNeverDipsIntoTheFoodAndWaterReserve) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = shopkeeper_of(s);
    ASSERT_NE(shop, kNoAgent);
    const auto reserve = shop_food_reserve(s);
    for (std::int64_t extra : {std::int64_t{0}, std::int64_t{3}, std::int64_t{100}, std::int64_t{100000}}) {
        s.modern.people[shop].money = reserve + extra;
        restock_materials(s, shop, reserve);
        EXPECT_GE(s.modern.people[shop].money, reserve) << "extra " << extra;
    }
    s.modern.people[shop].money = reserve - 1;
    const auto stock = market_stock(s, Material::Wood) + market_stock(s, Material::Stone) + market_stock(s, Material::Brick);
    EXPECT_EQ(restock_materials(s, shop, reserve), 0);
    EXPECT_EQ(s.modern.people[shop].money, reserve - 1);
    EXPECT_EQ(stock, market_stock(s, Material::Wood) + market_stock(s, Material::Stone) + market_stock(s, Material::Brick));
}

TEST(Materials, ImportsNeverLeaveTheShopkeeperBelowTheFoodAndWaterReserve) {
    auto sim = make_sim(modern_config(1));
    std::int64_t imported_before = 0;
    int import_ticks = 0;
    for (int t = 0; t < 10 * kTicksPerDay; ++t) {
        sim->run_ticks(1);
        const auto& s = sim->state();
        const std::int64_t imported = s.ledger.imported[idx(Resource::Wood)] + s.ledger.imported[idx(Resource::Stone)] + s.modern.materials.brick_imported;
        if (imported == imported_before) continue;
        imported_before = imported;
        ++import_ticks;
        const AgentId shop = shopkeeper_of(s);
        ASSERT_NE(shop, kNoAgent);
        EXPECT_GE(s.modern.people[shop].money, shop_food_reserve(s)) << "tick " << t;
    }
    EXPECT_GT(import_ticks, 0);
}

TEST(Materials, ReserveFollowsTheTownCentresTargets) {
    auto sim = make_sim(modern_config(1));
    const auto& s = sim->state();
    auto unit = [&](int retail) { return std::int64_t{std::max(1, retail * s.cfg.modern.wholesale_pct / 100)}; };
    EXPECT_EQ(shop_food_reserve(s), 80 * unit(s.modern.market.food_price) + 30 * unit(s.modern.market.water_price));

    auto big = test::small_config(25, 1);
    big.world.scenario = "modern_village";
    auto town = make_sim(std::move(big));
    auto& t = town->state();
    const District& centre = t.modern.districts.front();
    ASSERT_GT(centre.food_target, 80);
    ASSERT_GT(centre.water_target, 30);
    const std::int64_t reserve = shop_food_reserve(t);
    EXPECT_EQ(reserve, centre.food_target * unit(centre.food_price) + centre.water_target * unit(centre.water_price));
    EXPECT_GT(reserve, 80 * unit(centre.food_price) + 30 * unit(centre.water_price));
    const AgentId shop = shopkeeper_of(t);
    ASSERT_NE(shop, kNoAgent);
    t.modern.people[shop].money = reserve + 5;
    restock_materials(t, shop, reserve);
    EXPECT_GE(t.modern.people[shop].money, reserve);
    std::int64_t seller = 0;
    sell_material(t, Material::Stone, 50, seller);
    EXPECT_GE(t.modern.people[shop].money, reserve);
}

TEST(Materials, ProducersNeverDrainTheShopkeeperBelowTheReserve) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = shopkeeper_of(s);
    ASSERT_NE(shop, kNoAgent);
    const std::int64_t reserve = shop_food_reserve(s);
    ASSERT_GT(reserve, 0);
    const int unit = std::max(1, material_price(s, Material::Wood) * s.cfg.modern.wholesale_pct / 100);
    s.modern.people[shop].money = reserve + 3 * unit;
    std::int64_t seller = 0;
    EXPECT_EQ(sell_material(s, Material::Wood, 50, seller), 3);
    EXPECT_EQ(s.modern.people[shop].money, reserve);
    EXPECT_EQ(seller, 3 * unit);
    s.modern.people[shop].money = reserve - 1;
    EXPECT_EQ(sell_material(s, Material::Wood, 50, seller), 0);
    EXPECT_EQ(s.modern.people[shop].money, reserve - 1);
}

TEST(Materials, BrickIsImportedOnceABuildingUsesIt) {
    ASSERT_TRUE(brick_has_a_use());
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = shopkeeper_of(s);
    ASSERT_NE(shop, kNoAgent);
    s.modern.ledger.initial += 1'000'000;
    s.modern.people[shop].money += 1'000'000;
    restock_materials(s, shop, 0);
    EXPECT_GT(s.modern.materials.brick_imported, 0);
    EXPECT_EQ(s.modern.market.brick_stock, s.modern.materials.brick_imported);
    EXPECT_GT(market_stock(s, Material::Wood), 0);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
}

TEST(Materials, RestockWithoutAMarketBuildingImportsNothing) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = shopkeeper_of(s);
    ASSERT_NE(shop, kNoAgent);
    s.modern.ledger.initial += 1'000'000;
    s.modern.people[shop].money += 1'000'000;
    s.modern.market_id = kNoBuilding;
    const auto imported = s.ledger.imported;
    const auto money = s.modern.people[shop].money;
    EXPECT_EQ(restock_materials(s, shop, 0), 0);
    EXPECT_EQ(s.ledger.imported, imported);
    EXPECT_EQ(s.modern.people[shop].money, money);
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Materials, LocalStockLowersPrice) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.world.building(s.modern.market_id)->storage[idx(Resource::Wood)] = static_cast<std::uint16_t>(2 * kMaterialTarget[0]);
    s.modern.market.cost_basis[0] = std::max(1, s.cfg.modern.wood_price * s.cfg.modern.wholesale_pct / 100);
    update_material_prices(s);
    EXPECT_LT(material_price(s, Material::Wood), material_import_cost(s, Material::Wood));
}

TEST(Materials, NoShopkeeperNoTrade) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    for (auto& c : s.modern.people)
        if (c.job == Occupation::Shopkeeper) c.job = Occupation::Farmer;
    s.world.building(s.modern.market_id)->storage[idx(Resource::Wood)] = 10;
    std::int64_t money = 1000;
    EXPECT_EQ(sell_material(s, Material::Wood, 3, money), 0);
    EXPECT_EQ(buy_material(s, Material::Wood, 3, money), 0);
    EXPECT_EQ(money, 1000);
    EXPECT_EQ(market_stock(s, Material::Wood), 10);
}

TEST(Materials, StockClampsNearLimit) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.modern.market.brick_stock = 65530;
    s.modern.materials.brick_made = 65530;
    ASSERT_TRUE(modern_materials_ok(s));
    std::int64_t money = 0;
    EXPECT_LE(sell_material(s, Material::Brick, 20, money), 5);
    EXPECT_GE(s.modern.market.brick_stock, 65530);
    EXPECT_TRUE(modern_materials_ok(s));
}

TEST(Materials, SellingFillsStockOnlyToTwiceTheTarget) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    for (auto& c : s.modern.people)
        if (c.job == Occupation::Shopkeeper) c.money = 100000;
    std::int64_t money = 0;
    EXPECT_EQ(sell_material(s, Material::Brick, 1000, money), 2 * kMaterialTarget[2]);
    EXPECT_EQ(s.modern.market.brick_stock, 2 * kMaterialTarget[2]);
    EXPECT_GT(money, 0);
}

TEST(Materials, BuyingMovesMoneyAndStock) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    const AgentId shop = [&] {
        for (AgentId a = 0; a < s.modern.people.size(); ++a)
            if (s.modern.people[a].job == Occupation::Shopkeeper) return a;
        return kNoAgent;
    }();
    ASSERT_NE(shop, kNoAgent);
    s.world.building(s.modern.market_id)->storage[idx(Resource::Stone)] = 10;
    update_material_prices(s);
    const auto price = material_price(s, Material::Stone);
    const auto shop_before = s.modern.people[shop].money;
    std::int64_t money = 10 * price;
    EXPECT_EQ(buy_material(s, Material::Stone, 4, money), 4);
    EXPECT_EQ(money, 6 * price);
    EXPECT_EQ(s.modern.people[shop].money, shop_before + 4 * price);
    EXPECT_EQ(market_stock(s, Material::Stone), 6);
}

TEST(Materials, CostBasisIsStockWeightedAverage) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    for (auto& c : s.modern.people)
        if (c.job == Occupation::Shopkeeper) c.money = 100000;
    s.modern.market.brick_stock = 10;
    s.modern.materials.brick_made = 10;
    s.modern.market.cost_basis[2] = 2;
    update_material_prices(s);
    const int unit = std::max(1, material_price(s, Material::Brick) * s.cfg.modern.wholesale_pct / 100);
    std::int64_t money = 0;
    ASSERT_EQ(sell_material(s, Material::Brick, 10, money), 10);
    EXPECT_EQ(s.modern.market.cost_basis[2], (2 * 10 + unit * 10) / 20);
    const auto basis = s.modern.market.cost_basis[2];
    std::int64_t buyer = 1000;
    buy_material(s, Material::Brick, 5, buyer);
    EXPECT_EQ(s.modern.market.cost_basis[2], basis);
}

TEST(Materials, EstablishedVillageHasNoModernMaterials) {
    auto sim = make_sim(test::small_config(10, 7));
    const auto& s = sim->state();
    EXPECT_FALSE(s.modern.active());
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_EQ(modern_brick_total(s), 0);
}

namespace {

Building* add_site(WorldState& s, BuildingKind kind, AgentId owner) {
    const auto spot = free_spot_near(s, s.world.plaza(), 6);
    const BuildingId id = s.world.add_building(kind, *spot, owner, 0);
    Building* site = s.world.building(id);
    site->complete = false;
    return site;
}

AgentId non_builder_adult(const WorldState& s) {
    for (AgentId a = 0; a < s.modern.people.size(); ++a)
        if (s.modern.people[a].job != Occupation::Builder && s.modern.people[a].job != Occupation::Shopkeeper && s.pop.alive[a]) return a;
    return kNoAgent;
}

void stock_market(WorldState& s) {
    auto* mk = s.world.building(s.modern.market_id);
    const std::uint16_t want[2] = {static_cast<std::uint16_t>(kMaterialTarget[0]), static_cast<std::uint16_t>(kMaterialTarget[1])};
    int i = 0;
    for (Resource r : {Resource::Wood, Resource::Stone}) {
        if (want[i] > mk->storage[idx(r)]) s.ledger.imported[idx(r)] += want[i] - mk->storage[idx(r)];
        mk->storage[idx(r)] = want[i++];
    }
    update_material_prices(s);
}

void grant(WorldState& s, AgentId a, std::int64_t money) {
    s.modern.ledger.initial += money - s.modern.people[a].money;
    s.modern.people[a].money = money;
}

}  // namespace

TEST(Materials, SupplySiteChargesTheOwnerExactlyTheRetailBill) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 5000);
    Building* site = add_site(s, BuildingKind::Sawmill, owner);
    const auto spec = spec_of(BuildingKind::Sawmill);
    const auto bill = spec.wood * std::int64_t{material_price(s, Material::Wood)} + spec.stone * std::int64_t{material_price(s, Material::Stone)};
    const auto treasury = s.modern.town.treasury;
    EXPECT_EQ(supply_site(s, *site), spec.wood + spec.stone);
    EXPECT_EQ(s.modern.people[owner].money, 5000 - bill);
    EXPECT_EQ(s.modern.town.treasury, treasury);
    EXPECT_EQ(site->delivered[idx(Resource::Wood)], spec.wood);
    EXPECT_EQ(site->delivered[idx(Resource::Stone)], spec.stone);
    EXPECT_EQ(supply_site(s, *site), 0);
}

TEST(Materials, BuilderSuppliesAndFinishesAPaidSite) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 5000);
    s.modern.people[owner].job = Occupation::None;
    s.modern.town.benefit = 0;
    const BuildingId id = add_site(s, BuildingKind::Sawmill, owner)->id;
    int built_events = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& e) {
        if (previous) previous(e);
        if (e.kind == EventKind::BuildingBuilt && e.extra == id) ++built_events;
    };
    const auto built_before = s.counters.buildings_built;
    for (int day = 0; day < 20 && !s.world.building(id)->complete; ++day) sim->run_ticks(kTicksPerDay);
    EXPECT_EQ(built_events, 1);
    EXPECT_EQ(s.counters.buildings_built, built_before + 1);
    const Building* site = s.world.building(id);
    EXPECT_TRUE(site->complete);
    EXPECT_LT(s.modern.people[owner].money, 5000 - 18);
    EXPECT_TRUE(sim->conservation_ok());
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Materials, UnpaidSiteWaits) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 0);
    s.modern.people[owner].job = Occupation::None;
    s.modern.town.benefit = 0;
    const BuildingId id = add_site(s, BuildingKind::Sawmill, owner)->id;
    sim->run_ticks(kTicksPerDay);
    const Building* site = s.world.building(id);
    EXPECT_EQ(site->delivered[idx(Resource::Wood)], 0);
    EXPECT_EQ(site->delivered[idx(Resource::Stone)], 0);
    EXPECT_EQ(site->labour, 0);
    EXPECT_FALSE(site->complete);
}

TEST(Materials, CommunalSitePaidByTreasury) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    s.modern.town.treasury += 100000;
    s.modern.ledger.initial += 100000;
    Building* site = add_site(s, BuildingKind::Storehouse, kNoAgent);
    const auto spec = spec_of(BuildingKind::Storehouse);
    const auto bill = spec.wood * std::int64_t{material_price(s, Material::Wood)} + spec.stone * std::int64_t{material_price(s, Material::Stone)};
    const auto treasury = s.modern.town.treasury;
    EXPECT_EQ(supply_site(s, *site), spec.wood + spec.stone);
    EXPECT_EQ(s.modern.town.treasury, treasury - bill);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Materials, ProductionSiteWithoutALivingOwnerIsNeverFunded) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 5000);
    s.modern.town.treasury += 100000;
    s.modern.ledger.initial += 100000;
    const BuildingId dead_id = add_site(s, BuildingKind::Sawmill, owner)->id;
    const BuildingId ownerless_id = add_site(s, BuildingKind::Quarry, kNoAgent)->id;
    die(s, owner, Resource::Count, "test");
    ASSERT_EQ(s.world.building(dead_id)->owner, owner);
    const auto treasury = s.modern.town.treasury;
    for (BuildingId id : {dead_id, ownerless_id}) {
        Building* site = s.world.building(id);
        EXPECT_EQ(supply_site(s, *site), 0);
        EXPECT_EQ(site_any_near(s, site->pos, 0, true), nullptr);
    }
    EXPECT_EQ(s.modern.town.treasury, treasury);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();

    s.modern.town.benefit = 0;
    sim->run_ticks(2 * kTicksPerDay);
    for (BuildingId id : {dead_id, ownerless_id}) {
        const Building* site = s.world.building(id);
        EXPECT_FALSE(site->complete);
        EXPECT_EQ(site->labour, 0);
        EXPECT_EQ(site->delivered[idx(Resource::Wood)], 0);
        EXPECT_EQ(site->delivered[idx(Resource::Stone)], 0);
    }
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Materials, UnpayableSiteDoesNotPinTheBuilderAwayFromPaving) {
    // A business someone opens would rightly keep the Builder busy; this pins only the unpayable site.
    auto cfg = modern_config();
    cfg.modern.commerce = false;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 0);
    s.modern.people[owner].job = Occupation::None;
    s.modern.town.benefit = 0;
    add_site(s, BuildingKind::Sawmill, owner);
    std::vector<Vec2i> tracks;
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(s.world.plaza().x + dx), static_cast<std::int16_t>(s.world.plaza().y + dy)};
            if (pavable(s, p) && s.world.at(p).road == kNoRoad && tracks.size() < 12) { s.world.at(p).road = kTrack; tracks.push_back(p); }
        }
    ASSERT_FALSE(tracks.empty());
    sim->run_ticks(2 * kTicksPerDay);
    const auto paved = std::ranges::count_if(tracks, [&](Vec2i p) { return s.world.at(p).road == kPaved; });
    EXPECT_GT(paved, 0);
}

namespace {

void stock_brick(WorldState& s, int n) {
    s.modern.market.brick_stock = static_cast<std::uint16_t>(s.modern.market.brick_stock + n);
    s.modern.materials.brick_imported += n;
    update_material_prices(s);
}

}  // namespace

TEST(Materials, ABrickSiteNeedsItsBricksBeforeLabour) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    stock_market(s);
    s.modern.market.brick_stock = 0;
    // A broke shopkeeper cannot import brick, so the site has none to buy; kept broke, since sales would pay for some.
    auto broke_shop = [&] {
        for (auto& c : s.modern.people)
            if (c.job == Occupation::Shopkeeper) grant(s, static_cast<AgentId>(&c - s.modern.people.data()), 0);
    };
    broke_shop();
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 20000);
    s.modern.people[owner].job = Occupation::None;
    s.modern.town.benefit = 0;
    const BuildingId id = add_site(s, BuildingKind::Apartment, owner)->id;
    const auto spec = spec_of(BuildingKind::Apartment);
    const int share = spec.labour * (spec.wood + spec.stone) / (spec.wood + spec.stone + row_of(BuildingKind::Apartment).cost.brick);
    EXPECT_EQ(site_brick_delivered(s, id), 0);
    for (int day = 0; day < 3; ++day) {
        for (int t = 0; t < kTicksPerDay; ++t) {
            broke_shop();
            sim->run_ticks(1);
        }
        const Building* site = s.world.building(id);
        EXPECT_LE(site->labour, share);
        EXPECT_FALSE(site->complete);
        EXPECT_EQ(site_brick_delivered(s, id), 0);
    }
    EXPECT_EQ(s.world.building(id)->labour, share);
    EXPECT_EQ(site_any_near(s, s.world.building(id)->pos, 1, true) != nullptr, s.modern.market.brick_stock > 0);
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Materials, BricksBoughtForASiteAreUsedAtCompletion) {
    // No business sites, so the brick store holds this site's brick only.
    auto cfg = modern_config();
    cfg.modern.commerce = false;
    auto sim = make_sim(std::move(cfg));
    auto& s = sim->state();
    stock_market(s);
    s.modern.market.brick_stock = 0;
    stock_brick(s, 100);
    const AgentId owner = non_builder_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 20000);
    s.modern.people[owner].job = Occupation::None;
    s.modern.town.benefit = 0;
    const BuildingId id = add_site(s, BuildingKind::Apartment, owner)->id;
    for (int day = 0; day < 30 && !s.world.building(id)->complete; ++day) {
        sim->run_ticks(kTicksPerDay);
        ASSERT_TRUE(modern_materials_ok(s)) << "day " << day;
        ASSERT_TRUE(modern_money_ok(s)) << "day " << day;
    }
    EXPECT_TRUE(s.world.building(id)->complete);
    EXPECT_EQ(s.modern.materials.brick_used, 60);
    EXPECT_EQ(site_brick_delivered(s, id), 0);
    EXPECT_TRUE(s.modern.site_brick.empty());
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}
