#include "modern/commerce.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "modern/economy.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "modern/regime.hpp"
#include "simulation/state.hpp"
#include "world/buildings.hpp"
#include "world/world.hpp"

namespace ase {

bool CommerceState::empty() const {
    auto zero = [](const auto& a) { return std::ranges::all_of(a, [](auto v) { return v == 0; }); };
    return shelves.empty() && people.empty() && zero(ledger.made) && zero(ledger.imported) && zero(ledger.sold) && zero(ledger.consumed) &&
           zero(ledger.written_off) && zero(opened) && zero(closed);
}

bool is_commerce_kind(BuildingKind k) { return row_of(k).family == Family::Commerce; }

bool is_commerce_job(Occupation o) { return o == Occupation::Baker || o == Occupation::Cook || o == Occupation::ShopAssistant; }

std::size_t commerce_index(BuildingKind k) {
    const auto it = std::ranges::find(kCommerceKinds, k);
    if (it == kCommerceKinds.end()) throw std::invalid_argument("commerce_index: not a commerce kind");
    return static_cast<std::size_t>(it - kCommerceKinds.begin());
}

Good service_good(BuildingKind k) {
    switch (k) {
        case BuildingKind::Bakery: return Good::Bread;
        case BuildingKind::Restaurant: return Good::Meal;
        case BuildingKind::Shop: return Good::Clothes;
        default: return Good::Count;
    }
}

bool sells(BuildingKind k, Good g) { return service_good(k) == g || (k == BuildingKind::Shop && g == Good::Household); }

namespace {

Vec2i home_pos(const WorldState& s, AgentId a) {
    const Building* h = s.world.building(s.pop.home[a]);
    return h ? h->pos : s.pop.pos[a];
}

struct Service {
    std::size_t establishment = 0;
    int distance = -1;  // -1: nobody sells the good within kServiceReach
    float load = 0.0f;
};

Service nearest_seller(const WorldState& s, Vec2i from, Good g) {
    const auto& m = s.modern;
    Service best;
    for (std::size_t i = 0; i < m.establishments.size(); ++i) {
        const Building* b = s.world.building(m.establishments[i].building);
        if (!m.establishments[i].open() || !b || !b->complete || !sells(b->kind, g)) continue;
        const int d = chebyshev(b->pos, from);
        if (d > kServiceReach || (best.distance >= 0 && d >= best.distance)) continue;
        const int serves = std::max<int>(1, row_of(b->kind).serves);
        int demand = 0;
        if (i < m.commerce.shelves.size()) {
            const Shelf& sh = m.commerce.shelves[i];
            demand = sh.served_yesterday + sh.missed_yesterday[static_cast<std::size_t>(g)];
        }
        best = {i, d, static_cast<float>(demand) / static_cast<float>(serves)};
    }
    return best;
}

struct Seller {
    std::size_t at = 0;
    int distance = -1;  // -1: nobody has the good on a shelf
};

// The nearest open business with the good on its shelf, from anywhere in the town; first index on ties.
Seller nearest_stocked(const WorldState& s, Vec2i from, Good g) {
    const auto& m = s.modern;
    const auto gi = static_cast<std::size_t>(g);
    Seller best;
    for (std::size_t i = 0; i < m.commerce.shelves.size() && i < m.establishments.size(); ++i) {
        const Shelf& sh = m.commerce.shelves[i];
        if (sh.stock[gi] == 0 || sh.price[gi] <= 0 || !m.establishments[i].open()) continue;
        const Building* b = s.world.building(m.establishments[i].building);
        if (!b || !b->complete || !sells(b->kind, g)) continue;
        const int d = chebyshev(b->pos, from);
        if (best.distance < 0 || d < best.distance) best = {i, d};
    }
    return best;
}

}  // namespace

Validation commerce_open_check(const WorldState& s, AgentId a, BuildingKind k) {
    if (!s.modern.active() || !s.cfg.modern.commerce || !is_commerce_kind(k)) return {false, "cannot build that"};
    if (Validation v = opener_check(s, a, k); !v.ok) return v;
    if (!commerce_spot(s, k, commerce_anchor(s, a))) return {false, std::format("no free lot beside a street near the market for a {}", to_string(k))};
    const Good g = service_good(k);
    const Service near = nearest_seller(s, home_pos(s, a), g);
    if (near.distance >= 0 && near.load <= 1.0f) {
        const Building* b = s.world.building(s.modern.establishments[near.establishment].building);
        return {false, std::format("{} is already sold at the {} at ({},{}) near your home, and it has room for more customers", good_name(g),
                                   to_string(b->kind), b->pos.x, b->pos.y)};
    }
    return {};
}

std::optional<Vec2i> commerce_spot(const WorldState& s, BuildingKind k, Vec2i from) {
    if (!s.modern.active() || !is_commerce_kind(k)) return std::nullopt;
    return housing_lot(s, from);
}

Vec2i commerce_anchor(const WorldState& s, AgentId a) {
    if (const Building* mk = s.world.building(district_of(s, a).market)) return mk->pos;
    return s.world.plaza();
}

void observe_commerce(const WorldState& s, AgentId a, ModernView& v) {
    if (!s.modern.active()) return;
    const Vec2i home = home_pos(s, a);
    for (std::size_t i = 0; i < kGoodCount; ++i) {
        const Service near = nearest_seller(s, home, static_cast<Good>(i));
        v.service_distance[i] = near.distance;
        v.service_load[i] = near.load;
        const Seller stocked = nearest_stocked(s, s.pop.pos[a], static_cast<Good>(i));
        v.seller_distance[i] = stocked.distance;
        v.price[i] = stocked.distance >= 0 ? s.modern.commerce.shelves[stocked.at].price[i] : 0;
    }
    if (a < s.modern.commerce.people.size()) {
        const PersonGoods& p = s.modern.commerce.people[a];
        v.bread = p.bread;
        v.clothes = p.clothes;
        v.household = p.household;
    }
    v.spare_money = s.modern.people[a].money - living_reserve(s, a);
}

Shelf& shelf_of(WorldState& s, std::size_t establishment) {
    if (establishment >= s.modern.establishments.size()) throw std::out_of_range("shelf_of: no such establishment");
    auto& v = s.modern.commerce.shelves;
    if (v.size() <= establishment) v.resize(s.modern.establishments.size());
    return v[establishment];
}

PersonGoods& goods_of(WorldState& s, AgentId a) {
    if (!s.modern.active() || a >= s.pop.size()) throw std::out_of_range("goods_of: no such person in a modern village");
    auto& v = s.modern.commerce.people;
    if (v.size() <= a) v.resize(s.pop.size());
    return v[a];
}

namespace {

// A kitchen's shift at full batch: inputs bought from outside (food, water) and at the market (wood).
struct Kitchen {
    int food, water, wood;
    Good out;
    int out_n;
};

const Kitchen* kitchen_of(BuildingKind k) {
    static constexpr Kitchen kBakery{20, 0, 2, Good::Bread, 30};
    static constexpr Kitchen kRestaurant{10, 5, 1, Good::Meal, 10};
    return k == BuildingKind::Bakery ? &kBakery : k == BuildingKind::Restaurant ? &kRestaurant : nullptr;
}

constexpr std::array<std::pair<Good, int>, 2> kShopOrder = {{{Good::Clothes, 6}, {Good::Household, 4}}};

int import_price(const WorldState& s, Good g) { return g == Good::Clothes ? s.cfg.modern.clothes_price : s.cfg.modern.household_price; }

std::int64_t import_bill(const WorldState& s, Resource r, int n) { return n > 0 ? std::llround(n * outside_cost(s, r)) : 0; }

// A smaller batch buys its inputs in proportion, rounded up.
int scaled(int full, int batch, int full_batch) { return (full * batch + full_batch - 1) / full_batch; }

int target_for(Good g, const Shelf& shelf) {
    const auto gi = static_cast<std::size_t>(g);
    if (gi >= kGoodCount) return 0;
    const int floor = g == Good::Bread || g == Good::Meal ? kFoodShelfFloor : kWaresShelfFloor;
    const int demand = shelf.sold_yesterday[gi] + shelf.missed_yesterday[gi];
    return std::min(0xFFFF, std::max(floor, 2 * demand));
}

std::int32_t priced(const WorldState& s, AgentId owner, double unit_cost) {
    const double ambition = owner < s.pop.size() ? s.pop.personality[owner].get(Trait::Ambition) : 0.0;
    const double margin = std::min(0.10 + 0.30 * ambition, s.cfg.modern.markup_pct / 100.0);
    return std::max(1, static_cast<int>(std::ceil(unit_cost * (1.0 + margin) - 1e-9)));
}

void pay_imports(WorldState& s, Establishment& e, std::int64_t bill) {
    e.cash -= bill;
    e.day_costs += bill;
    s.modern.ledger.outflow += bill;
    s.modern.counters.imports += bill;
}

// Buys nothing unless the till pays the whole batch and the wage; `made` is false when nothing was made.
std::string cook(WorldState& s, Establishment& e, Building& b, Shelf& shelf, std::int64_t wage, bool& made) {
    const Kitchen& k = *kitchen_of(b.kind);
    const auto g = static_cast<std::size_t>(k.out);
    const int batch = std::clamp(target_for(k.out, shelf) - static_cast<int>(shelf.stock[g]), 0, k.out_n);
    const int food = scaled(k.food, batch, k.out_n), water = scaled(k.water, batch, k.out_n), wood = scaled(k.wood, batch, k.out_n);
    std::uint16_t& stored = b.storage[idx(Resource::Wood)];
    const int missing_wood = std::max(0, wood - static_cast<int>(stored));
    made = false;
    if (missing_wood > 0 && (holder(s, Occupation::Shopkeeper) == kNoAgent || market_stock(s, Material::Wood) < missing_wood))
        return "no wood for the oven";
    const std::int64_t bill = import_bill(s, Resource::Food, food) + import_bill(s, Resource::Water, water);
    if (e.cash < static_cast<std::int64_t>(missing_wood) * material_price(s, Material::Wood) + bill + wage)
        return "the till could not pay for a batch and the wage";
    made = true;
    if (missing_wood > 0) {
        const std::int64_t before = e.cash;
        stored = static_cast<std::uint16_t>(stored + buy_material(s, Material::Wood, missing_wood, e.cash));
        e.day_costs += before - e.cash;
    }
    pay_imports(s, e, bill);
    for (auto [r, n] : {std::pair{Resource::Food, food}, std::pair{Resource::Water, water}}) {
        s.ledger.imported[idx(r)] += n;
        s.ledger.consumed[idx(r)] += n;
    }
    stored = static_cast<std::uint16_t>(stored - wood);
    s.ledger.transformed[idx(Resource::Wood)] += wood;
    shelf.stock[g] = static_cast<std::uint16_t>(shelf.stock[g] + batch);
    s.modern.commerce.ledger.made[g] += batch;
    // Priced on a full batch, so a small top-up does not carry a whole wage per unit.
    const std::int64_t full_inputs = import_bill(s, Resource::Food, k.food) + import_bill(s, Resource::Water, k.water) +
                                     static_cast<std::int64_t>(k.wood) * material_price(s, Material::Wood);
    shelf.price[g] = priced(s, e.owner, static_cast<double>(full_inputs + wage) / k.out_n);
    return k.out == Good::Bread ? std::format("baked {} bread", batch) : std::format("cooked {} meals", batch);
}

std::int64_t order_bill(const WorldState& s, const std::array<int, kShopOrder.size()>& units) {
    std::int64_t bill = 0;
    for (std::size_t i = 0; i < kShopOrder.size(); ++i) bill += static_cast<std::int64_t>(units[i]) * import_price(s, kShopOrder[i].first);
    return bill;
}

// The whole order when `budget` pays it; otherwise the largest it pays in the shift's clothes-to-household proportion (each
// share rounded down, a share beyond what is wanted going to the other good); failing that, a single unit.
std::array<int, kShopOrder.size()> affordable_order(const WorldState& s, const std::array<int, kShopOrder.size()>& want, std::int64_t budget) {
    if (want[0] + want[1] > 0 && order_bill(s, want) <= budget) return want;
    constexpr int weight = kShopOrder[0].second + kShopOrder[1].second;
    for (int n = want[0] + want[1] - 1; n >= 1; --n) {
        const int share0 = n * kShopOrder[0].second / weight, share1 = n * kShopOrder[1].second / weight;
        const std::array<int, kShopOrder.size()> order = {std::min(want[0], share0 + std::max(0, share1 - want[1])),
                                                          std::min(want[1], share1 + std::max(0, share0 - want[0]))};
        if (order[0] + order[1] > 0 && order_bill(s, order) <= budget) return order;
    }
    for (std::size_t i = 0; i < kShopOrder.size(); ++i)
        if (want[i] > 0 && import_price(s, kShopOrder[i].first) <= budget) {
            std::array<int, kShopOrder.size()> one{};
            one[i] = 1;
            return one;
        }
    return {};
}

std::string stock_the_shop(WorldState& s, Establishment& e, Shelf& shelf, std::int64_t wage, bool& made) {
    std::array<int, kShopOrder.size()> want{};
    int full_order = 0;
    for (std::size_t i = 0; i < kShopOrder.size(); ++i) {
        const auto [g, n] = kShopOrder[i];
        want[i] = std::max(0, target_for(g, shelf) - static_cast<int>(shelf.stock[static_cast<std::size_t>(g)]));
        full_order += n;
    }
    const auto order = affordable_order(s, want, e.cash - wage);
    made = order[0] + order[1] > 0;
    if (!made) return "the till could not pay for the goods";
    pay_imports(s, e, order_bill(s, order));
    for (std::size_t i = 0; i < kShopOrder.size(); ++i) {
        if (order[i] == 0) continue;
        const Good g = kShopOrder[i].first;
        const auto gi = static_cast<std::size_t>(g);
        shelf.stock[gi] = static_cast<std::uint16_t>(shelf.stock[gi] + order[i]);
        s.modern.commerce.ledger.imported[gi] += order[i];
        shelf.price[gi] = priced(s, e.owner, import_price(s, g) + static_cast<double>(wage) / full_order);
    }
    return std::format("stocked {} clothes and {} household goods", order[0], order[1]);
}

bool below_target(BuildingKind k, const Shelf& shelf) {
    for (std::size_t g = 0; g < kGoodCount; ++g)
        if (sells(k, static_cast<Good>(g)) && shelf.stock[g] < target_for(static_cast<Good>(g), shelf)) return true;
    return false;
}

}  // namespace

int shelf_target(const WorldState& s, std::size_t establishment, Good g) {
    const auto& m = s.modern;
    if (establishment >= m.establishments.size()) return 0;
    const Building* b = s.world.building(m.establishments[establishment].building);
    if (!b || !sells(b->kind, g)) return 0;
    const auto& shelves = m.commerce.shelves;
    return target_for(g, establishment < shelves.size() ? shelves[establishment] : Shelf{});
}

std::int32_t shelf_price(const WorldState& s, std::size_t establishment, Good g) {
    const auto& shelves = s.modern.commerce.shelves;
    return establishment < shelves.size() ? shelves[establishment].price[static_cast<std::size_t>(g)] : 0;
}

std::int64_t commerce_input_cost(const WorldState& s, const Building& b) {
    if (const Kitchen* k = kitchen_of(b.kind))
        return import_bill(s, Resource::Food, k->food) + import_bill(s, Resource::Water, k->water) +
               static_cast<std::int64_t>(std::max(0, k->wood - b.storage[idx(Resource::Wood)])) * material_price(s, Material::Wood);
    if (b.kind != BuildingKind::Shop) return 0;
    std::int64_t bill = 0;
    for (const auto [g, n] : kShopOrder) bill += static_cast<std::int64_t>(n) * import_price(s, g);
    return bill;
}

std::string commerce_shift(WorldState& s, AgentId worker, bool* worked) {
    if (worked) *worked = true;
    auto& m = s.modern;
    auto& c = m.people[worker];
    Establishment* e = establishment_at(s, c.workplace);
    Building* b = e ? s.world.building(e->building) : nullptr;
    if (!e || !e->open() || !b || !is_commerce_kind(b->kind) || !is_commerce_job(c.job)) {
        release_worker(s, worker, "left: workplace closed");
        return "the workplace was closed";
    }
    const auto at = static_cast<std::size_t>(e - m.establishments.data());
    const std::int64_t wage = regulated_wage(s, production_wage(c.job, c.education));
    Shelf& shelf = shelf_of(s, at);
    const std::string_view what = occupation_name(c.job);
    if (!below_target(b->kind, shelf)) {
        if (worked) *worked = false;
        return std::format("{}: nothing to make, the shelf is stocked", what);
    }
    bool made = true;
    const std::string outcome = b->kind == BuildingKind::Shop ? stock_the_shop(s, *e, shelf, wage, made) : cook(s, *e, *b, shelf, wage, made);
    if (!made) {
        if (worked) *worked = false;
        return std::format("{}: {}", what, outcome);
    }
    if (e->cash < wage) {
        ++m.counters.shifts_unpaid;
        s.pop.emotions[worker].anger = std::min(1.0f, s.pop.emotions[worker].anger + 0.2f);
        release_worker(s, worker, "left: unpaid");
        return std::format("{}: {}; the till could not pay the wage", what, outcome);
    }
    e->cash -= wage;
    e->day_costs += wage;
    pay_taxed_wage(s, worker, wage);
    return std::format("{}: {}; paid R${}", what, outcome, wage);
}

void write_off_shelf(WorldState& s, std::size_t establishment) {
    auto& c = s.modern.commerce;
    if (establishment >= c.shelves.size()) return;
    Shelf& shelf = c.shelves[establishment];
    for (std::size_t g = 0; g < kGoodCount; ++g) {
        c.ledger.written_off[g] += shelf.stock[g];
        shelf.stock[g] = 0;
    }
}

void write_off_carried(WorldState& s, AgentId a) {
    auto& c = s.modern.commerce;
    if (a >= c.people.size() || c.people[a].bread == 0) return;
    c.ledger.written_off[static_cast<std::size_t>(Good::Bread)] += c.people[a].bread;
    c.people[a].bread = 0;
}

Validation commerce_buy_check(const WorldState& s, AgentId buyer, Good g) {
    if (!s.modern.active() || !s.cfg.modern.commerce || g >= Good::Count) return {false, "nothing like that is sold here"};
    const Seller near = nearest_stocked(s, s.pop.pos[buyer], g);
    if (near.distance < 0) return {false, std::format("nobody has {} for sale now", good_name(g))};
    if (g == Good::Bread && bread_carried(s, buyer) >= kBreadCarry) return {false, std::format("already carrying {} bread", kBreadCarry)};
    const int price = s.modern.commerce.shelves[near.at].price[static_cast<std::size_t>(g)];
    if (family_payer(s, buyer, price) == kNoAgent) return {false, std::format("not enough money ({} costs R${})", good_name(g), price)};
    return {};
}

bool commerce_sold_out(const WorldState& s, Good g) { return g >= Good::Count || nearest_stocked(s, Vec2i{}, g).distance < 0; }

void commerce_missed(WorldState& s, AgentId buyer, Good g) {
    if (!s.modern.active() || !s.cfg.modern.commerce || g >= Good::Count) return;
    const Building* here = s.world.building_at(s.pop.pos[buyer]);
    Establishment* e = here ? establishment_at(s, here->id) : nullptr;
    if (!e || !e->open() || !sells(here->kind, g)) return;
    Shelf& shelf = shelf_of(s, static_cast<std::size_t>(e - s.modern.establishments.data()));
    const auto gi = static_cast<std::size_t>(g);
    if (shelf.stock[gi] == 0) shelf.missed_today[gi] = static_cast<std::uint16_t>(std::min(0xFFFF, shelf.missed_today[gi] + 1));
}

void commerce_buy(WorldState& s, AgentId a, Good g, int amount) {
    auto& m = s.modern;
    const auto gi = static_cast<std::size_t>(g);
    const Building* here = s.world.building_at(s.pop.pos[a]);
    Establishment* e = here ? establishment_at(s, here->id) : nullptr;
    if (!e || !e->open() || !sells(here->kind, g)) {
        action_failed(s, a, std::format("nobody here sells {}", good_name(g)));
        return;
    }
    Shelf& shelf = shelf_of(s, static_cast<std::size_t>(e - m.establishments.data()));
    const int price = shelf.price[gi];
    if (shelf.stock[gi] == 0 || price <= 0) {
        commerce_missed(s, a, g);
        action_failed(s, a, std::format("the {} has run out of {}", to_string(here->kind), good_name(g)));
        return;
    }
    PersonGoods& mine = goods_of(s, a);
    if (g == Good::Bread && mine.bread >= kBreadCarry) {
        action_failed(s, a, std::format("already carrying {} bread", kBreadCarry));
        return;
    }
    int n = std::min<int>(g == Good::Bread ? std::clamp(amount, 1, kBreadCarry - mine.bread) : 1, shelf.stock[gi]);
    AgentId payer = kNoAgent;
    for (; n >= 1; --n)
        if ((payer = family_payer(s, a, static_cast<std::int64_t>(price) * n)) != kNoAgent) break;
    if (payer == kNoAgent) {
        action_failed(s, a, std::format("not enough money ({} costs R${})", good_name(g), price));
        return;
    }
    const std::int64_t cost = static_cast<std::int64_t>(price) * n;
    m.people[payer].money -= cost;
    e->cash += cost;
    e->day_revenue += cost;
    m.day_output += cost;
    shelf.stock[gi] = static_cast<std::uint16_t>(shelf.stock[gi] - n);
    shelf.served_today = static_cast<std::uint16_t>(std::min(0xFFFF, shelf.served_today + 1));
    shelf.sold += static_cast<std::uint32_t>(n);
    shelf.sold_today[gi] = static_cast<std::uint16_t>(std::min(0xFFFF, shelf.sold_today[gi] + n));
    m.commerce.ledger.sold[gi] += n;
    auto& needs = s.pop.needs[a];
    RewardVector r;
    std::string what;
    switch (g) {
        case Good::Bread:
            mine.bread = static_cast<std::uint16_t>(mine.bread + n);
            r.with(Drive::Survival, 0.3f).with(Drive::Wealth, -0.05f * static_cast<float>(n));
            what = std::format("bought {} bread for R${}", n, cost);
            break;
        case Good::Meal: {
            const float hunger = needs.hunger, thirst = needs.thirst;
            needs.hunger = std::max(0.0f, hunger - kMealHunger);
            needs.thirst = std::max(0.0f, thirst - kMealThirst);
            ++m.commerce.ledger.consumed[gi];
            r.with(Drive::Survival, (hunger - needs.hunger + thirst - needs.thirst) / kMealHunger).with(Drive::Comfort, 0.1f);
            what = std::format("ate a meal at the restaurant for R${}", cost);
            break;
        }
        default: {
            std::uint8_t& condition = g == Good::Clothes ? mine.clothes : mine.household;
            const float worn = static_cast<float>(100 - condition) / 100.0f;
            condition = 100;
            ++m.commerce.ledger.consumed[gi];
            r.with(Drive::Comfort, 0.2f + 0.4f * worn).with(Drive::Wealth, -0.05f);
            what = std::format("bought {} for R${}", g == Good::Clothes ? "new clothes" : "household goods", cost);
            break;
        }
    }
    action_succeeded(s, a, r, std::move(what));
}

std::optional<Vec2i> commerce_seller(const WorldState& s, AgentId buyer, Good g) {
    const Seller near = nearest_stocked(s, s.pop.pos[buyer], g);
    if (near.distance < 0) return std::nullopt;
    return s.world.building(s.modern.establishments[near.at].building)->pos;
}

int bread_carried(const WorldState& s, AgentId a) {
    const auto& p = s.modern.commerce.people;
    return s.modern.active() && a < p.size() ? p[a].bread : 0;
}

bool eat_bread(WorldState& s, AgentId a) {
    if (bread_carried(s, a) == 0) return false;
    auto& c = s.modern.commerce;
    --c.people[a].bread;
    ++c.ledger.consumed[static_cast<std::size_t>(Good::Bread)];
    return true;
}

void commerce_daily(WorldState& s) {
    auto& c = s.modern.commerce;
    if (!s.modern.active() || !s.cfg.modern.commerce) return;
    if (c.people.size() < s.pop.size()) c.people.resize(s.pop.size());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a]) continue;
        PersonGoods& p = c.people[a];
        p.clothes = static_cast<std::uint8_t>(std::max(0, p.clothes - kClothesWearPerDay));
        p.household = static_cast<std::uint8_t>(std::max(0, p.household - kHouseholdWearPerDay));
    }
    for (Shelf& sh : c.shelves) {
        sh.served_yesterday = sh.served_today;
        sh.served_today = 0;
        sh.sold_yesterday = sh.sold_today;
        sh.sold_today = {};
        sh.missed_yesterday = sh.missed_today;
        sh.missed_today = {};
    }
}

