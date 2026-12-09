#include "modern/materials.hpp"

#include <algorithm>
#include <cmath>

#include "actions/actions.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

std::uint64_t fold(std::uint64_t h, std::uint64_t v) {
    h ^= v;
    return h * 0x100000001B3ull;
}

std::size_t traded_index(Material m) {
    if (static_cast<std::size_t>(m) >= kTradedMaterials) throw std::invalid_argument("material is not traded at the market");
    return static_cast<std::size_t>(m);
}

Resource stored_resource(Material m) { return m == Material::Wood ? Resource::Wood : Resource::Stone; }

int base_price(const ModernConfig& c, Material m) {
    switch (m) {
        case Material::Wood: return c.wood_price;
        case Material::Stone: return c.stone_price;
        default: return c.brick_price;
    }
}

int target_of(Material m) { return kMaterialTarget[traded_index(m)]; }

void add_site_brick(ModernSystem& m, BuildingId id, int n) {
    for (auto& [b, held] : m.site_brick)
        if (b == id) {
            held = static_cast<std::uint16_t>(held + n);
            return;
        }
    m.site_brick.emplace_back(id, static_cast<std::uint16_t>(n));
}

std::int64_t room(const WorldState& s, Material m) {
    const std::int64_t cap = 2 * target_of(m);
    return std::clamp<std::int64_t>(cap - market_stock(s, m), 0, 0xFFFF - market_stock(s, m));
}

void set_stock(WorldState& s, Material m, int stock) {
    if (m == Material::Brick) s.modern.market.brick_stock = static_cast<std::uint16_t>(stock);
    else if (Building* mk = market(s)) mk->storage[idx(stored_resource(m))] = static_cast<std::uint16_t>(stock);
}

// Stock-weighted average unit cost; sales leave it alone.
void add_stock(WorldState& s, Material m, int n, int unit_cost) {
    if (n <= 0) return;
    const std::int64_t stock = market_stock(s, m);
    auto& basis = s.modern.market.cost_basis[traded_index(m)];
    basis = static_cast<std::int32_t>((static_cast<std::int64_t>(basis) * stock + static_cast<std::int64_t>(unit_cost) * n) / (stock + n));
    set_stock(s, m, static_cast<int>(stock + n));
}

}  // namespace

bool brick_has_a_use() {
    return std::ranges::any_of(building_table(), [](const BuildingRow& r) { return r.cost.brick > 0; });
}

bool brick_has_a_use(const WorldState& s) {
    return s.modern.active() && std::ranges::any_of(building_table(), [&s](const BuildingRow& r) {
        return r.cost.brick > 0 && (r.family != Family::Commerce || s.cfg.modern.commerce) && (r.family != Family::Housing || home_kind_buildable(s, r.kind));
    });
}

std::int64_t shop_food_reserve(const WorldState& s) {
    if (s.modern.districts.empty()) return 0;
    const District& centre = s.modern.districts.front();
    return static_cast<std::int64_t>(centre.food_target) * wholesale(s, centre.food_price) +
           static_cast<std::int64_t>(centre.water_target) * wholesale(s, centre.water_price);
}

int market_stock(const WorldState& s, Material m) {
    if (traded_index(m) == static_cast<std::size_t>(Material::Brick)) return s.modern.market.brick_stock;
    const Building* mk = market(s);
    return mk ? mk->storage[idx(stored_resource(m))] : 0;
}

int material_price(const WorldState& s, Material m) { return std::max(1, s.modern.market.material_price[traded_index(m)]); }

int material_import_cost(const WorldState& s, Material m) {
    const int base = base_price(s.cfg.modern, m);
    return std::max(1, static_cast<int>((static_cast<std::int64_t>(base) * s.cfg.modern.material_import_pct + 99) / 100));
}

void update_material_prices(WorldState& s) {
    for (Material m : {Material::Wood, Material::Stone, Material::Brick}) {
        const float target = static_cast<float>(target_of(m));
        const float scarcity = (target - static_cast<float>(market_stock(s, m))) / target;
        const int by_scarcity = std::max(1, static_cast<int>(std::lround(static_cast<float>(base_price(s.cfg.modern, m)) * std::clamp(1.0f + 0.6f * scarcity, 0.8f, 1.6f))));
        const std::int64_t basis = s.modern.market.cost_basis[traded_index(m)];
        const std::int64_t by_cost = (basis * (100 + s.cfg.modern.material_markup_pct) + 99) / 100;
        s.modern.market.material_price[traded_index(m)] = static_cast<std::int32_t>(std::max<std::int64_t>(by_scarcity, by_cost));
    }
}

