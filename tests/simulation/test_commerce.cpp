#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <vector>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "ase/world_view.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "core/config.hpp"
#include "modern/commerce.hpp"
#include "modern/economy.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "modern/regime.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"
#include "world/buildings.hpp"
#include "world/world.hpp"

using namespace ase;

namespace {

std::unique_ptr<Simulation> make_village(int people = 10, bool commerce = true) {
    auto cfg = test::small_config(people, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    cfg.modern.commerce = commerce;
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

AgentId first_adult(const WorldState& s) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) == LifeStage::Adult) return a;
    return kNoAgent;
}

// A finished bakery with a closed establishment record: nothing works there, so only its shelf is under test.
std::size_t bakery_record(WorldState& s) {
    for (int y = 2; y < s.world.height() - 2; ++y)
        for (int x = 2; x < s.world.width() - 2; ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (s.world.at(p).building != kNoBuilding || s.world.at(p).terrain != Terrain::Grass) continue;
            Establishment e;
            e.building = s.world.add_building(BuildingKind::Bakery, p, kNoAgent, s.now());
            e.opened_day = s.world.clock.day();
            e.closed_day = s.world.clock.day();
            s.modern.establishments.push_back(e);
            return s.modern.establishments.size() - 1;
        }
    throw std::runtime_error("no free grass tile");
}

constexpr std::size_t kBread = static_cast<std::size_t>(Good::Bread);

void grant(WorldState& s, AgentId a, std::int64_t money) {
    s.modern.ledger.initial += money - s.modern.people[a].money;
    s.modern.people[a].money = money;
}

// An adult who runs nothing essential, so a test can make an owner of them.
AgentId free_adult(const WorldState& s, AgentId except = kNoAgent) {
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const Occupation j = s.modern.people[a].job;
        if (a != except && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult &&
            (j == Occupation::None || j == Occupation::Farmer || j == Occupation::Remote))
            return a;
    }
    return kNoAgent;
}

Decision build_of(BuildingKind k) {
    Decision d;
    d.action = ActionType::Build;
    d.build_kind = k;
    return d;
}

Vec2i home_of(const WorldState& s, AgentId a) {
    const Building* h = s.world.building(s.pop.home[a]);
    return h ? h->pos : s.pop.pos[a];
}

// A business finished near `near` the way the Builder finishes one; its brick is booked as imported and laid.
std::size_t running_business(WorldState& s, BuildingKind kind, AgentId owner, Vec2i near) {
    grant(s, owner, s.modern.people[owner].money + kStartCash);
    const auto spot = free_spot_near(s, near, 6);
    if (!spot) throw std::runtime_error("no spot for a business");
    const BuildingId id = s.world.add_building(kind, *spot, owner, s.now());
    Building* site = s.world.building(id);
    site->complete = false;
    s.modern.materials.brick_imported += row_of(kind).cost.brick;
    finish_site(s, owner, *site, s.now(), true);
    for (std::size_t i = 0; i < s.modern.establishments.size(); ++i)
        if (s.modern.establishments[i].building == id) return i;
    throw std::runtime_error("the finished business opened no establishment");
}

std::size_t running_bakery(WorldState& s, AgentId owner, Vec2i near) { return running_business(s, BuildingKind::Bakery, owner, near); }

float option_score(const WorldState& s, AgentId a, BuildingKind k) {
    float best = -1.0f;
    for (const Option& opt : instinct_options(observe(s, a, Trigger::Idle, {})))
        if (opt.decision.action == ActionType::Build && opt.decision.build_kind == k) best = std::max(best, opt.instinct);
    return best;
}

std::size_t enterprise_slot(BuildingKind k) {
    return static_cast<std::size_t>(std::ranges::find(kEnterpriseKinds, k) - kEnterpriseKinds.begin());
}

// Wood and stone on the market's shelf at their targets, booked as imported so conservation holds.
void stock_market(WorldState& s) {
    auto* mk = s.world.building(s.modern.market_id);
    int i = 0;
    for (Resource r : {Resource::Wood, Resource::Stone}) {
        const auto want = static_cast<std::uint16_t>(kMaterialTarget[i++]);
        if (want > mk->storage[idx(r)]) s.ledger.imported[idx(r)] += want - mk->storage[idx(r)];
        mk->storage[idx(r)] = want;
    }
    update_material_prices(s);
}

AgentId hire(WorldState& s, AgentId w, Occupation job, BuildingId at) {
    s.modern.people[w].job = job;
    s.modern.people[w].workplace = at;
    return w;
}

// Moves money between the owner's purse and the till so the books stay balanced.
void set_till(WorldState& s, Establishment& e, std::int64_t cash) {
    s.modern.people[e.owner].money += e.cash - cash;
    e.cash = cash;
}

std::int64_t import_bill(const WorldState& s, Resource r, int n) { return std::llround(n * outside_cost(s, r)); }

// What one full bakery shift buys before it bakes: 20 food from outside and 2 wood at the market.
std::int64_t bakery_inputs(const WorldState& s) { return import_bill(s, Resource::Food, 20) + 2 * material_price(s, Material::Wood); }

// Sets a shelf's stock with the goods ledger kept balanced, as sales or earlier shifts would.
void set_shelf(WorldState& s, std::size_t at, Good g, int n) {
    const auto i = static_cast<std::size_t>(g);
    const int delta = n - shelf_of(s, at).stock[i];
    (delta > 0 ? s.modern.commerce.ledger.made[i] : s.modern.commerce.ledger.written_off[i]) += delta > 0 ? delta : -delta;
    shelf_of(s, at).stock[i] = static_cast<std::uint16_t>(n);
}

// Yesterday's sales of the good, which set how far a shift stocks the shelf.
void demand(WorldState& s, std::size_t at, Good g, int sold) {
    shelf_of(s, at).sold_yesterday[static_cast<std::size_t>(g)] = static_cast<std::uint16_t>(sold);
}

int expected_price(double unit_cost, double margin) { return static_cast<int>(std::ceil(unit_cost * (1.0 + margin) - 1e-9)); }

}  // namespace

TEST(Commerce, TradesHaveWages) {
    EXPECT_EQ(base_wage_of(Occupation::Baker), 65);
    EXPECT_EQ(base_wage_of(Occupation::Cook), 65);
    EXPECT_EQ(base_wage_of(Occupation::ShopAssistant), 60);
    EXPECT_EQ(occupation_name(Occupation::Baker), "baker");
    EXPECT_EQ(occupation_name(Occupation::Cook), "cook");
    EXPECT_EQ(occupation_name(Occupation::ShopAssistant), "shop_assistant");
    for (Occupation o : {Occupation::Baker, Occupation::Cook, Occupation::ShopAssistant}) {
        EXPECT_TRUE(is_commerce_job(o)) << occupation_name(o);
        EXPECT_FALSE(is_production_job(o)) << occupation_name(o);
    }
    for (Occupation o : {Occupation::None, Occupation::Shopkeeper, Occupation::Sawyer, Occupation::Farmer}) EXPECT_FALSE(is_commerce_job(o));
    for (BuildingKind k : {BuildingKind::Bakery, BuildingKind::Restaurant, BuildingKind::Shop}) EXPECT_TRUE(is_commerce_kind(k));
    for (BuildingKind k : {BuildingKind::Market, BuildingKind::Sawmill, BuildingKind::Apartment}) EXPECT_FALSE(is_commerce_kind(k));
}

TEST(Commerce, GoodsMapToItemsAboveDevices) {
    for (std::size_t i = 0; i < kGoodCount; ++i) {
        const auto g = static_cast<Good>(i);
        EXPECT_EQ(good_item(g), kGoodItemBase + i);
        ASSERT_TRUE(good_of_item(good_item(g)).has_value());
        EXPECT_EQ(*good_of_item(good_item(g)), g);
    }
    EXPECT_GT(kGoodItemBase, kItemCount);
    EXPECT_FALSE(good_of_item(0).has_value());
    EXPECT_FALSE(good_of_item(kGoodItemBase + static_cast<std::uint8_t>(kGoodCount)).has_value());
    EXPECT_FALSE(good_of_item(kNoItem).has_value());
}

TEST(Commerce, ConfigSwitchAndImportPrices) {
    EngineConfig d;
    d.world.scenario = "modern_village";
    EXPECT_TRUE(d.modern.commerce);
    EXPECT_EQ(d.modern.clothes_price, 60);
    EXPECT_EQ(d.modern.household_price, 90);
    nlohmann::json j = config_to_json(d);
    EXPECT_EQ(j["modern"]["commerce"], true);
    EXPECT_EQ(j["modern"]["clothes_price"], 60);
    EXPECT_EQ(j["modern"]["household_price"], 90);
    j["modern"]["commerce"] = false;
    j["modern"]["clothes_price"] = 75;
    j["modern"]["household_price"] = 110;
    const EngineConfig c = config_from_json(j);
    EXPECT_FALSE(c.modern.commerce);
    EXPECT_EQ(c.modern.clothes_price, 75);
    EXPECT_EQ(c.modern.household_price, 110);
    j["modern"]["clothes_price"] = 0;
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
    j["modern"]["clothes_price"] = 60;
    j["modern"]["household_price"] = -1;
    EXPECT_THROW(config_from_json(j), std::invalid_argument);
}

TEST(Commerce, GoodsStoreIsEmptyOutsideModern) {
    std::ifstream f(std::string(ASE_SOURCE_DIR) + "/config/established-village.json");
    ASSERT_TRUE(f.good());
    nlohmann::json j = nlohmann::json::parse(f, nullptr, true, true);
    j["seed"] = 1;
    j["cognition"]["mode"] = "baseline";
    j["output_dir"] = test::temp_dir("commerce-established").generic_string();
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    Simulation sim(config_from_json(j), std::move(o));
    sim.initialize();
    sim.run_ticks(3 * kTicksPerDay);
    const auto& s = sim.state();
    EXPECT_FALSE(s.modern.active());
    EXPECT_TRUE(s.modern.commerce.people.empty());
    EXPECT_TRUE(s.modern.commerce.shelves.empty());
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(sim.conservation_ok());
    EXPECT_EQ(state_hash(s), 0x7077a6cb97cda5caull);
}

TEST(Commerce, AModernVillageWithoutCommerceAllocatesNoGoods) {
    auto sim = make_village(10, false);
    sim->run_ticks(2 * kTicksPerDay);
    const auto& s = sim->state();
    EXPECT_TRUE(s.modern.commerce.people.empty());
    EXPECT_TRUE(s.modern.commerce.shelves.empty());
    EXPECT_TRUE(modern_goods_ok(s));
    const nlohmann::json j = modern_json(s);
    ASSERT_TRUE(j.contains("commerce"));
    EXPECT_EQ(j["commerce"]["on"], false);
    EXPECT_EQ(j["commerce"]["goods_ok"], true);
}

TEST(Commerce, ClothesAndHouseholdGoodsWearFromTheFirstDay) {
    auto sim = make_village();
    auto& s = sim->state();
    commerce_daily(s);
    ASSERT_EQ(s.modern.commerce.people.size(), s.pop.size());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a]) continue;
        EXPECT_EQ(s.modern.commerce.people[a].clothes, 100 - kClothesWearPerDay) << a;
        EXPECT_EQ(s.modern.commerce.people[a].household, 100 - kHouseholdWearPerDay) << a;
    }
    commerce_daily(s);
    const AgentId a = first_adult(s);
    EXPECT_EQ(s.modern.commerce.people[a].clothes, 0);
    EXPECT_EQ(s.modern.commerce.people[a].household, 100 - 2 * kHouseholdWearPerDay);
    commerce_daily(s);
    EXPECT_EQ(s.modern.commerce.people[a].clothes, 0) << "condition stops at zero";
    EXPECT_EQ(s.modern.commerce.people[a].household, 0);
    EXPECT_TRUE(s.modern.commerce.shelves.empty());
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_EQ(modern_json(s)["commerce"]["on"], true);
}