std::optional<Good> parse_good(std::string_view name) {
    for (std::size_t i = 0; i < kGoodCount; ++i)
        if (kGoodNames[i] == name) return static_cast<Good>(i);
    return std::nullopt;
}

std::int64_t goods_on_shelf(const WorldState& s, std::size_t establishment) {
    const auto& shelves = s.modern.commerce.shelves;
    if (establishment >= shelves.size()) return 0;
    std::int64_t n = 0;
    for (auto v : shelves[establishment].stock) n += v;
    return n;
}

std::int64_t goods_on_shelves(const WorldState& s, Good g) {
    std::int64_t n = 0;
    for (const Shelf& sh : s.modern.commerce.shelves) n += sh.stock[static_cast<std::size_t>(g)];
    return n;
}

std::int64_t goods_carried(const WorldState& s, Good g) {
    if (g != Good::Bread) return 0;
    std::int64_t n = 0;
    for (const PersonGoods& p : s.modern.commerce.people) n += p.bread;
    return n;
}

bool modern_goods_ok(const WorldState& s) {
    if (!s.modern.active()) return true;
    const GoodsLedger& l = s.modern.commerce.ledger;
    for (std::size_t i = 0; i < kGoodCount; ++i) {
        const auto g = static_cast<Good>(i);
        if (l.made[i] + l.imported[i] != l.consumed[i] + l.written_off[i] + goods_on_shelves(s, g) + goods_carried(s, g)) return false;
    }
    return true;
}

