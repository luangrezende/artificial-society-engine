#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

#include "core/types.hpp"
#include "world/buildings.hpp"

namespace ase {

struct Building;
struct WorldState;
struct ModernSystem;

// Brick and clay only; wood and stone stay in the ResourceLedger.
struct MaterialLedger {
    std::int64_t clay_dug = 0, clay_used = 0, brick_made = 0, brick_imported = 0, brick_used = 0;
};

// Index into Citizen::held for a material that exists only in the modern village.
constexpr std::size_t held_index(Material m) {
    if (m == Material::Brick) return 0;
    if (m == Material::Clay) return 1;
    throw std::invalid_argument("held_index: only brick and clay are held by people");
}

// Market stock per material at which the usual price applies; the market never holds more than twice this.
inline constexpr std::array<int, kTradedMaterials> kMaterialTarget = {60, 40, 200};  // wood, stone, brick

// True once some building row is built with brick; until then nobody imports brick or opens a brickworks.
bool brick_has_a_use();
// The same, counting only rows the modern village may build now (with modern.housing false the block is not one).
bool brick_has_a_use(const WorldState& s);
// Money the town centre's shopkeeper keeps for restocking food and water; material trade never dips below it.
std::int64_t shop_food_reserve(const WorldState& s);

int market_stock(const WorldState& s, Material m);
int material_price(const WorldState& s, Material m);
int material_import_cost(const WorldState& s, Material m);
void update_material_prices(WorldState& s);
// Imports toward the target with the shopkeeper's money above `reserve`; returns what it cost.
std::int64_t restock_materials(WorldState& s, AgentId shop, std::int64_t reserve = 0);
// The buyer pays retail to the shopkeeper and units leave the market stock; the caller places them. Returns units bought.
int buy_material(WorldState& s, Material m, int n, std::int64_t& payer_money);
// A producer sells at wholesale and the shopkeeper pays from money above shop_food_reserve; clamped to the room in
// stock. Returns units sold.
int sell_material(WorldState& s, Material m, int n, std::int64_t& seller_money);

// The nearest unfinished site of any kind within `radius` (Chebyshev), or null.
// With `progressing`, skips a site that cannot advance: its labour is capped by the materials delivered and its payer
// cannot afford a unit of what it lacks.
const Building* site_any_near(const WorldState& s, Vec2i p, int radius, bool progressing = false);
// Whoever pays for the site is still there and holds the price of one more unit of what it lacks.
bool site_fundable(const WorldState& s, const Building& site);
// Buys what the site still needs (wood, stone) from the market and builds it in. Payer: the site's living owner, else
// the town treasury, which never pays for a production site or a home. Returns units delivered.
int supply_site(WorldState& s, Building& site);
// Brick delivered to an unfinished site; it lives here because Building carries only wood and stone.
std::uint16_t site_brick_delivered(const WorldState& s, BuildingId id);
// Wood, stone and brick all delivered.
bool site_materials_in(const WorldState& s, const Building& site);
// Labour a site may have done so far: its share of the work follows the share of materials delivered.
int site_labour_allowed(const WorldState& s, const Building& site);
// A finished site consumes the brick it holds.
void site_built(WorldState& s, const Building& site);

std::int64_t modern_brick_total(const WorldState& s);
std::int64_t modern_clay_total(const WorldState& s);
// Totals equal the ledger; true when the modern village is off.
bool modern_materials_ok(const WorldState& s);
std::uint64_t materials_hash(std::uint64_t h, const ModernSystem& m);

}  // namespace ase