TEST(Commerce, GoodsLedgerBalances) {
    auto sim = make_village();
    auto& s = sim->state();
    const std::size_t at = bakery_record(s);
    auto& ledger = s.modern.commerce.ledger;
    ledger.made[kBread] += 30;
    ledger.sold[kBread] += 12;
    ledger.consumed[kBread] += 5;
    ledger.written_off[kBread] += 3;
    shelf_of(s, at).stock[kBread] = 15;
    const AgentId a = first_adult(s);
    ASSERT_NE(a, kNoAgent);
    goods_of(s, a).bread = 4;
    goods_of(s, static_cast<AgentId>(a + 1)).bread = 3;
    EXPECT_EQ(s.modern.commerce.shelves.size(), s.modern.establishments.size());
    EXPECT_GE(s.modern.commerce.people.size(), s.pop.size());
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();

    shelf_of(s, at).stock[kBread] -= 1;
    EXPECT_FALSE(modern_goods_ok(s));
    EXPECT_FALSE(sim->conservation_ok());
    shelf_of(s, at).stock[kBread] += 1;
    ledger.imported[static_cast<std::size_t>(Good::Clothes)] += 1;
    EXPECT_FALSE(modern_goods_ok(s)) << "an import that reached no shelf";
    ledger.consumed[static_cast<std::size_t>(Good::Clothes)] += 1;
    EXPECT_TRUE(modern_goods_ok(s));
}

TEST(Commerce, SnapshotWithShelfAndWornClothesSameHash) {
    auto sim = make_village(12);
    auto& s = sim->state();
    sim->run_ticks(kTicksPerDay / 2);
    const std::size_t at = bakery_record(s);
    const AgentId a = first_adult(s);
    ASSERT_NE(a, kNoAgent);
    shelf_of(s, at).stock[kBread] = 12;
    shelf_of(s, at).price[kBread] = 4;
    shelf_of(s, at).served_yesterday = 7;
    shelf_of(s, at).sold_yesterday[kBread] = 5;
    shelf_of(s, at).missed_yesterday[kBread] = 2;
    goods_of(s, a).bread = 3;
    goods_of(s, a).clothes = 40;
    s.modern.commerce.ledger.made[kBread] += 15;
    s.modern.commerce.opened[0] = 1;
    ASSERT_TRUE(modern_goods_ok(s));
    ASSERT_TRUE(sim->conservation_ok()) << sim->conservation_report();

    ModernSystem moved = s.modern;
    moved.commerce.shelves[at].stock[kBread] = 11;
    EXPECT_NE(modern_hash(moved), modern_hash(s.modern)) << "the shelf is part of the state";
    moved = s.modern;
    moved.commerce.shelves[at].sold_yesterday[kBread] = 6;
    EXPECT_NE(modern_hash(moved), modern_hash(s.modern)) << "yesterday's sales set tomorrow's stock";
    moved = s.modern;
    moved.commerce.shelves[at].missed_yesterday[kBread] = 3;
    EXPECT_NE(modern_hash(moved), modern_hash(s.modern)) << "yesterday's missed buyers set tomorrow's stock";
    moved = s.modern;
    moved.commerce.people[a].clothes = 41;
    EXPECT_NE(modern_hash(moved), modern_hash(s.modern)) << "worn clothes are part of the state";

    const auto path = test::temp_dir("commerce-snap") / "s.snap";
    sim->save(path);
    sim->run_ticks(3 * kTicksPerDay);
    const auto straight = state_hash(s);

    auto resumed = make_village(3);
    resumed->load(path);
    const auto& r = resumed->state();
    ASSERT_GT(r.modern.commerce.shelves.size(), at);
    EXPECT_EQ(r.modern.commerce.shelves[at].stock[kBread], 12);
    EXPECT_EQ(r.modern.commerce.shelves[at].price[kBread], 4);
    EXPECT_EQ(r.modern.commerce.shelves[at].served_yesterday, 7);
    EXPECT_EQ(r.modern.commerce.shelves[at].sold_yesterday[kBread], 5);
    EXPECT_EQ(r.modern.commerce.shelves[at].missed_yesterday[kBread], 2);
    ASSERT_GT(r.modern.commerce.people.size(), a);
    EXPECT_EQ(r.modern.commerce.people[a].bread, 3);
    EXPECT_EQ(r.modern.commerce.people[a].clothes, 40);
    EXPECT_EQ(r.modern.commerce.people[a].household, 100);
    EXPECT_EQ(r.modern.commerce.ledger.made[kBread], 15);
    EXPECT_EQ(r.modern.commerce.opened[0], 1u);
    resumed->run_ticks(3 * kTicksPerDay);
    EXPECT_EQ(state_hash(resumed->state()), straight);
    EXPECT_TRUE(resumed->conservation_ok()) << resumed->conservation_report();
    EXPECT_TRUE(modern_goods_ok(resumed->state()));
}

TEST(Commerce, ASnapshotWithoutCommerceLoadsEmpty) {
    auto sim = make_village();
    sim->run_ticks(kTicksPerDay / 4);
    const auto path = test::temp_dir("commerce-none") / "s.snap";
    sim->save(path);
    auto resumed = make_village(3);
    resumed->load(path);
    EXPECT_TRUE(resumed->state().modern.commerce.shelves.empty());
    EXPECT_TRUE(resumed->state().modern.commerce.people.empty());
    EXPECT_EQ(state_hash(resumed->state()), state_hash(sim->state()));
}

TEST(Commerce, ASnapshotWithGoodsForMorePeopleThanLiveIsRejected) {
    auto sim = make_village();
    auto& s = sim->state();
    s.modern.commerce.people.resize(s.pop.size() + 3);
    const auto path = test::temp_dir("commerce-people") / "s.snap";
    sim->save(path);
    auto resumed = make_village(3);
    EXPECT_THROW(resumed->load(path), std::runtime_error);
}

TEST(Commerce, ASnapshotWhoseGoodsLedgerDoesNotBalanceIsRejected) {
    auto sim = make_village();
    auto& s = sim->state();
    s.modern.commerce.ledger.made[kBread] += 2;
    ASSERT_FALSE(modern_goods_ok(s));
    const auto path = test::temp_dir("commerce-ledger") / "s.snap";
    sim->save(path);
    auto resumed = make_village(3);
    EXPECT_THROW(resumed->load(path), std::runtime_error);
}

TEST(Commerce, BrickHasAUseWhenABusinessCanBeBuilt) {
    for (bool commerce : {false, true}) {
        auto sim = make_village(10, commerce);
        auto& s = sim->state();
        s.cfg.modern.housing = false;
        EXPECT_EQ(brick_has_a_use(s), commerce) << "commerce " << commerce;
    }
}

TEST(Commerce, ABakeryIsOpenedWhereNoneIsWithinReach) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 20000);
    ModernView view;
    modern_observe(s, owner, view);
    EXPECT_EQ(view.service_distance[kBread], -1);
    EXPECT_EQ(view.service_load[kBread], 0.0f);
    EXPECT_TRUE(view.can_open[enterprise_slot(BuildingKind::Bakery)]);
    EXPECT_EQ(view.open_bill[enterprise_slot(BuildingKind::Bakery)], opening_bill(s, BuildingKind::Bakery));

    const Decision d = build_of(BuildingKind::Bakery);
    const auto ok = validate(s, owner, d);
    ASSERT_TRUE(ok.ok) << ok.why;
    const Vec2i market = s.world.building(district_of(s, owner).market)->pos;
    const auto spot = commerce_spot(s, BuildingKind::Bakery, market);
    ASSERT_TRUE(spot.has_value());
    EXPECT_LE(chebyshev(*spot, market), kLotReach);
    EXPECT_TRUE(lot_beside_road(s, *spot));
    EXPECT_FALSE(commerce_spot(s, BuildingKind::Sawmill, market).has_value());

    begin_action(s, owner, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 200 && s.pop.action[owner].type == ActionType::Build; ++i) tick_actions(s, ready);
    Building* site = nullptr;
    for (auto& b : s.world.buildings())
        if (b.kind == BuildingKind::Bakery && !b.complete) site = &b;
    ASSERT_NE(site, nullptr);
    EXPECT_EQ(site->pos, *spot);
    EXPECT_EQ(site->owner, owner);
    EXPECT_EQ(s.modern.people[owner].money, 20000 - kStartCash);
    const Establishment* pending = establishment_at(s, site->id);
    ASSERT_NE(pending, nullptr);
    EXPECT_FALSE(pending->open());
    EXPECT_EQ(s.modern.commerce.opened[0], 0u);
    EXPECT_FALSE(validate(s, owner, build_of(BuildingKind::Shop)).ok) << "one project per owner";

    s.modern.materials.brick_imported += row_of(BuildingKind::Bakery).cost.brick;
    finish_site(s, owner, *site, s.now(), true);
    const Establishment* opened = establishment_at(s, site->id);
    ASSERT_NE(opened, nullptr);
    EXPECT_TRUE(opened->open());
    EXPECT_EQ(opened->cash, kStartCash);
    EXPECT_EQ(s.modern.commerce.opened[0], 1u);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, NoSecondBakeryBesideOneWithRoom) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId opener = free_adult(s);
    const AgentId baker = free_adult(s, opener);
    ASSERT_NE(baker, kNoAgent);
    grant(s, opener, 20000);
    const std::size_t at = running_bakery(s, baker, home_of(s, opener));
    shelf_of(s, at).served_yesterday = 30;

    const auto v = commerce_open_check(s, opener, BuildingKind::Bakery);
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("bread"), std::string::npos) << v.why;
    EXPECT_FALSE(validate(s, opener, build_of(BuildingKind::Bakery)).ok);
    EXPECT_TRUE(commerce_open_check(s, opener, BuildingKind::Restaurant).ok) << "a bakery serves no meals";

    ModernView view;
    modern_observe(s, opener, view);
    const Building* b = s.world.building(s.modern.establishments[at].building);
    EXPECT_EQ(view.service_distance[kBread], chebyshev(b->pos, home_of(s, opener)));
    EXPECT_FLOAT_EQ(view.service_load[kBread], 0.5f);
    EXPECT_FALSE(view.can_open[enterprise_slot(BuildingKind::Bakery)]);
    EXPECT_EQ(view.open_count[enterprise_slot(BuildingKind::Bakery)], 1);
}

TEST(Commerce, AnOverloadedBakeryLetsASecondOpen) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId opener = free_adult(s);
    const AgentId baker = free_adult(s, opener);
    ASSERT_NE(baker, kNoAgent);
    grant(s, opener, 20000);
    const std::size_t at = running_bakery(s, baker, home_of(s, opener));
    shelf_of(s, at).served_yesterday = 72;
    const auto v = commerce_open_check(s, opener, BuildingKind::Bakery);
    EXPECT_TRUE(v.ok) << v.why;
    EXPECT_TRUE(validate(s, opener, build_of(BuildingKind::Bakery)).ok);
    shelf_of(s, at).served_yesterday = 61;
    EXPECT_TRUE(commerce_open_check(s, opener, BuildingKind::Bakery).ok);
    shelf_of(s, at).served_yesterday = 60;
    EXPECT_FALSE(commerce_open_check(s, opener, BuildingKind::Bakery).ok) << "serving exactly what it can is not overload";
    shelf_of(s, at).served_yesterday = 59;
    EXPECT_FALSE(commerce_open_check(s, opener, BuildingKind::Bakery).ok);
}

