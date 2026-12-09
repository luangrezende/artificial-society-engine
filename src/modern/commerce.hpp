#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/types.hpp"
#include "modern/vocab.hpp"

namespace ase {

struct WorldState;
struct Validation;
struct ModernView;
struct Building;

enum class Good : std::uint8_t { Bread, Meal, Clothes, Household, Count };
inline constexpr std::size_t kGoodCount = static_cast<std::size_t>(Good::Count);
inline constexpr std::array<std::string_view, kGoodCount> kGoodNames = {"bread", "meal", "clothes", "household"};
inline std::string_view good_name(Good g) {
    const auto i = static_cast<std::size_t>(g);
    return i < kGoodCount ? kGoodNames[i] : "?";
}

// A Buy decision names a good through its item byte, above the device items.
inline constexpr std::uint8_t kGoodItemBase = 16;
inline constexpr std::uint8_t good_item(Good g) { return static_cast<std::uint8_t>(kGoodItemBase + static_cast<std::uint8_t>(g)); }
inline constexpr std::optional<Good> good_of_item(std::uint8_t item) {
    if (item < kGoodItemBase || item >= kGoodItemBase + kGoodCount) return std::nullopt;
    return static_cast<Good>(item - kGoodItemBase);
}

struct Shelf {
    std::array<std::uint16_t, kGoodCount> stock{};
    std::array<std::int32_t, kGoodCount> price{};
    std::uint16_t served_today = 0, served_yesterday = 0;
    std::uint32_t sold = 0;
    std::array<std::uint16_t, kGoodCount> sold_today{}, sold_yesterday{};  // units, per good
    std::array<std::uint16_t, kGoodCount> missed_today{}, missed_yesterday{};  // buyers who found the good's shelf empty
};
static_assert(sizeof(Shelf) == 64, "Shelf is saved byte for byte; keep it free of padding");

// Bread is carried and counted; clothes and household goods are a condition (100 = new) that wears down.
struct PersonGoods {
    std::uint16_t bread = 0;
    std::uint8_t clothes = 100, household = 100;
};
static_assert(sizeof(PersonGoods) == 4, "PersonGoods is saved byte for byte; keep it free of padding");

// Per good: made + imported = consumed + written_off + on shelves + carried.
struct GoodsLedger {
    std::array<std::int64_t, kGoodCount> made{}, imported{}, sold{}, consumed{}, written_off{};  // sold: a counter, not in the balance
};
static_assert(sizeof(GoodsLedger) == 5 * kGoodCount * sizeof(std::int64_t));

inline constexpr std::array<BuildingKind, 3> kCommerceKinds = {BuildingKind::Bakery, BuildingKind::Restaurant, BuildingKind::Shop};
// A seller this close to someone's home serves them.
inline constexpr int kServiceReach = 25;
// The least a shelf is stocked to before anything has sold: bread and meals, then clothes and household goods.
inline constexpr int kFoodShelfFloor = 6, kWaresShelfFloor = 4;
// Condition points lost per day; one new unit restores 100.
inline constexpr int kClothesWearPerDay = 50, kHouseholdWearPerDay = 34;
// Bread a person carries at most; a purchase buys up to the difference.
inline constexpr int kBreadCarry = 3;
inline constexpr float kMealHunger = 60.0f, kMealThirst = 40.0f;

struct CommerceState {
    std::vector<Shelf> shelves;  // parallel to ModernSystem::establishments, grown on demand
    std::vector<PersonGoods> people;  // by AgentId, grown on demand
    GoodsLedger ledger;
    std::array<std::uint32_t, kCommerceKinds.size()> opened{}, closed{};  // in kCommerceKinds order
    bool empty() const;
};

bool is_commerce_kind(BuildingKind k);
bool is_commerce_job(Occupation o);
std::size_t commerce_index(BuildingKind k);  // into kCommerceKinds
// The good whose service decides whether a kind is needed; a shop sells household goods beside its clothes.
Good service_good(BuildingKind k);
bool sells(BuildingKind k, Good g);
// Whether `a` may start a commerce site of kind `k`: the production rules (adult, bill and living reserve, one project,
// nobody else building the kind, a lot) and the service missing or overloaded where `a` lives.
Validation commerce_open_check(const WorldState& s, AgentId a, BuildingKind k);
// The free lot beside a road nearest `from` (the opener's district market) within kLotReach; ties smaller y, then x.
std::optional<Vec2i> commerce_spot(const WorldState& s, BuildingKind k, Vec2i from);
// Where a commerce site of `a` would stand.
Vec2i commerce_anchor(const WorldState& s, AgentId a);
// Fills service_distance and service_load from `a`'s home.
void observe_commerce(const WorldState& s, AgentId a, ModernView& v);
Shelf& shelf_of(WorldState& s, std::size_t establishment);
PersonGoods& goods_of(WorldState& s, AgentId a);
// Twice yesterday's demand for the good at the business (units sold plus buyers who found it gone), never below the
// floor; 0 for a good it does not sell.
int shelf_target(const WorldState& s, std::size_t establishment, Good g);
// The price set by the last shift that made or imported the good; 0 before any.
std::int32_t shelf_price(const WorldState& s, std::size_t establishment, Good g);
// What one full shift of the business buys before it sells anything, at today's prices.
std::int64_t commerce_input_cost(const WorldState& s, const Building& b);
// One shift: buy the inputs from the till, make or import up to the shelf target, price it, pay the wage. With every shelf at
// its target, or a business whose till cannot pay a batch (or one unit, for the shop) and the wage, nothing is bought or paid and `worked` is set
// false. Returns the outcome.
std::string commerce_shift(WorldState& s, AgentId worker, bool* worked = nullptr);
// A closing business's shelf is written off through the goods ledger.
void write_off_shelf(WorldState& s, std::size_t establishment);
// Bread carried by someone who dies or leaves the village.
void write_off_carried(WorldState& s, AgentId a);
// Whether `buyer` can buy one unit of `g` at the nearest open seller with it on the shelf; the payer is the family's.
Validation commerce_buy_check(const WorldState& s, AgentId buyer, Good g);
// Completes a Buy of `g` at the business where `buyer` stands: bread is carried, a meal eaten there, clothes and
// household goods restore their condition. Refused with a reason, and nothing charged, when it cannot be done.
void commerce_buy(WorldState& s, AgentId buyer, Good g, int amount);
// A buyer standing at an open seller of `g` whose shelf of it is empty counts as demand it missed today.
void commerce_missed(WorldState& s, AgentId buyer, Good g);
// No open seller has `g` on its shelf.
bool commerce_sold_out(const WorldState& s, Good g);
// Where a Buy of `g` by `buyer` goes: the nearest open seller with it on the shelf.
std::optional<Vec2i> commerce_seller(const WorldState& s, AgentId buyer, Good g);
int bread_carried(const WorldState& s, AgentId a);
// Eats one carried bread; false when there is none.
bool eat_bread(WorldState& s, AgentId a);
// Wear of clothes and household goods, and each shelf's customers counted for yesterday.
void commerce_daily(WorldState& s);
std::optional<Good> parse_good(std::string_view name);
std::int64_t goods_on_shelf(const WorldState& s, std::size_t establishment);
std::int64_t goods_on_shelves(const WorldState& s, Good g);
std::int64_t goods_carried(const WorldState& s, Good g);
// The goods ledger balances for every good; true when the modern village is off.
bool modern_goods_ok(const WorldState& s);
// An empty state leaves `h` as it is, so worlds without commerce keep their hash.
std::uint64_t commerce_hash(std::uint64_t h, const CommerceState& c);
nlohmann::json commerce_json(const WorldState& s);

}  // namespace ase