std::int64_t restock_materials(WorldState& s, AgentId shop, std::int64_t reserve) {
    auto& m = s.modern;
    std::int64_t& money = market_purse(s, shop);
    std::int64_t cost = 0;
    for (Material mat : {Material::Wood, Material::Stone, Material::Brick}) {
        if (!market(s) || (mat == Material::Brick && !brick_has_a_use(s))) continue;
        const int unit = material_import_cost(s, mat);
        const std::int64_t spendable = std::max<std::int64_t>(0, money - reserve);
        const int want = static_cast<int>(std::min<std::int64_t>({std::max(0, target_of(mat) - market_stock(s, mat)), room(s, mat), spendable / unit}));
        if (want <= 0) continue;
        add_stock(s, mat, want, unit);
        m.material_flow.imported[traded_index(mat)] += want;
        if (mat == Material::Brick) m.materials.brick_imported += want;
        else s.ledger.imported[idx(stored_resource(mat))] += want;
        money -= static_cast<std::int64_t>(want) * unit;
        cost += static_cast<std::int64_t>(want) * unit;
    }
    m.ledger.outflow += cost;
    m.counters.imports += cost;
    return cost;
}

int buy_material(WorldState& s, Material m, int n, std::int64_t& payer_money) {
    const AgentId shop = holder(s, Occupation::Shopkeeper);
    if (shop == kNoAgent || n <= 0) return 0;
    const int price = material_price(s, m);
    const int units = static_cast<int>(std::min<std::int64_t>({n, market_stock(s, m), payer_money / price}));
    if (units <= 0) return 0;
    const std::int64_t cost = static_cast<std::int64_t>(units) * price;
    set_stock(s, m, market_stock(s, m) - units);
    payer_money -= cost;
    market_purse(s, shop) += cost;
    if (!regime_on(s, Switch::PublicMarkets)) s.modern.people[shop].earned += cost;
    s.modern.market.day_sales += cost;
    s.modern.day_output += cost;
    return units;
}

int sell_material(WorldState& s, Material m, int n, std::int64_t& seller_money) {
    const AgentId shop = holder(s, Occupation::Shopkeeper);
    if (shop == kNoAgent || n <= 0 || (m != Material::Brick && !market(s))) return 0;
    const int unit = wholesale(s, material_price(s, m));
    const std::int64_t spendable = std::max<std::int64_t>(0, market_cash(s, shop) - shop_food_reserve(s));
    const int units = static_cast<int>(std::min<std::int64_t>({n, room(s, m), spendable / unit}));
    if (units <= 0) return 0;
    const std::int64_t pay = static_cast<std::int64_t>(units) * unit;
    add_stock(s, m, units, unit);
    s.modern.material_flow.local[traded_index(m)] += units;
    market_purse(s, shop) -= pay;
    seller_money += pay;
    return units;
}

namespace {

bool private_owner(const WorldState& s, const Building& site) {
    return site.owner != kNoAgent && site.owner < s.modern.people.size() && s.pop.alive[site.owner];
}

// A business site or a home belongs to a living owner; once that person is gone nobody pays for it.
bool unpayable(const WorldState& s, const Building& site) {
    const Family f = row_of(site.kind).family;
    return (f == Family::Production || f == Family::Commerce || f == Family::Housing) && !private_owner(s, site) &&
           !regime_social_block(s, site.id);
}

std::int64_t site_purse(const WorldState& s, const Building& site) {
    return private_owner(s, site) ? s.modern.people[site.owner].money : s.modern.town.treasury;
}

int brick_needed(const WorldState& s, const Building& site) {
    return std::max(0, row_of(site.kind).cost.brick - site_brick_delivered(s, site.id));
}

int needed(const WorldState& s, const Building& site, Material m) {
    return m == Material::Brick ? brick_needed(s, site) : still_needed(site, stored_resource(m));
}

bool site_progresses(const WorldState& s, const Building& site) {
    if (unpayable(s, site)) return false;
    if (site.labour < site_labour_allowed(s, site) && site_labour_payable(s, site)) return true;
    if (holder(s, Occupation::Shopkeeper) == kNoAgent) return false;
    for (Material m : {Material::Wood, Material::Stone, Material::Brick})
        if (needed(s, site, m) > 0 && market_stock(s, m) > 0 && site_purse(s, site) >= material_price(s, m)) return true;
    return false;
}

}  // namespace