TEST(Commerce, ASoldOutRestaurantWithNobodyTurnedAwayInvitesNoCompetitor) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId opener = free_adult(s);
    const AgentId cook = free_adult(s, opener);
    ASSERT_NE(cook, kNoAgent);
    grant(s, opener, 20000);
    const std::size_t at = running_business(s, BuildingKind::Restaurant, cook, home_of(s, opener));
    const auto meal = static_cast<std::size_t>(Good::Meal);
    shelf_of(s, at).served_yesterday = 40;
    shelf_of(s, at).missed_yesterday[meal] = 0;
    const auto v = commerce_open_check(s, opener, BuildingKind::Restaurant);
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("room for more"), std::string::npos) << v.why;
    ModernView view;
    modern_observe(s, opener, view);
    EXPECT_FLOAT_EQ(view.service_load[static_cast<std::size_t>(Good::Meal)], 1.0f);

    shelf_of(s, at).missed_yesterday[meal] = 5;
    EXPECT_TRUE(commerce_open_check(s, opener, BuildingKind::Restaurant).ok) << "40 served and 5 turned away is overload";
    modern_observe(s, opener, view);
    EXPECT_FLOAT_EQ(view.service_load[static_cast<std::size_t>(Good::Meal)], 45.0f / 40.0f);
}

TEST(Commerce, AShopWhoseTillPaysTheWageButNoUnitPaysNothingAndDidNotWork) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    hire(s, worker, Occupation::ShopAssistant, s.modern.establishments[at].building);
    demand(s, at, Good::Clothes, 3);
    const std::int64_t wage = regulated_wage(s, production_wage(Occupation::ShopAssistant, s.modern.people[worker].education));
    Establishment& e = s.modern.establishments[at];
    set_till(s, e, wage + s.cfg.modern.clothes_price - 1);
    const std::int64_t till = e.cash, purse = s.modern.people[worker].money, outflow = s.modern.ledger.outflow;
    const auto shifts = s.modern.counters.shifts;

    bool worked = true;
    const std::string outcome = commerce_shift(s, worker, &worked);
    EXPECT_FALSE(worked) << outcome;
    EXPECT_EQ(e.cash, till) << outcome;
    EXPECT_EQ(s.modern.people[worker].money, purse);
    EXPECT_EQ(s.modern.ledger.outflow, outflow);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::ShopAssistant);
    EXPECT_EQ(shelf_of(s, at).stock[static_cast<std::size_t>(Good::Clothes)], 0);

    s.pop.emotions[worker].satisfaction = 0.5f;
    s.modern.people[worker].shifts_today = 0;
    s.pop.action[worker] = ActionState{};
    s.pop.action[worker].type = ActionType::Work;
    s.pop.action[worker].decision.action = ActionType::Work;
    modern_complete(s, worker);
    EXPECT_EQ(s.modern.counters.shifts, shifts) << "a shift that stocked nothing is not counted";
    EXPECT_FLOAT_EQ(s.pop.emotions[worker].satisfaction, 0.5f);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, TwoOpenersSameDayOnlyFirst) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId first = free_adult(s);
    const AgentId second = free_adult(s, first);
    ASSERT_NE(second, kNoAgent);
    grant(s, first, 20000);
    grant(s, second, 20000);
    const Decision d = build_of(BuildingKind::Bakery);
    ASSERT_TRUE(validate(s, first, d).ok);
    ASSERT_TRUE(validate(s, second, d).ok);
    begin_action(s, first, d);
    begin_action(s, second, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 200 && (s.pop.action[first].type == ActionType::Build || s.pop.action[second].type == ActionType::Build); ++i)
        tick_actions(s, ready);
    int sites = 0;
    for (const auto& b : s.world.buildings()) sites += b.kind == BuildingKind::Bakery && !b.complete;
    EXPECT_EQ(sites, 1);
    EXPECT_EQ(s.modern.people[first].money + s.modern.people[second].money, 40000 - kStartCash);
    const AgentId loser = s.modern.people[first].money == 20000 ? first : second;
    const auto v = validate(s, loser, d);
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("someone is already building a bakery"), std::string::npos) << v.why;
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, ControlOpensNothing) {
    auto sim = make_village(10, false);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 20000);
    for (BuildingKind k : kCommerceKinds) {
        EXPECT_FALSE(commerce_open_check(s, owner, k).ok);
        const auto v = validate(s, owner, build_of(k));
        EXPECT_FALSE(v.ok);
        EXPECT_NE(v.why.find("cannot build that"), std::string::npos) << v.why;
    }
    ModernView view;
    modern_observe(s, owner, view);
    for (BuildingKind k : kCommerceKinds) EXPECT_FALSE(view.can_open[enterprise_slot(k)]);
    EXPECT_LT(option_score(s, owner, BuildingKind::Bakery), 0.0f);
    sim->run_ticks(3 * kTicksPerDay);
    for (const auto& b : s.world.buildings()) EXPECT_FALSE(is_commerce_kind(b.kind)) << to_string(b.kind);
    EXPECT_TRUE(s.modern.commerce.empty());
}

TEST(Commerce, PolicyOffersTheBuild) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId baker = free_adult(s, owner);
    ASSERT_NE(baker, kNoAgent);
    grant(s, owner, 20000);
    auto& who = s.pop.personality[owner];
    who.v[static_cast<std::size_t>(Trait::Ambition)] = 90;
    who.v[static_cast<std::size_t>(Trait::Extraversion)] = 40;
    const float base = 0.10f + 0.35f * who.get(Trait::Ambition) + 0.20f * who.get(Trait::Extraversion);

    const auto o = observe(s, owner, Trigger::Idle, {});
    const auto acts = affordances(o);
    EXPECT_NE(std::ranges::find(acts, ActionType::Build), acts.end());
    bool listed = false;
    for (const auto& v : decision_schema(o)["anyOf"])
        if (v["properties"]["action"]["const"] == "build")
            for (const auto& k : v["properties"]["kind"]["enum"]) listed = listed || k == "bakery";
    EXPECT_TRUE(listed);
    EXPECT_NE(render_prompt(o).find("open a bakery"), std::string::npos);
    EXPECT_NEAR(option_score(s, owner, BuildingKind::Bakery), base + 0.30f, 1e-4f);

    const std::size_t at = running_bakery(s, baker, home_of(s, owner));
    shelf_of(s, at).served_yesterday = 72;
    EXPECT_NEAR(option_score(s, owner, BuildingKind::Bakery), (base + 0.30f * 0.7f) / 2.0f, 1e-4f);
    shelf_of(s, at).served_yesterday = 30;
    EXPECT_LT(option_score(s, owner, BuildingKind::Bakery), 0.0f);
}

TEST(Commerce, AnUnfundedBakeryWithBreadOnItsShelfStaysOpen) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId baker = free_adult(s);
    ASSERT_NE(baker, kNoAgent);
    const std::size_t at = running_bakery(s, baker, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;

    s.modern.town.treasury += s.modern.establishments[at].cash;
    s.modern.establishments[at].cash = 0;
    shelf_of(s, at).stock[kBread] = 5;
    s.modern.commerce.ledger.made[kBread] += 5;
    for (int day = 0; day < 2; ++day) {
        s.world.clock.tick += kTicksPerDay;
        establishments_daily(s);
    }
    EXPECT_TRUE(s.modern.establishments[at].open()) << "bread on the shelf keeps it from closing out of cash";
    EXPECT_EQ(s.modern.establishments[at].losing_days, 2) << "a day without a sale while bread waits on the shelf is a losing day";
    EXPECT_EQ(s.modern.establishments[at].stock, (std::array<std::uint16_t, kMaterialCount>{}));

    view::TownInfo town;
    modern_town(s, town);
    const auto it = std::ranges::find(town.establishments, static_cast<std::int64_t>(id), &view::EstablishmentInfo::building);
    ASSERT_NE(it, town.establishments.end());
    EXPECT_EQ(it->kind, "bakery");
    EXPECT_EQ(it->stock, 5);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_goods_ok(s));
}

TEST(Commerce, AnOrphanedBakerySiteIsNotFundedByTheTown) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 20000);
    const auto spot = free_spot_near(s, s.world.plaza(), 8);
    ASSERT_TRUE(spot.has_value());
    const BuildingId id = s.world.add_building(BuildingKind::Bakery, *spot, owner, s.now());
    s.world.building(id)->complete = false;
    EXPECT_TRUE(site_fundable(s, *s.world.building(id)));
    s.pop.alive[owner] = false;
    EXPECT_FALSE(site_fundable(s, *s.world.building(id)));
}

TEST(Commerce, CommerceSpotBreaksTiesBySmallerYThenX) {
    auto sim = make_village();
    auto& s = sim->state();
    const std::vector<Vec2i> lots = roadside_lots(s);
    ASSERT_FALSE(lots.empty());
    const Vec2i market = s.world.building(s.modern.market_id)->pos;
    auto before = [](Vec2i a, Vec2i b) { return a.y != b.y ? a.y < b.y : a.x < b.x; };
    int tied_on_y = 0, tied_on_x = 0;
    for (int dy = -kLotReach; dy <= kLotReach; ++dy)
        for (int dx = -kLotReach; dx <= kLotReach; ++dx) {
            const Vec2i from{static_cast<std::int16_t>(market.x + dx), static_cast<std::int16_t>(market.y + dy)};
            std::vector<Vec2i> nearest;
            int best = kLotReach + 1;
            for (Vec2i p : lots) {
                if (!free_lot(s, p)) continue;
                const int d = chebyshev(p, from);
                if (d < best) {
                    best = d;
                    nearest = {p};
                } else if (d == best) {
                    nearest.push_back(p);
                }
            }
            const auto spot = commerce_spot(s, BuildingKind::Bakery, from);
            if (nearest.empty()) {
                EXPECT_FALSE(spot.has_value());
                continue;
            }
            const Vec2i want = *std::ranges::min_element(nearest, before);
            ASSERT_TRUE(spot.has_value());
            EXPECT_EQ(*spot, want);
            tied_on_y += std::ranges::any_of(nearest, [&](Vec2i p) { return p.y != want.y; });
            tied_on_x += std::ranges::any_of(nearest, [&](Vec2i p) { return p.y == want.y && p.x != want.x; });
        }
    EXPECT_GT(tied_on_y, 0) << "no tie across rows was exercised";
    EXPECT_GT(tied_on_x, 0) << "no tie within a row was exercised";
}

TEST(Commerce, NoFreeLotNearTheMarketRefusesTheBusinessWithAReason) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    grant(s, owner, 20000);
    const Vec2i market = s.world.building(district_of(s, owner).market)->pos;
    ASSERT_TRUE(commerce_spot(s, BuildingKind::Bakery, market).has_value());
    for (Vec2i p : std::vector<Vec2i>(roadside_lots(s)))
        if (chebyshev(p, market) <= kLotReach) {
            s.world.at(p).terrain = Terrain::Rock;
            s.world.at(p).amount = 0;
        }
    s.modern.spot_cache = ProductionSpotCache{};
    EXPECT_FALSE(commerce_spot(s, BuildingKind::Bakery, market).has_value());
    const auto v = commerce_open_check(s, owner, BuildingKind::Bakery);
    EXPECT_FALSE(v.ok);
    EXPECT_NE(v.why.find("no free lot beside a street near the market for a bakery"), std::string::npos) << v.why;
    const auto w = validate(s, owner, build_of(BuildingKind::Bakery));
    EXPECT_FALSE(w.ok);
    EXPECT_NE(w.why.find("no free lot"), std::string::npos) << w.why;
}