std::uint64_t commerce_hash(std::uint64_t h, const CommerceState& c) {
    if (c.empty()) return h;
    auto add = [&](std::uint64_t v) {
        h ^= v;
        h *= 0x100000001B3ull;
    };
    add(c.shelves.size());
    for (const Shelf& sh : c.shelves) {
        for (auto v : sh.stock) add(v);
        for (auto v : sh.price) add(static_cast<std::uint64_t>(v));
        add(sh.served_today);
        add(sh.served_yesterday);
        add(sh.sold);
        for (auto v : sh.sold_today) add(v);
        for (auto v : sh.sold_yesterday) add(v);
        for (auto v : sh.missed_today) add(v);
        for (auto v : sh.missed_yesterday) add(v);
    }
    add(c.people.size());
    for (const PersonGoods& p : c.people) {
        add(p.bread);
        add(p.clothes);
        add(p.household);
    }
    for (const auto* a : {&c.ledger.made, &c.ledger.imported, &c.ledger.sold, &c.ledger.consumed, &c.ledger.written_off})
        for (auto v : *a) add(static_cast<std::uint64_t>(v));
    for (auto v : c.opened) add(v);
    for (auto v : c.closed) add(v);
    return h;
}

nlohmann::json commerce_json(const WorldState& s) {
    const auto& m = s.modern;
    const auto& c = m.commerce;
    nlohmann::json kinds = nlohmann::json::object();
    for (std::size_t k = 0; k < kCommerceKinds.size(); ++k) {
        int open = 0;
        for (const auto& e : m.establishments) {
            const Building* b = s.world.building(e.building);
            open += e.open() && b && b->kind == kCommerceKinds[k];
        }
        kinds[to_string(kCommerceKinds[k])] = {{"open", open}, {"opened", c.opened[k]}, {"closed", c.closed[k]}};
    }
    nlohmann::json goods = nlohmann::json::object();
    for (std::size_t i = 0; i < kGoodCount; ++i) {
        const auto g = static_cast<Good>(i);
        goods[std::string(good_name(g))] = {{"made", c.ledger.made[i]},           {"imported", c.ledger.imported[i]},
                                            {"sold", c.ledger.sold[i]},           {"consumed", c.ledger.consumed[i]},
                                            {"written_off", c.ledger.written_off[i]}, {"on_shelves", goods_on_shelves(s, g)},
                                            {"carried", goods_carried(s, g)}};
    }
    nlohmann::json businesses = nlohmann::json::array();
    for (std::size_t i = 0; i < m.establishments.size(); ++i) {
        const Establishment& e = m.establishments[i];
        const Building* b = s.world.building(e.building);
        if (!b || !is_commerce_kind(b->kind) || e.opened_day < 0) continue;
        int workers = 0;
        for (AgentId a = 0; a < s.pop.size(); ++a) workers += s.pop.alive[a] && m.people[a].workplace == e.building;
        nlohmann::json stock = nlohmann::json::object(), price = nlohmann::json::object(), target = nlohmann::json::object(),
                       missed = nlohmann::json::object();
        for (std::size_t g = 0; g < kGoodCount; ++g) {
            if (!sells(b->kind, static_cast<Good>(g))) continue;
            const std::string name(good_name(static_cast<Good>(g)));
            stock[name] = i < c.shelves.size() ? c.shelves[i].stock[g] : 0;
            price[name] = shelf_price(s, i, static_cast<Good>(g));
            target[name] = shelf_target(s, i, static_cast<Good>(g));
            missed[name] = i < c.shelves.size() ? c.shelves[i].missed_yesterday[g] : 0;
        }
        const bool shelved = i < c.shelves.size();
        const bool owned = e.owner != kNoAgent && e.owner < s.pop.size();
        const int days_open = (e.live() ? s.world.clock.day() : e.closed_day) - e.opened_day;
        businesses.push_back({{"kind", to_string(b->kind)}, {"building", e.building}, {"opened_day", e.opened_day}, {"closed_day", e.closed_day},
                              {"days_open", days_open}, {"owner", owned ? static_cast<int>(e.owner) : -1},
                              {"ambition", owned ? s.pop.personality[e.owner].get(Trait::Ambition) : 0.0},
                              {"extraversion", owned ? s.pop.personality[e.owner].get(Trait::Extraversion) : 0.0},
                              {"cash", e.cash}, {"losing_days", e.losing_days}, {"workers", workers}, {"stock", std::move(stock)},
                              {"price", std::move(price)}, {"target", std::move(target)}, {"missed_yesterday", std::move(missed)}, {"sold", shelved ? c.shelves[i].sold : 0u},
                              {"served_yesterday", shelved ? c.shelves[i].served_yesterday : 0}});
    }
    int adults = 0;
    double ambition = 0.0, extraversion = 0.0;
    std::vector<double> money;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult) continue;
        ++adults;
        ambition += s.pop.personality[a].get(Trait::Ambition);
        extraversion += s.pop.personality[a].get(Trait::Extraversion);
        money.push_back(static_cast<double>(std::max<std::int64_t>(0, m.people[a].money)));
    }
    std::ranges::sort(money, std::greater<>());
    const auto top = std::max<std::size_t>(1, (money.size() + 9) / 10);
    double top_sum = 0.0, all_sum = 0.0;
    for (std::size_t i = 0; i < money.size(); ++i) {
        all_sum += money[i];
        if (i < top) top_sum += money[i];
    }
    const double n = std::max(1, adults);
    return {{"on", s.cfg.modern.commerce}, {"goods_ok", modern_goods_ok(s)}, {"kinds", std::move(kinds)}, {"goods", std::move(goods)},
            {"adults", {{"count", adults}, {"ambition_mean", ambition / n}, {"extraversion_mean", extraversion / n}}},
            {"top10_share", all_sum > 0.0 ? top_sum / all_sum : 0.0}, {"businesses", std::move(businesses)}};
}

}  // namespace ase