bool site_fundable(const WorldState& s, const Building& site) {
    if (unpayable(s, site)) return false;
    const std::int64_t purse = site_purse(s, site);
    for (Material m : {Material::Wood, Material::Stone, Material::Brick})
        if (needed(s, site, m) > 0 && purse >= material_price(s, m)) return true;
    // The town's own site has free labour, so only the labour its delivered materials allow counts.
    if (regime_social_block(s, site.id)) return site.labour < site_labour_allowed(s, site);
    return site.labour < spec_of(site.kind).labour && site_labour_payable(s, site);
}

const Building* site_any_near(const WorldState& s, Vec2i p, int radius, bool progressing) {
    const Building* best = nullptr;
    int best_d = radius + 1;
    for (const auto& b : s.world.buildings()) {
        if (b.complete || (progressing && !site_progresses(s, b))) continue;
        const int d = chebyshev(b.pos, p);
        if (d < best_d) { best_d = d; best = &b; }
    }
    return best;
}

int supply_site(WorldState& s, Building& site) {
    if (unpayable(s, site)) return 0;
    std::int64_t& purse = private_owner(s, site) ? s.modern.people[site.owner].money : s.modern.town.treasury;
    int delivered = 0;
    for (Material m : {Material::Wood, Material::Stone, Material::Brick}) {
        const int need = needed(s, site, m);
        if (need <= 0) continue;
        const int n = buy_material(s, m, need, purse);
        if (m == Material::Brick) {
            if (n > 0) add_site_brick(s.modern, site.id, n);
        } else {
            const Resource r = stored_resource(m);
            site.delivered[idx(r)] = static_cast<std::uint16_t>(site.delivered[idx(r)] + n);
            s.ledger.transformed[idx(r)] += n;
        }
        delivered += n;
    }
    return delivered;
}

std::uint16_t site_brick_delivered(const WorldState& s, BuildingId id) {
    for (const auto& [b, n] : s.modern.site_brick)
        if (b == id) return n;
    return 0;
}

bool site_materials_in(const WorldState& s, const Building& site) {
    return still_needed(site, Resource::Wood) == 0 && still_needed(site, Resource::Stone) == 0 && brick_needed(s, site) == 0;
}

int site_labour_allowed(const WorldState& s, const Building& site) {
    const BuildingSpec spec = spec_of(site.kind);
    const int brick = row_of(site.kind).cost.brick;
    const int total = spec.wood + spec.stone + brick;
    if (total == 0) return spec.labour;
    const int in = site.delivered[idx(Resource::Wood)] + site.delivered[idx(Resource::Stone)] + site_brick_delivered(s, site.id);
    return spec.labour * in / total;
}

void site_built(WorldState& s, const Building& site) {
    auto& store = s.modern.site_brick;
    const auto it = std::ranges::find(store, site.id, &std::pair<BuildingId, std::uint16_t>::first);
    if (it != store.end()) store.erase(it);
    s.modern.materials.brick_used += row_of(site.kind).cost.brick;
}

std::int64_t modern_brick_total(const WorldState& s) {
    std::int64_t total = s.modern.market.brick_stock;
    for (const auto& [id, n] : s.modern.site_brick) total += n;
    for (const auto& c : s.modern.people) total += c.held[held_index(Material::Brick)];
    return total + establishment_stock_total(s, Material::Brick);
}

std::int64_t modern_clay_total(const WorldState& s) {
    std::int64_t total = 0;
    for (const auto& c : s.modern.people) total += c.held[held_index(Material::Clay)];
    return total + establishment_stock_total(s, Material::Clay);
}

bool modern_materials_ok(const WorldState& s) {
    if (!s.modern.active()) return true;
    const auto& l = s.modern.materials;
    return modern_brick_total(s) == l.brick_made + l.brick_imported - l.brick_used &&
           modern_clay_total(s) == l.clay_dug - l.clay_used;
}

std::uint64_t materials_hash(std::uint64_t h, const ModernSystem& m) {
    for (const auto& c : m.people)
        for (auto v : c.held) h = fold(h, v);
    h = fold(h, m.market.brick_stock);
    for (auto v : m.market.material_price) h = fold(h, static_cast<std::uint64_t>(v));
    for (auto v : m.market.cost_basis) h = fold(h, static_cast<std::uint64_t>(v));
    const auto& l = m.materials;
    for (auto v : {l.clay_dug, l.clay_used, l.brick_made, l.brick_imported, l.brick_used}) h = fold(h, static_cast<std::uint64_t>(v));
    return h;
}

}  // namespace ase