TEST(Commerce, ABakerTurnsFoodAndWoodIntoBread) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    ASSERT_NE(holder(s, Occupation::Shopkeeper), kNoAgent);
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;
    hire(s, worker, Occupation::Baker, id);
    const std::size_t food = idx(Resource::Food), wood = idx(Resource::Wood);
    ASSERT_EQ(s.world.building(id)->storage[wood], 0);
    demand(s, at, Good::Bread, 15);
    ASSERT_GE(shelf_target(s, at, Good::Bread), 30);
    const auto imported = s.ledger.imported[food], consumed = s.ledger.consumed[food], burnt = s.ledger.transformed[wood];
    const int market_wood = market_stock(s, Material::Wood);
    const std::int64_t outflow = s.modern.ledger.outflow;
    const std::int64_t till = s.modern.establishments[at].cash;
    const std::int64_t food_bill = import_bill(s, Resource::Food, 20);
    const std::int64_t wood_bill = 2 * material_price(s, Material::Wood);
    const std::int64_t wage = production_wage(Occupation::Baker, s.modern.people[worker].education);

    const std::string outcome = commerce_shift(s, worker);
    EXPECT_EQ(s.ledger.imported[food], imported + 20) << outcome;
    EXPECT_EQ(s.ledger.consumed[food], consumed + 20) << "food baked into bread is used up";
    EXPECT_EQ(market_stock(s, Material::Wood), market_wood - 2);
    EXPECT_EQ(s.ledger.transformed[wood], burnt + 2);
    EXPECT_EQ(s.world.building(id)->storage[wood], 0);
    EXPECT_EQ(shelf_of(s, at).stock[kBread], 30);
    EXPECT_EQ(s.modern.commerce.ledger.made[kBread], 30);
    const Establishment& e = s.modern.establishments[at];
    EXPECT_EQ(e.cash, till - food_bill - wood_bill - wage);
    EXPECT_EQ(e.day_costs, food_bill + wood_bill + wage);
    EXPECT_EQ(s.modern.ledger.outflow, outflow + food_bill) << "the food is bought outside the village";
    EXPECT_EQ(s.modern.people[worker].job, Occupation::Baker);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, AShiftMakesOnlyUpToTheShelfTarget) {
    auto sim = make_village();
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;
    hire(s, worker, Occupation::Baker, id);
    demand(s, at, Good::Bread, 10);
    const int target = shelf_target(s, at, Good::Bread);
    EXPECT_EQ(target, 20);
    EXPECT_EQ(shelf_target(s, at, Good::Meal), 0) << "a bakery sells no meals";
    shelf_of(s, at).stock[kBread] = static_cast<std::uint16_t>(target - 7);
    s.modern.commerce.ledger.made[kBread] += target - 7;
    const auto imported = s.ledger.imported[idx(Resource::Food)], burnt = s.ledger.transformed[idx(Resource::Wood)];

    commerce_shift(s, worker);
    EXPECT_EQ(shelf_of(s, at).stock[kBread], target);
    EXPECT_EQ(s.modern.commerce.ledger.made[kBread], target);
    EXPECT_EQ(s.ledger.imported[idx(Resource::Food)], imported + 5) << "20 food per 30 bread, rounded up for 7";
    EXPECT_EQ(s.ledger.transformed[idx(Resource::Wood)], burnt + 1);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, AFullShelfMeansNoShiftAndNoWage) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId baker = free_adult(s, owner);
    ASSERT_NE(baker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    hire(s, baker, Occupation::Baker, s.modern.establishments[at].building);
    set_shelf(s, at, Good::Bread, shelf_target(s, at, Good::Bread));
    AgentId assistant = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && assistant == kNoAgent; ++a)
        if (a != owner && a != baker && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult &&
            (s.modern.people[a].job == Occupation::None || s.modern.people[a].job == Occupation::Farmer))
            assistant = a;
    ASSERT_NE(assistant, kNoAgent);
    const std::size_t shop = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    hire(s, assistant, Occupation::ShopAssistant, s.modern.establishments[shop].building);
    set_shelf(s, shop, Good::Clothes, shelf_target(s, shop, Good::Clothes));
    set_shelf(s, shop, Good::Household, shelf_target(s, shop, Good::Household));

    for (const auto [worker, where] : {std::pair{baker, at}, std::pair{assistant, shop}}) {
        const Establishment& e = s.modern.establishments[where];
        const std::int64_t till = e.cash, purse = s.modern.people[worker].money, outflow = s.modern.ledger.outflow;
        const auto food = s.ledger.imported[idx(Resource::Food)];
        const int market_wood = market_stock(s, Material::Wood);
        const std::string outcome = commerce_shift(s, worker);
        EXPECT_NE(outcome.find("nothing to make"), std::string::npos) << outcome;
        EXPECT_EQ(e.cash, till) << outcome;
        EXPECT_EQ(e.day_costs, 0) << outcome;
        EXPECT_EQ(s.modern.people[worker].money, purse) << "no shift, no wage";
        EXPECT_EQ(s.modern.ledger.outflow, outflow);
        EXPECT_EQ(s.ledger.imported[idx(Resource::Food)], food);
        EXPECT_EQ(market_stock(s, Material::Wood), market_wood);
        EXPECT_TRUE(is_commerce_job(s.modern.people[worker].job)) << "the worker keeps the job";
    }
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, AShopWithAShortTillOrdersWhatItCanPay) {
    struct Case {
        std::int64_t spare;
        int clothes, household;
    };
    // Spare = the till beyond the assistant's wage; clothes 60, household 90.
    for (const Case k : {Case{300, 2, 1}, Case{70, 1, 0}, Case{59, 0, 0}}) {
        auto sim = make_village(24);
        auto& s = sim->state();
        const AgentId owner = free_adult(s);
        const AgentId worker = free_adult(s, owner);
        ASSERT_NE(worker, kNoAgent);
        const std::size_t at = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
        hire(s, worker, Occupation::ShopAssistant, s.modern.establishments[at].building);
        demand(s, at, Good::Clothes, 3);
        ASSERT_GE(shelf_target(s, at, Good::Clothes), 6);
        ASSERT_GE(shelf_target(s, at, Good::Household), 4);
        const std::int64_t wage = production_wage(Occupation::ShopAssistant, s.modern.people[worker].education);
        Establishment& e = s.modern.establishments[at];
        set_till(s, e, wage + k.spare);
        const std::int64_t bill = k.clothes * s.cfg.modern.clothes_price + k.household * s.cfg.modern.household_price;
        const std::int64_t outflow = s.modern.ledger.outflow;

        const std::string outcome = commerce_shift(s, worker);
        const Shelf& shelf = shelf_of(s, at);
        EXPECT_EQ(shelf.stock[static_cast<std::size_t>(Good::Clothes)], k.clothes) << "spare " << k.spare << ": " << outcome;
        EXPECT_EQ(shelf.stock[static_cast<std::size_t>(Good::Household)], k.household) << "spare " << k.spare;
        EXPECT_EQ(s.modern.ledger.outflow, outflow + bill);
        const bool stocked = k.clothes + k.household > 0;
        EXPECT_EQ(e.cash, stocked ? k.spare - bill : wage + k.spare) << "the wage is paid only for a shift that stocked something";
        EXPECT_EQ(s.modern.people[worker].job, Occupation::ShopAssistant);
        EXPECT_TRUE(modern_goods_ok(s));
        EXPECT_TRUE(modern_money_ok(s));
        EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
    }
}

TEST(Commerce, PriceIsCostPlusTheOwnersMargin) {
    struct Case {
        int ambition, markup_pct;
        double margin;
    };
    for (const Case k : {Case{0, 67, 0.10}, Case{100, 67, 0.40}, Case{100, 20, 0.20}}) {
        auto sim = make_village(24);
        auto& s = sim->state();
        s.cfg.modern.markup_pct = k.markup_pct;
        stock_market(s);
        const AgentId owner = free_adult(s);
        const AgentId worker = free_adult(s, owner);
        ASSERT_NE(worker, kNoAgent);
        s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Ambition)] = static_cast<std::uint8_t>(k.ambition);
        const std::size_t at = running_bakery(s, owner, s.world.plaza());
        hire(s, worker, Occupation::Baker, s.modern.establishments[at].building);
        demand(s, at, Good::Bread, 15);
        EXPECT_EQ(shelf_price(s, at, Good::Bread), 0) << "nothing priced before the first shift";
        const std::int64_t cost = bakery_inputs(s) + production_wage(Occupation::Baker, s.modern.people[worker].education);

        commerce_shift(s, worker);
        ASSERT_EQ(shelf_of(s, at).stock[kBread], 30);
        const int want = expected_price(static_cast<double>(cost) / 30.0, k.margin);
        EXPECT_EQ(shelf_price(s, at, Good::Bread), want) << "ambition " << k.ambition << " markup " << k.markup_pct;
        EXPECT_EQ(shelf_of(s, at).price[kBread], want);

        const int target = shelf_target(s, at, Good::Bread);
        set_shelf(s, at, Good::Bread, target - 7);
        commerce_shift(s, worker);
        ASSERT_EQ(shelf_of(s, at).stock[kBread], target);
        EXPECT_EQ(shelf_price(s, at, Good::Bread), want) << "a top-up shift does not move the price";
    }
}

TEST(Commerce, AShopImportsClothesAndHouseholdGoods) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Ambition)] = 0;
    const std::size_t at = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    hire(s, worker, Occupation::ShopAssistant, s.modern.establishments[at].building);
    demand(s, at, Good::Clothes, 3);
    ASSERT_GE(shelf_target(s, at, Good::Clothes), 6);
    ASSERT_GE(shelf_target(s, at, Good::Household), 4);
    const std::int64_t till = s.modern.establishments[at].cash, outflow = s.modern.ledger.outflow;
    const std::int64_t wage = production_wage(Occupation::ShopAssistant, s.modern.people[worker].education);
    const std::int64_t bill = 6 * s.cfg.modern.clothes_price + 4 * s.cfg.modern.household_price;

    const std::string outcome = commerce_shift(s, worker);
    const Shelf& shelf = shelf_of(s, at);
    const auto clothes = static_cast<std::size_t>(Good::Clothes), household = static_cast<std::size_t>(Good::Household);
    EXPECT_EQ(shelf.stock[clothes], 6) << outcome;
    EXPECT_EQ(shelf.stock[household], 4);
    EXPECT_EQ(s.modern.commerce.ledger.imported[clothes], 6);
    EXPECT_EQ(s.modern.commerce.ledger.imported[household], 4);
    EXPECT_EQ(s.modern.ledger.outflow, outflow + bill);
    EXPECT_EQ(s.modern.establishments[at].cash, till - bill - wage);
    EXPECT_EQ(shelf_price(s, at, Good::Clothes), expected_price(s.cfg.modern.clothes_price + wage / 10.0, 0.10));
    EXPECT_EQ(shelf_price(s, at, Good::Household), expected_price(s.cfg.modern.household_price + wage / 10.0, 0.10));
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, NoVacancyWhenTheTillCannotPayAShift) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId seeker = free_adult(s, owner);
    ASSERT_NE(seeker, kNoAgent);
    s.modern.people[seeker].education = 0.0f;
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    Establishment& e = s.modern.establishments[at];
    const std::int64_t shift = production_wage(Occupation::Baker, 0.0f) + bakery_inputs(s);

    set_till(s, e, shift - 1);
    const auto none = free_slot(s, seeker);
    EXPECT_TRUE(!none || none->second != e.building) << "the till cannot pay the wage and the inputs";
    set_till(s, e, shift);
    const auto slot = free_slot(s, seeker);
    ASSERT_TRUE(slot.has_value());
    EXPECT_EQ(slot->first, Occupation::Baker);
    EXPECT_EQ(slot->second, e.building);
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, ALosingBakeryClosesAfterTenDays) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId seeker = free_adult(s, owner);
    ASSERT_NE(seeker, kNoAgent);
    s.modern.people[seeker].education = 0.0f;
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;
    set_till(s, s.modern.establishments[at], production_wage(Occupation::Baker, 0.0f) + bakery_inputs(s) - 1);
    const std::int64_t owner_before = s.modern.people[owner].money, till = s.modern.establishments[at].cash;
    ASSERT_GE(till, row_of(BuildingKind::Bakery).jobs.count * production_wage(Occupation::Baker, 0.0f))
        << "the till must cover the payroll, or it closes out of cash on the first day";
    int closed = 0;
    const auto previous = s.on_event;
    s.on_event = [&](const SimEvent& ev) {
        if (previous) previous(ev);
        closed += ev.kind == EventKind::EstablishmentClosed;
    };

    for (int day = 0; day < kCloseAfterLosingDays; ++day) {
        EXPECT_TRUE(s.modern.establishments[at].open()) << "day " << day;
        const auto slot = free_slot(s, seeker);
        EXPECT_TRUE(!slot || slot->second != id) << "day " << day;
        s.world.clock.tick += kTicksPerDay;
        establishments_daily(s);
    }
    const Establishment& e = s.modern.establishments[at];
    EXPECT_FALSE(e.open());
    EXPECT_EQ(closed, 1);
    EXPECT_EQ(s.modern.commerce.closed[0], 1u);
    EXPECT_EQ(e.cash, 0);
    EXPECT_EQ(s.modern.people[owner].money, owner_before + till);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, AStockedShopWithAShortTillDoesNotLoseDays) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    const std::size_t at = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    set_shelf(s, at, Good::Clothes, 3);
    Establishment& e = s.modern.establishments[at];
    set_till(s, e, 30);
    for (int day = 0; day < kCloseAfterLosingDays + 2; ++day) {
        s.world.clock.tick += kTicksPerDay;
        e.day_revenue = 1;
        establishments_daily(s);
        EXPECT_TRUE(e.open()) << "day " << day;
        EXPECT_EQ(e.losing_days, 0) << "day " << day;
    }
    e.day_costs = 1;
    establishments_daily(s);
    EXPECT_EQ(e.losing_days, 1) << "revenue below costs is still a losing day";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, AnIdleShiftEarnsNoRewardAndIsNotCounted) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    hire(s, worker, Occupation::Baker, s.modern.establishments[at].building);
    auto work_once = [&] {
        s.pop.emotions[worker].satisfaction = 0.5f;
        s.modern.people[worker].shifts_today = 0;
        s.pop.action[worker] = ActionState{};
        s.pop.action[worker].type = ActionType::Work;
        s.pop.action[worker].decision.action = ActionType::Work;
        modern_complete(s, worker);
    };

    bool worked = false;
    const std::string first = commerce_shift(s, worker, &worked);
    EXPECT_TRUE(worked) << first;
    set_shelf(s, at, Good::Bread, shelf_target(s, at, Good::Bread));
    const std::string idle = commerce_shift(s, worker, &worked);
    EXPECT_FALSE(worked) << idle;

    const auto shifts = s.modern.counters.shifts;
    const auto received = s.pop.motives[worker].received;
    work_once();
    EXPECT_EQ(s.modern.counters.shifts, shifts) << "an idle shift is not counted";
    EXPECT_FLOAT_EQ(s.pop.emotions[worker].satisfaction, 0.5f) << "an idle shift earns no reward";
    EXPECT_EQ(s.pop.motives[worker].received, received);

    set_shelf(s, at, Good::Bread, 0);
    work_once();
    EXPECT_EQ(s.modern.counters.shifts, shifts + 1) << "a worked shift is counted";
    EXPECT_GT(s.pop.emotions[worker].satisfaction, 0.5f) << "a worked shift is rewarded";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, OwnerDeathWritesOffTheShelf) {
    auto sim = make_village();
    auto& s = sim->state();
    AgentId owner = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].job != Occupation::Shopkeeper && s.pop.stage(a) >= LifeStage::Adult && s.pop.partner[a] != kNoAgent &&
            s.pop.alive[s.pop.partner[a]])
            owner = a;
    ASSERT_NE(owner, kNoAgent);
    const AgentId partner = s.pop.partner[owner];
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;
    shelf_of(s, at).stock[kBread] = 12;
    s.modern.commerce.ledger.made[kBread] += 12;
    const std::int64_t estate = s.modern.people[owner].money + s.modern.establishments[at].cash;
    const std::int64_t partner_before = s.modern.people[partner].money;
    ASSERT_EQ(s.modern.establishments[at].cash, kStartCash);

    s.pop.alive[owner] = false;
    modern_on_death(s, owner);
    EXPECT_FALSE(s.modern.establishments[at].open());
    EXPECT_EQ(s.modern.establishments[at].cash, 0);
    EXPECT_EQ(s.modern.people[partner].money, partner_before + estate) << "the till follows the owner's estate";
    EXPECT_EQ(s.world.building(id)->owner, kNoAgent);
    EXPECT_EQ(shelf_of(s, at).stock[kBread], 0);
    EXPECT_EQ(s.modern.commerce.ledger.written_off[kBread], 12);
    EXPECT_EQ(s.modern.commerce.closed[0], 1u);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, AnOwnerMovingAwayTakesTheTillAndTheShelfIsWrittenOff) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    const std::size_t at = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    const auto clothes = static_cast<std::size_t>(Good::Clothes);
    shelf_of(s, at).stock[clothes] = 3;
    s.modern.commerce.ledger.imported[clothes] += 3;
    const std::int64_t purse = s.modern.people[owner].money + s.modern.establishments[at].cash;

    close_establishments_of(s, owner, Closure::MovedAway);
    EXPECT_FALSE(s.modern.establishments[at].live());
    EXPECT_EQ(s.modern.people[owner].money, purse);
    EXPECT_EQ(shelf_of(s, at).stock[clothes], 0);
    EXPECT_EQ(s.modern.commerce.ledger.written_off[clothes], 3);
    EXPECT_EQ(s.modern.commerce.closed[2], 1u);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, AnUnemployedAdultTakesTheBakeryJobAndBakes) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;
    for (Occupation o : {Occupation::Shopkeeper, Occupation::Doctor, Occupation::Teacher, Occupation::Builder}) {
        if (holder(s, o) != kNoAgent) continue;
        AgentId filler = kNoAgent;
        for (AgentId a = 0; a < s.pop.size() && filler == kNoAgent; ++a)
            if (a != owner && a != worker && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult &&
                (s.modern.people[a].job == Occupation::None || s.modern.people[a].job == Occupation::Farmer))
                filler = a;
        ASSERT_NE(filler, kNoAgent);
        s.modern.people[filler].job = o;
    }
    s.modern.people[worker].job = Occupation::None;
    s.pop.pos[worker] = s.world.building(id)->pos;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
    s.world.clock.tick = 9 * kTicksPerHour;
    Decision work;
    work.action = ActionType::Work;
    ASSERT_TRUE(validate(s, worker, work).ok) << validate(s, worker, work).why;
    begin_action(s, worker, work);
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 80 && s.pop.action[worker].type == ActionType::Work; ++i) tick_actions(s, ready);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::Baker);
    EXPECT_EQ(s.modern.people[worker].workplace, id);
    EXPECT_GT(shelf_of(s, at).stock[kBread], 0);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

namespace {

constexpr std::size_t kMeal = static_cast<std::size_t>(Good::Meal), kClothes = static_cast<std::size_t>(Good::Clothes);

// A business beside the plaza with `n` of `g` on its shelf at `price`.
std::size_t stocked(WorldState& s, BuildingKind kind, AgentId owner, Good g, int n, int price) {
    const std::size_t at = running_business(s, kind, owner, s.world.plaza());
    set_shelf(s, at, g, n);
    shelf_of(s, at).price[static_cast<std::size_t>(g)] = price;
    return at;
}

Decision buy_of(Good g, int amount = 1) {
    Decision d;
    d.action = ActionType::Buy;
    d.item = good_item(g);
    d.amount = static_cast<std::uint16_t>(amount);
    return d;
}

// Food and water carried are booked as eaten, so a test controls what someone has without unbalancing the ledger.
void empty_hands(WorldState& s, AgentId a) {
    for (Resource r : {Resource::Food, Resource::Water}) {
        s.ledger.consumed[idx(r)] += s.pop.inventory[a][idx(r)];
        s.pop.inventory[a][idx(r)] = 0;
    }
}

void place(WorldState& s, AgentId a, Vec2i p) {
    s.pop.pos[a] = p;
    s.grid.rebuild(s.pop.pos, s.pop.alive);
}

struct Outcome {
    bool done = false, ok = false;
    std::string note;
};

void watch(WorldState& s, AgentId a, Outcome& out) {
    s.on_event = [&s, a, &out](const SimEvent& ev) {
        if (ev.a != a || out.done || (ev.kind != EventKind::ActionCompleted && ev.kind != EventKind::ActionFailed)) return;
        out = {true, ev.kind == EventKind::ActionCompleted, ev.note};
    };
}

void finish(WorldState& s, AgentId a, Outcome& out) {
    std::vector<std::pair<AgentId, Trigger>> ready;
    for (int i = 0; i < 400 && !out.done; ++i) tick_actions(s, ready);
}

// Runs `d` for `a` through the world: validation, the walk to where it is done, and completion.
Outcome act(WorldState& s, AgentId a, const Decision& d) {
    if (const Validation v = validate(s, a, d); !v.ok) return {true, false, v.why};
    Outcome out;
    const auto previous = s.on_event;
    watch(s, a, out);
    begin_action(s, a, d);
    finish(s, a, out);
    s.on_event = previous;
    return out;
}

const Option* good_option(const std::vector<Option>& opts, Good g) {
    for (const Option& o : opts)
        if (o.decision.action == ActionType::Buy && o.decision.item == good_item(g)) return &o;
    return nullptr;
}

float propensity(const WorldState& s, AgentId a) {
    const auto& p = s.pop.personality[a];
    return 0.2f + 0.4f * p.get(Trait::Extraversion) + 0.2f * (1.0f - p.get(Trait::Conscientiousness));
}

}  // namespace

TEST(Commerce, BreadIsBoughtCarriedAndEaten) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId buyer = free_adult(s, owner);
    ASSERT_NE(buyer, kNoAgent);
    const int food = district_of(s, buyer).food_price;
    ASSERT_GT(food, 0);
    const std::size_t at = stocked(s, BuildingKind::Bakery, owner, Good::Bread, 10, food);
    const Vec2i bakery = s.world.building(s.modern.establishments[at].building)->pos;
    grant(s, buyer, 1000);
    empty_hands(s, buyer);
    place(s, buyer, s.world.plaza());
    s.pop.needs[buyer].hunger = 80.0f;

    Decision eat;
    eat.action = ActionType::Eat;
    EXPECT_FALSE(validate(s, buyer, eat).ok) << "nothing to eat yet";

    const AgentObservation o = observe(s, buyer, Trigger::Idle, {});
    EXPECT_EQ(o.modern.seller_distance[kBread], chebyshev(s.world.plaza(), bakery));
    EXPECT_EQ(o.modern.price[kBread], food);
    const Option* bread = good_option(instinct_options(o), Good::Bread);
    ASSERT_NE(bread, nullptr) << "hungry, and bread costs no more than food";
    EXPECT_EQ(bread->decision.amount, kBreadCarry);
    shelf_of(s, at).price[kBread] = food + 1;
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Bread), nullptr)
        << "dearer than food at the market: buy food there";
    shelf_of(s, at).price[kBread] = food;
    s.pop.needs[buyer].hunger = 20.0f;
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Bread), nullptr) << "not hungry";
    s.pop.needs[buyer].hunger = 80.0f;

    const std::int64_t till = s.modern.establishments[at].cash;
    const Outcome bought = act(s, buyer, buy_of(Good::Bread, 3));
    ASSERT_TRUE(bought.ok) << bought.note;
    EXPECT_EQ(s.pop.pos[buyer], bakery) << "bought where it is sold";
    EXPECT_EQ(goods_of(s, buyer).bread, 3);
    EXPECT_EQ(shelf_of(s, at).stock[kBread], 7);
    EXPECT_EQ(s.modern.people[buyer].money, 1000 - 3 * food);
    EXPECT_EQ(s.modern.establishments[at].cash, till + 3 * food);
    EXPECT_EQ(s.modern.establishments[at].day_revenue, 3 * food);
    EXPECT_EQ(shelf_of(s, at).served_today, 1);
    EXPECT_EQ(shelf_of(s, at).sold, 3u);
    EXPECT_EQ(shelf_of(s, at).sold_today[kBread], 3);
    EXPECT_EQ(s.modern.commerce.ledger.sold[kBread], 3);
    EXPECT_EQ(observe(s, buyer, Trigger::Idle, {}).modern.bread, 3);

    const auto food_eaten = s.ledger.consumed[idx(Resource::Food)];
    s.pop.inventory[buyer][idx(Resource::Food)] = 1;
    s.ledger.imported[idx(Resource::Food)] += 1;
    const Outcome ate = act(s, buyer, eat);
    ASSERT_TRUE(ate.ok) << ate.note;
    EXPECT_FLOAT_EQ(s.pop.needs[buyer].hunger, 45.0f);
    EXPECT_EQ(goods_of(s, buyer).bread, 2) << "carried bread is eaten first";
    EXPECT_EQ(s.pop.inventory[buyer][idx(Resource::Food)], 1);
    EXPECT_EQ(s.ledger.consumed[idx(Resource::Food)], food_eaten);
    EXPECT_EQ(s.modern.commerce.ledger.consumed[kBread], 1);

    empty_hands(s, buyer);
    EXPECT_TRUE(validate(s, buyer, eat).ok) << "bread alone is something to eat";
    EXPECT_TRUE(act(s, buyer, eat).ok);
    EXPECT_EQ(goods_of(s, buyer).bread, 1);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, AMealIsEatenWhereItIsBought) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId buyer = free_adult(s, owner);
    ASSERT_NE(buyer, kNoAgent);
    const auto& here = district_of(s, buyer);
    const int fair = static_cast<int>(std::floor(1.7 * here.food_price + here.water_price));
    const std::size_t at = stocked(s, BuildingKind::Restaurant, owner, Good::Meal, 5, fair);
    grant(s, buyer, 1000);
    empty_hands(s, buyer);
    place(s, buyer, s.world.plaza());
    s.pop.needs[buyer].hunger = 80.0f;
    s.pop.needs[buyer].thirst = 70.0f;

    EXPECT_NE(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Meal), nullptr);
    s.pop.needs[buyer].thirst = 20.0f;
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Meal), nullptr) << "hungry but not thirsty";
    s.pop.needs[buyer].thirst = 70.0f;
    shelf_of(s, at).price[kMeal] = fair + 1;
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Meal), nullptr)
        << "dearer than the food and water it replaces";
    shelf_of(s, at).price[kMeal] = fair;

    const std::int64_t till = s.modern.establishments[at].cash;
    const Outcome out = act(s, buyer, buy_of(Good::Meal));
    ASSERT_TRUE(out.ok) << out.note;
    EXPECT_FLOAT_EQ(s.pop.needs[buyer].hunger, 20.0f);
    EXPECT_FLOAT_EQ(s.pop.needs[buyer].thirst, 30.0f);
    EXPECT_EQ(goods_of(s, buyer).bread, 0) << "a meal is not carried";
    EXPECT_EQ(shelf_of(s, at).stock[kMeal], 4);
    EXPECT_EQ(s.modern.commerce.ledger.consumed[kMeal], 1);
    EXPECT_EQ(s.modern.commerce.ledger.sold[kMeal], 1);
    EXPECT_EQ(s.modern.people[buyer].money, 1000 - fair);
    EXPECT_EQ(s.modern.establishments[at].cash, till + fair);
    EXPECT_EQ(shelf_of(s, at).served_today, 1);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, SpareMoneyBuysClothesWhenWorn) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId buyer = free_adult(s, owner);
    ASSERT_NE(buyer, kNoAgent);
    const int price = 70;
    const std::size_t at = stocked(s, BuildingKind::Shop, owner, Good::Clothes, 3, price);
    const std::int64_t reserve = living_reserve(s, buyer);
    grant(s, buyer, reserve + 4 * price + 10);
    place(s, buyer, s.world.plaza());
    goods_of(s, buyer).clothes = 0;

    const AgentObservation o = observe(s, buyer, Trigger::Idle, {});
    EXPECT_EQ(o.modern.spare_money, 4 * price + 10);
    EXPECT_EQ(o.modern.clothes, 0);
    EXPECT_EQ(o.modern.price[kClothes], price);
    const Option* opt = good_option(instinct_options(o), Good::Clothes);
    ASSERT_NE(opt, nullptr);
    EXPECT_NEAR(opt->instinct, propensity(s, buyer), 1e-5f) << "plenty of spare money, clothes worn out";
    goods_of(s, buyer).clothes = 50;
    opt = good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Clothes);
    ASSERT_NE(opt, nullptr);
    EXPECT_NEAR(opt->instinct, 0.5f * propensity(s, buyer), 1e-5f) << "half worn";
    goods_of(s, buyer).clothes = 0;

    s.pop.emotions[buyer].satisfaction = 0.5f;
    const std::int64_t till = s.modern.establishments[at].cash, money = s.modern.people[buyer].money;
    const Outcome out = act(s, buyer, buy_of(Good::Clothes));
    ASSERT_TRUE(out.ok) << out.note;
    EXPECT_EQ(goods_of(s, buyer).clothes, 100);
    EXPECT_EQ(s.modern.people[buyer].money, money - price);
    EXPECT_EQ(s.modern.establishments[at].cash, till + price);
    EXPECT_EQ(shelf_of(s, at).stock[kClothes], 2);
    EXPECT_EQ(s.modern.commerce.ledger.consumed[kClothes], 1);
    EXPECT_GT(s.pop.emotions[buyer].satisfaction, 0.5f) << "new clothes are a satisfaction";
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Clothes), nullptr) << "nothing worn, nothing to buy";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, NoSpareMoneyNoClothes) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId buyer = free_adult(s, owner);
    ASSERT_NE(buyer, kNoAgent);
    const int price = 70;
    stocked(s, BuildingKind::Shop, owner, Good::Clothes, 3, price);
    const std::int64_t reserve = living_reserve(s, buyer);
    place(s, buyer, s.world.plaza());
    goods_of(s, buyer).clothes = 0;

    grant(s, buyer, reserve + price - 1);
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Clothes), nullptr)
        << "money above the reserve below the price";
    grant(s, buyer, reserve / 2);
    EXPECT_EQ(good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Clothes), nullptr) << "below the reserve";
    grant(s, buyer, reserve + 2 * price);
    const Option* opt = good_option(instinct_options(observe(s, buyer, Trigger::Idle, {})), Good::Clothes);
    ASSERT_NE(opt, nullptr);
    EXPECT_NEAR(opt->instinct, 0.5f * propensity(s, buyer), 1e-5f) << "spare money for two: half the urge";
}

TEST(Commerce, EmptyShelfOrBrokePayerIsRefused) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId buyer = free_adult(s, owner);
    ASSERT_NE(buyer, kNoAgent);
    const int food = district_of(s, buyer).food_price;
    const std::size_t at = stocked(s, BuildingKind::Bakery, owner, Good::Bread, 2, food);
    ASSERT_GT(chebyshev(s.world.building(s.modern.establishments[at].building)->pos, s.world.plaza()), 0);
    grant(s, buyer, 500);
    empty_hands(s, buyer);
    s.pop.needs[buyer].hunger = 80.0f;
    const std::int64_t till = s.modern.establishments[at].cash;
    const auto previous = s.on_event;

    auto start = [&] {
        place(s, buyer, s.world.plaza());
        const Decision d = buy_of(Good::Bread, 2);
        EXPECT_TRUE(validate(s, buyer, d).ok) << validate(s, buyer, d).why;
        begin_action(s, buyer, d);
        std::vector<std::pair<AgentId, Trigger>> ready;
        tick_actions(s, ready);
        EXPECT_EQ(s.pop.action[buyer].type, ActionType::Buy) << "still on the way";
    };

    Outcome emptied;
    watch(s, buyer, emptied);
    start();
    set_shelf(s, at, Good::Bread, 0);
    finish(s, buyer, emptied);
    ASSERT_TRUE(emptied.done);
    EXPECT_FALSE(emptied.ok);
    EXPECT_NE(emptied.note.find("bread"), std::string::npos) << emptied.note;
    EXPECT_EQ(s.modern.people[buyer].money, 500);
    EXPECT_EQ(s.modern.establishments[at].cash, till);
    EXPECT_EQ(goods_of(s, buyer).bread, 0);
    EXPECT_EQ(shelf_of(s, at).served_today, 0);
    EXPECT_EQ(s.modern.commerce.ledger.sold[kBread], 0);
    const AgentObservation o = observe(s, buyer, Trigger::Idle, {});
    EXPECT_EQ(o.modern.seller_distance[kBread], -1);
    EXPECT_EQ(good_option(instinct_options(o), Good::Bread), nullptr) << "an empty shelf is not chosen again";

    set_shelf(s, at, Good::Bread, 2);
    Outcome broke;
    watch(s, buyer, broke);
    start();
    grant(s, buyer, 0);
    finish(s, buyer, broke);
    ASSERT_TRUE(broke.done);
    EXPECT_FALSE(broke.ok);
    EXPECT_NE(broke.note.find("money"), std::string::npos) << broke.note;
    EXPECT_EQ(shelf_of(s, at).stock[kBread], 2);
    EXPECT_EQ(s.modern.establishments[at].cash, till);
    EXPECT_EQ(goods_of(s, buyer).bread, 0);
    EXPECT_EQ(s.modern.commerce.ledger.sold[kBread], 0);
    s.on_event = previous;
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, MoneyAndGoodsAreConservedOverTenDays) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    std::vector<AgentId> taken;
    auto next = [&] {
        for (AgentId a = 0; a < s.pop.size(); ++a) {
            const Occupation j = s.modern.people[a].job;
            if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && std::ranges::find(taken, a) == taken.end() &&
                (j == Occupation::None || j == Occupation::Farmer || j == Occupation::Remote)) {
                taken.push_back(a);
                return a;
            }
        }
        throw std::runtime_error("not enough free adults");
    };
    for (const auto [kind, job] : {std::pair{BuildingKind::Bakery, Occupation::Baker}, std::pair{BuildingKind::Restaurant, Occupation::Cook},
                                   std::pair{BuildingKind::Shop, Occupation::ShopAssistant}}) {
        const std::size_t at = running_business(s, kind, next(), s.world.plaza());
        hire(s, next(), job, s.modern.establishments[at].building);
    }
    for (int day = 1; day <= 10; ++day) {
        sim->run_ticks(kTicksPerDay);
        EXPECT_TRUE(sim->conservation_ok()) << "day " << day << "\n" << sim->conservation_report();
        EXPECT_TRUE(modern_goods_ok(s)) << "day " << day;
        EXPECT_TRUE(modern_money_ok(s)) << "day " << day;
        EXPECT_TRUE(modern_materials_ok(s)) << "day " << day;
    }
    std::int64_t sold = 0;
    for (auto n : s.modern.commerce.ledger.sold) sold += n;
    EXPECT_GT(sold, 0) << "people buy what the businesses make";
}

TEST(Commerce, ADeadPersonsBreadIsWrittenOff) {
    auto sim = make_village();
    auto& s = sim->state();
    const AgentId a = first_adult(s);
    ASSERT_NE(a, kNoAgent);
    goods_of(s, a).bread = 2;
    s.modern.commerce.ledger.made[kBread] += 2;
    s.pop.alive[a] = false;
    modern_on_death(s, a);
    EXPECT_EQ(goods_of(s, a).bread, 0);
    EXPECT_EQ(s.modern.commerce.ledger.written_off[kBread], 2);
    EXPECT_TRUE(modern_goods_ok(s));
}

TEST(Commerce, BreadCarriedByAHouseholdThatMovesAwayIsWrittenOff) {
    auto sim = make_village();
    auto& s = sim->state();
    s.cfg.life.days_per_year = 1.0f;
    s.cfg.modern.departure = 1.0f;
    int carriers = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) != LifeStage::Adult) continue;
        s.modern.people[a].money = 0;
        s.pop.needs[a].hunger = 90.0f;
        goods_of(s, a).bread = 2;
        s.modern.commerce.ledger.made[kBread] += 2;
        ++carriers;
    }
    ASSERT_GT(carriers, 0);
    ASSERT_TRUE(modern_goods_ok(s));
    modern_departures(s);
    int left = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (s.pop.left_at[a] == kNever) continue;
        EXPECT_EQ(goods_of(s, a).bread, 0);
        ++left;
    }
    EXPECT_GT(left, 0) << "hungry and broke adults leave";
    EXPECT_GT(s.modern.commerce.ledger.written_off[kBread], 0);
    EXPECT_TRUE(modern_goods_ok(s));
}

TEST(Commerce, AShelfThatSellsNothingClosesAfterTenDays) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    const std::size_t at = stocked(s, BuildingKind::Shop, owner, Good::Clothes, 3, 70);
    Establishment& e = s.modern.establishments[at];
    auto day = [&](std::int64_t revenue) {
        s.world.clock.tick += kTicksPerDay;
        e.day_revenue = revenue;
        establishments_daily(s);
    };
    for (int d = 0; d + 1 < kCloseAfterLosingDays; ++d) day(0);
    EXPECT_TRUE(e.open());
    EXPECT_EQ(e.losing_days, kCloseAfterLosingDays - 1);
    day(70);
    EXPECT_EQ(e.losing_days, 0) << "a sale breaks the run";
    for (int d = 0; d < kCloseAfterLosingDays; ++d) day(0);
    EXPECT_FALSE(e.open()) << "ten days without a sale while goods wait on the shelf";
    EXPECT_EQ(s.modern.commerce.ledger.written_off[kClothes], 3);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, AKitchenThatCannotPayTheWholeBillBuysNothing) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    const BuildingId id = s.modern.establishments[at].building;
    hire(s, worker, Occupation::Baker, id);
    const std::int64_t wage = production_wage(Occupation::Baker, s.modern.people[worker].education);
    demand(s, at, Good::Bread, 15);
    ASSERT_GE(shelf_target(s, at, Good::Bread), 30);
    Establishment& e = s.modern.establishments[at];
    set_till(s, e, wage + bakery_inputs(s) - 1);
    const int market_wood = market_stock(s, Material::Wood);
    const auto food = s.ledger.imported[idx(Resource::Food)];
    const std::int64_t purse = s.modern.people[worker].money, outflow = s.modern.ledger.outflow;

    bool worked = true;
    const std::string outcome = commerce_shift(s, worker, &worked);
    EXPECT_FALSE(worked) << outcome;
    EXPECT_EQ(e.cash, wage + bakery_inputs(s) - 1) << outcome;
    EXPECT_EQ(e.day_costs, 0);
    EXPECT_EQ(market_stock(s, Material::Wood), market_wood) << "no wood bought for a batch it cannot finish";
    EXPECT_EQ(s.world.building(id)->storage[idx(Resource::Wood)], 0);
    EXPECT_EQ(s.ledger.imported[idx(Resource::Food)], food);
    EXPECT_EQ(s.modern.ledger.outflow, outflow);
    EXPECT_EQ(shelf_of(s, at).stock[kBread], 0);
    EXPECT_EQ(s.modern.people[worker].money, purse);
    EXPECT_EQ(s.modern.people[worker].job, Occupation::Baker) << "the worker keeps the job";

    set_till(s, e, wage + bakery_inputs(s));
    commerce_shift(s, worker, &worked);
    EXPECT_TRUE(worked);
    EXPECT_EQ(shelf_of(s, at).stock[kBread], 30);
    EXPECT_EQ(e.cash, 0);
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(modern_materials_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, TheShelfTargetFollowsYesterdaysSales) {
    auto sim = make_village(24);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId baker = free_adult(s, owner);
    ASSERT_NE(baker, kNoAgent);
    const std::size_t bakery = running_bakery(s, owner, s.world.plaza());
    const std::size_t restaurant = running_business(s, BuildingKind::Restaurant, owner, s.world.plaza());
    const std::size_t shop = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    hire(s, baker, Occupation::Baker, s.modern.establishments[bakery].building);

    EXPECT_EQ(shelf_target(s, bakery, Good::Bread), kFoodShelfFloor) << "nothing sold yet: the floor, however many live near";
    EXPECT_EQ(shelf_target(s, restaurant, Good::Meal), kFoodShelfFloor);
    EXPECT_EQ(shelf_target(s, shop, Good::Clothes), kWaresShelfFloor);
    EXPECT_EQ(shelf_target(s, shop, Good::Household), kWaresShelfFloor);
    EXPECT_EQ(shelf_target(s, bakery, Good::Meal), 0) << "a bakery sells no meals";

    shelf_of(s, bakery).sold_today[kBread] = 10;
    commerce_daily(s);
    EXPECT_EQ(shelf_of(s, bakery).sold_yesterday[kBread], 10);
    EXPECT_EQ(shelf_of(s, bakery).sold_today[kBread], 0);
    EXPECT_EQ(shelf_target(s, bakery, Good::Bread), 20) << "two days of what sold yesterday";
    commerce_shift(s, baker);
    EXPECT_EQ(shelf_of(s, bakery).stock[kBread], 20);

    commerce_daily(s);
    EXPECT_EQ(shelf_target(s, bakery, Good::Bread), kFoodShelfFloor) << "a day without sales falls back to the floor";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, MissedBuyersRaiseTheNextTarget) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId walker = free_adult(s, owner);
    ASSERT_NE(walker, kNoAgent);
    const int food = district_of(s, walker).food_price;
    const std::size_t at = stocked(s, BuildingKind::Bakery, owner, Good::Bread, 2, food);
    const Vec2i bakery = s.world.building(s.modern.establishments[at].building)->pos;
    grant(s, walker, 500);
    empty_hands(s, walker);
    place(s, walker, s.world.plaza());
    const Decision d = buy_of(Good::Bread, 1);
    ASSERT_TRUE(validate(s, walker, d).ok) << validate(s, walker, d).why;
    Outcome emptied;
    const auto previous = s.on_event;
    watch(s, walker, emptied);
    begin_action(s, walker, d);
    std::vector<std::pair<AgentId, Trigger>> ready;
    tick_actions(s, ready);
    set_shelf(s, at, Good::Bread, 0);
    finish(s, walker, emptied);
    s.on_event = previous;
    ASSERT_TRUE(emptied.done);
    EXPECT_FALSE(emptied.ok) << "the shelf emptied on the way";
    EXPECT_EQ(shelf_of(s, at).missed_today[kBread], 1) << "a buyer who arrives at an empty shelf is missed demand";

    int refused = 0;
    for (AgentId a = 0; a < s.pop.size() && refused < 4; ++a) {
        if (a == owner || a == walker || !s.pop.alive[a]) continue;
        grant(s, a, 500);
        place(s, a, bakery);
        commerce_buy(s, a, Good::Bread, 1);
        ++refused;
    }
    ASSERT_EQ(refused, 4);
    EXPECT_EQ(shelf_of(s, at).missed_today[kBread], 5);
    EXPECT_EQ(shelf_of(s, at).sold_today[kBread], 0);
    EXPECT_EQ(s.modern.commerce.ledger.sold[kBread], 0);

    commerce_daily(s);
    EXPECT_EQ(shelf_of(s, at).missed_yesterday[kBread], 5);
    EXPECT_EQ(shelf_of(s, at).missed_today[kBread], 0);
    EXPECT_GE(shelf_target(s, at, Good::Bread), 2 * 5) << "five refused on an empty shelf";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, AShopRestocksToItsTarget) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId worker = free_adult(s, owner);
    ASSERT_NE(worker, kNoAgent);
    const std::size_t at = running_business(s, BuildingKind::Shop, owner, s.world.plaza());
    hire(s, worker, Occupation::ShopAssistant, s.modern.establishments[at].building);
    demand(s, at, Good::Clothes, 15);
    shelf_of(s, at).missed_yesterday[kClothes] = 5;
    const auto household = static_cast<std::size_t>(Good::Household);
    ASSERT_EQ(shelf_target(s, at, Good::Clothes), 40);
    ASSERT_EQ(shelf_target(s, at, Good::Household), kWaresShelfFloor);
    set_shelf(s, at, Good::Clothes, 3);
    const std::int64_t wage = regulated_wage(s, production_wage(Occupation::ShopAssistant, s.modern.people[worker].education));
    const std::int64_t bill = 37 * s.cfg.modern.clothes_price + 4 * s.cfg.modern.household_price;
    Establishment& e = s.modern.establishments[at];
    set_till(s, e, wage + bill + 1);
    const std::int64_t outflow = s.modern.ledger.outflow;

    const std::string outcome = commerce_shift(s, worker);
    EXPECT_EQ(shelf_of(s, at).stock[kClothes], 40) << "one shift fills the shelf to its target: " << outcome;
    EXPECT_EQ(shelf_of(s, at).stock[household], 4);
    EXPECT_EQ(s.modern.ledger.outflow, outflow + bill);
    EXPECT_EQ(e.cash, 1) << "the wage was reserved and paid";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

TEST(Commerce, TheLanguageModelIsOfferedWhatThePolicyWouldBuy) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId a = first_adult(s);
    ASSERT_NE(a, kNoAgent);
    AgentObservation o = observe(s, a, Trigger::Idle, {});
    ASSERT_TRUE(o.modern.on);
    o.modern.seller_distance = {-1, -1, -1, -1};
    o.modern.price = {};
    o.modern.clothes = 0;
    o.modern.spendable = 1000;
    o.modern.spare_money = 1000;
    o.modern.price[kClothes] = 60;
    auto offered = [](const AgentObservation& ob) { return decision_schema(ob).dump().find(R"(["clothes"])") != std::string::npos; };
    auto chosen = [](const AgentObservation& ob) { return good_option(instinct_options(ob), Good::Clothes) != nullptr; };

    o.modern.seller_distance[kClothes] = kServiceReach;
    EXPECT_TRUE(offered(o)) << "a shop within reach, money to spare";
    EXPECT_TRUE(chosen(o));

    o.modern.seller_distance[kClothes] = kServiceReach + 1;
    EXPECT_FALSE(offered(o)) << "beyond the service reach";
    EXPECT_FALSE(chosen(o));

    o.modern.seller_distance[kClothes] = 5;
    o.modern.spare_money = 59;
    EXPECT_FALSE(offered(o)) << "only the living reserve would pay for it";
    EXPECT_FALSE(chosen(o));
}

TEST(Commerce, AnUnstaffedBusinessIsIdleOnlyBelowTheBandedWage) {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    cfg.modern.commerce = true;
    cfg.modern.pay_band = 1.0f;
    SimulationOptions opts;
    opts.write_log = false;
    opts.autosave = false;
    Simulation sim(std::move(cfg), std::move(opts));
    sim.initialize();
    auto& s = sim.state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    Establishment& e = s.modern.establishments[at];
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].workplace == e.building) s.modern.people[a].workplace = kNoBuilding;
    const std::int64_t gross = production_wage(Occupation::Baker, 0.0f), banded = regulated_wage(s, gross);
    ASSERT_LT(banded, gross) << "the band caps the baker's wage";
    const Building& b = *s.world.building(e.building);
    const std::int64_t cash = banded + commerce_input_cost(s, b);
    ASSERT_GE(cash, row_of(BuildingKind::Bakery).jobs.count * gross) << "enough for the payroll, so it does not close for cash";
    set_till(s, e, cash);

    s.world.clock.tick += kTicksPerDay;
    establishments_daily(s);
    EXPECT_TRUE(e.open());
    EXPECT_EQ(e.losing_days, 0) << "the till pays a shift at the wage the band allows";
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, OnlyAnEmptyShelfCountsAsMissedDemand) {
    auto sim = make_village(24);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    const AgentId buyer = free_adult(s, owner);
    ASSERT_NE(buyer, kNoAgent);
    const int food = district_of(s, buyer).food_price;
    const std::size_t near = stocked(s, BuildingKind::Bakery, owner, Good::Bread, 2, food);
    grant(s, buyer, 500);
    empty_hands(s, buyer);
    const auto previous = s.on_event;

    // Sets off for the stocked bakery; `meanwhile` runs after the first step, then the purchase completes.
    auto attempt = [&](auto meanwhile) {
        place(s, buyer, s.world.plaza());
        const Decision d = buy_of(Good::Bread, 1);
        EXPECT_TRUE(validate(s, buyer, d).ok) << validate(s, buyer, d).why;
        Outcome out;
        watch(s, buyer, out);
        begin_action(s, buyer, d);
        std::vector<std::pair<AgentId, Trigger>> ready;
        tick_actions(s, ready);
        meanwhile();
        finish(s, buyer, out);
        s.on_event = previous;
        return out;
    };

    const Outcome broke_at_stock = attempt([&] { grant(s, buyer, 0); });
    EXPECT_FALSE(broke_at_stock.ok);
    EXPECT_NE(broke_at_stock.note.find("money"), std::string::npos) << broke_at_stock.note;
    EXPECT_EQ(shelf_of(s, near).missed_today[kBread], 0) << "refused for money at a stocked shelf";

    grant(s, buyer, 500);
    std::size_t far = 0;
    const Outcome broke_at_empty = attempt([&] {
        set_shelf(s, near, Good::Bread, 0);
        far = stocked(s, BuildingKind::Bakery, owner, Good::Bread, 2, food);
        grant(s, buyer, 0);
    });
    EXPECT_FALSE(broke_at_empty.ok);
    EXPECT_NE(broke_at_empty.note.find("money"), std::string::npos) << "bread is still sold elsewhere: " << broke_at_empty.note;
    EXPECT_EQ(shelf_of(s, near).missed_today[kBread], 0) << "a buyer who could not pay is not demand the shelf missed";

    set_shelf(s, near, Good::Bread, 2);
    set_shelf(s, far, Good::Bread, 0);
    grant(s, buyer, 500);
    const Outcome sold_out = attempt([&] { set_shelf(s, near, Good::Bread, 0); });
    EXPECT_FALSE(sold_out.ok);
    EXPECT_NE(sold_out.note.find("for sale"), std::string::npos) << sold_out.note;
    EXPECT_EQ(shelf_of(s, near).missed_today[kBread], 1) << "nobody had bread left when the buyer arrived";
    EXPECT_TRUE(modern_goods_ok(s));
    EXPECT_TRUE(modern_money_ok(s));
    EXPECT_TRUE(sim->conservation_ok()) << sim->conservation_report();
}

namespace {

std::unique_ptr<Simulation> banded_village(float band) {
    auto cfg = test::small_config(10, 42);
    cfg.world.scenario = "modern_village";
    cfg.modern.disease = false;
    cfg.modern.commerce = true;
    cfg.modern.pay_band = band;
    SimulationOptions opts;
    opts.write_log = false;
    opts.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(opts));
    sim->initialize();
    return sim;
}

}  // namespace

TEST(Commerce, AVacancyIsOfferedAtTheBandedWage) {
    auto sim = banded_village(1.0f);
    auto& s = sim->state();
    stock_market(s);
    const AgentId owner = free_adult(s);
    const AgentId seeker = free_adult(s, owner);
    ASSERT_NE(seeker, kNoAgent);
    const std::size_t at = running_bakery(s, owner, s.world.plaza());
    Establishment& e = s.modern.establishments[at];
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].workplace == e.building) s.modern.people[a].workplace = kNoBuilding;
    const std::int64_t gross = production_wage(Occupation::Baker, s.modern.people[seeker].education), banded = regulated_wage(s, gross);
    ASSERT_LT(banded, gross) << "the band caps the baker's wage";
    const std::int64_t inputs = commerce_input_cost(s, *s.world.building(e.building));

    set_till(s, e, banded + inputs - 1);
    const auto none = free_slot(s, seeker);
    EXPECT_FALSE(none && none->second == e.building) << "the till cannot pay even the banded wage";

    set_till(s, e, banded + inputs);
    const auto slot = free_slot(s, seeker);
    ASSERT_TRUE(slot.has_value()) << "the till pays the wage the band allows";
    EXPECT_EQ(slot->second, e.building);
    EXPECT_TRUE(modern_money_ok(s));
}

TEST(Commerce, TheSummaryReportsDaysOpenOpenerTraitsAndTheAdultsToCompareThemWith) {
    auto sim = make_village(14);
    auto& s = sim->state();
    const AgentId keeper = free_adult(s), leaver = free_adult(s, keeper);
    ASSERT_NE(keeper, kNoAgent);
    ASSERT_NE(leaver, kNoAgent);
    running_bakery(s, keeper, s.world.plaza());
    const std::size_t shop = running_business(s, BuildingKind::Shop, leaver, s.world.plaza());
    s.world.clock.tick += 5 * kTicksPerDay;
    close_establishments_of(s, leaver, Closure::MovedAway);

    const nlohmann::json c = modern_json(s)["commerce"];
    const auto& list = c["businesses"];
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0]["owner"], static_cast<int>(keeper));
    EXPECT_FLOAT_EQ(list[0]["ambition"].get<float>(), static_cast<float>(s.pop.personality[keeper].get(Trait::Ambition)));
    EXPECT_FLOAT_EQ(list[0]["extraversion"].get<float>(), static_cast<float>(s.pop.personality[keeper].get(Trait::Extraversion)));
    EXPECT_EQ(list[0]["days_open"], 5) << "an open business counts up to today";
    EXPECT_EQ(list[1]["owner"], -1) << "a business whose owner left has no owner to read";
    EXPECT_EQ(list[1]["days_open"], 5) << "a closed one counts to its closing day";
    EXPECT_EQ(list[1]["closed_day"], s.modern.establishments[shop].closed_day);

    int adults = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) adults += s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult;
    EXPECT_EQ(c["adults"]["count"], adults);
    EXPECT_GE(c["adults"]["ambition_mean"].get<double>(), 0.0);
    EXPECT_LE(c["adults"]["ambition_mean"].get<double>(), 1.0);
    EXPECT_GE(c["adults"]["extraversion_mean"].get<double>(), 0.0);
    EXPECT_GT(c["top10_share"].get<double>(), 0.0);
    EXPECT_LE(c["top10_share"].get<double>(), 1.0);
}

TEST(Commerce, TheTopTenthShareIsTheRichestTenthOfAdultsMoney) {
    auto sim = make_village(10);
    auto& s = sim->state();
    std::vector<AgentId> adults;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) adults.push_back(a);
    ASSERT_GE(adults.size(), 2u);
    ASSERT_LE(adults.size(), 10u) << "one adult is the richest tenth";
    for (AgentId a : adults) grant(s, a, 100);
    grant(s, adults.front(), 1100);

    const double total = 100.0 * static_cast<double>(adults.size() - 1) + 1100.0;
    EXPECT_NEAR(modern_json(s)["commerce"]["top10_share"].get<double>(), 1100.0 / total, 1e-9);
    for (AgentId a : adults) grant(s, a, 100);
    EXPECT_NEAR(modern_json(s)["commerce"]["top10_share"].get<double>(), 100.0 / (100.0 * static_cast<double>(adults.size())), 1e-9);
}

TEST(Commerce, AnEmptyBusinessCanAffordItsPayrollAtTheBandedWage) {
    auto sim = banded_village(1.0f);
    auto& s = sim->state();
    const AgentId owner = free_adult(s);
    ASSERT_NE(owner, kNoAgent);
    const std::size_t at = running_business(s, BuildingKind::Restaurant, owner, s.world.plaza());
    Establishment& e = s.modern.establishments[at];
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.modern.people[a].workplace == e.building) s.modern.people[a].workplace = kNoBuilding;
    const JobSlots& jobs = row_of(BuildingKind::Restaurant).jobs;
    const std::int64_t gross = production_wage(jobs.occupation, 0.0f), banded = regulated_wage(s, gross);
    ASSERT_LT(banded, gross);
    ASSERT_GE(jobs.count, 1);
    set_till(s, e, jobs.count * banded);

    s.world.clock.tick += kTicksPerDay;
    establishments_daily(s);
    EXPECT_TRUE(e.open()) << "the payroll is owed at the wage the band allows, not closed out of cash";
    EXPECT_TRUE(modern_money_ok(s));
}
