#include "modern/establishments.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "actions/actions.hpp"
#include "modern/economy.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

bool is_production_kind(BuildingKind k) {
    const BuildingRow& row = row_of(k);
    return row.family == Family::Production && row.recipe.out != Material::Count && row.jobs.count > 0;
}

Resource stored_resource(Material m) { return m == Material::Wood ? Resource::Wood : Resource::Stone; }

std::uint16_t& stock_ref(WorldState& s, Establishment& e, Material m) {
    if (m == Material::Wood || m == Material::Stone) return s.world.building(e.building)->storage[idx(stored_resource(m))];
    return e.stock[static_cast<std::size_t>(m)];
}

int workers_at(const WorldState& s, BuildingId at, Occupation job) {
    auto key = [](BuildingId b, Occupation j) { return static_cast<std::uint64_t>(b) << 8 | static_cast<std::uint8_t>(j); };
    if (auto& c = s.modern.observe; c.on) {
        if (!c.workers) {
            c.workers = true;
            for (AgentId a = 0; a < s.pop.size(); ++a)
                if (s.pop.alive[a]) ++c.workers_at[key(s.modern.people[a].workplace, s.modern.people[a].job)];
        }
        const auto it = c.workers_at.find(key(at, job));
        return it == c.workers_at.end() ? 0 : it->second;
    }
    int n = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        n += s.pop.alive[a] && s.modern.people[a].workplace == at && s.modern.people[a].job == job;
    return n;
}

int storage_cap(const BuildingRow& row) { return 2 * row.recipe.out_n * row.jobs.count; }

}  // namespace

void release_worker(WorldState& s, AgentId a, const char* why) {
    auto& c = s.modern.people[a];
    c.job = Occupation::None;
    c.workplace = kNoBuilding;
    s.emit(SimEvent{s.now(), EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, s.pop.pos[a],
                    static_cast<std::uint32_t>(Occupation::None), why});
}

namespace {

bool clay_near(const WorldState& s, Vec2i c) {
    for (int dy = -kClayReach; dy <= kClayReach; ++dy)
        for (int dx = -kClayReach; dx <= kClayReach; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
            if (!s.world.in_bounds(p) || s.world.at(p).terrain != Terrain::Grass) continue;
            for (int ny = -1; ny <= 1; ++ny)
                for (int nx = -1; nx <= 1; ++nx) {
                    const Vec2i q{static_cast<std::int16_t>(p.x + nx), static_cast<std::int16_t>(p.y + ny)};
                    if (s.world.in_bounds(q) && s.world.at(q).terrain == Terrain::Water) return true;
                }
        }
    return false;
}

int harvest(WorldState& s, Vec2i c, Resource r, int want) {
    int got = 0;
    for (int dy = -kGatherReach; dy <= kGatherReach && got < want; ++dy)
        for (int dx = -kGatherReach; dx <= kGatherReach && got < want; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
            if (!s.world.in_bounds(p)) continue;
            Tile& t = s.world.at(p);
            if (t.amount == 0 || terrain_resource(t.terrain) != r) continue;
            const int take = std::min<int>(t.amount, want - got);
            t.amount = static_cast<std::uint16_t>(t.amount - take);
            got += take;
        }
    return got;
}

const char* closure_note(Closure why) {
    switch (why) {
        case Closure::Died: return "left: owner died";
        case Closure::MovedAway: return "left: owner moved away";
        case Closure::Abandoned: return "left: site abandoned";
        default: return "left: closed, failed";
    }
}

void close(WorldState& s, Establishment& e, bool cash_to_owner, const char* why) {
    regime_close_till(s, e);
    auto& m = s.modern;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (m.people[a].workplace != e.building) continue;
        if (s.pop.alive[a]) release_worker(s, a, why);
        else m.people[a].workplace = kNoBuilding;
    }
    const bool owner_gets = e.owner != kNoAgent && (cash_to_owner || s.pop.alive[e.owner]);
    (owner_gets ? m.people[e.owner].money : m.town.treasury) += e.cash;
    e.cash = 0;
    write_off_shelf(s, static_cast<std::size_t>(&e - m.establishments.data()));
    e.closed_day = s.world.clock.day();
    if (e.opened_day < 0) return;
    const Building* b = s.world.building(e.building);
    if (b && is_commerce_kind(b->kind)) ++m.commerce.closed[commerce_index(b->kind)];
    s.emit(SimEvent{s.now(), EventKind::EstablishmentClosed, e.owner, kNoAgent, Resource::Count, 0, b ? b->pos : Vec2i{}, e.building,
                    b ? to_string(b->kind) : "?"});
}

void abandon_if_stalled(WorldState& s, Establishment& e) {
    Building* b = s.world.building(e.building);
    if (!b || b->complete) return;
    const int mark = b->labour + b->delivered[idx(Resource::Wood)] + b->delivered[idx(Resource::Stone)] + site_brick_delivered(s, b->id);
    const int today = s.world.clock.day();
    if (mark != e.progress_mark) {
        e.progress_mark = mark;
        e.progress_day = today;
        return;
    }
    if (today - e.progress_day < kAbandonDays) return;
    close(s, e, false, closure_note(Closure::Abandoned));
    b->owner = kNoAgent;
    e.owner = kNoAgent;
}

}  // namespace

std::optional<std::size_t> enterprise_index(BuildingKind k) {
    const auto it = std::ranges::find(kEnterpriseKinds, k);
    if (it == kEnterpriseKinds.end()) return std::nullopt;
    return static_cast<std::size_t>(it - kEnterpriseKinds.begin());
}

bool is_enterprise_kind(BuildingKind k) { return enterprise_index(k).has_value(); }

std::int64_t base_wage_of(Occupation o) {
    switch (o) {
        case Occupation::Sawyer: return 70;
        case Occupation::Quarrier: return 70;
        case Occupation::Brickmaker: return 75;
        case Occupation::Baker: return 65;
        case Occupation::Cook: return 65;
        case Occupation::ShopAssistant: return 60;
        default: return 0;
    }
}

std::int64_t production_wage(Occupation o, float education) {
    return std::lround(static_cast<float>(base_wage_of(o)) * (1.0f + 0.5f * education));
}

bool is_production_job(Occupation o) { return o == Occupation::Sawyer || o == Occupation::Quarrier || o == Occupation::Brickmaker; }

Establishment* establishment_at(WorldState& s, BuildingId id) {
    for (auto& e : s.modern.establishments)
        if (e.building == id) return &e;
    return nullptr;
}

const Establishment* establishment_at(const WorldState& s, BuildingId id) {
    for (const auto& e : s.modern.establishments)
        if (e.building == id) return &e;
    return nullptr;
}

std::int64_t opening_bill(const WorldState& s, BuildingKind k) {
    const BuildingSpec cost = row_of(k).cost;
    return static_cast<std::int64_t>(cost.wood) * material_price(s, Material::Wood) +
           static_cast<std::int64_t>(cost.stone) * material_price(s, Material::Stone) +
           static_cast<std::int64_t>(cost.brick) * material_price(s, Material::Brick) + kStartCash;
}

std::int64_t living_reserve(const WorldState& s, AgentId a) { return kLivingReserveMeals * std::int64_t{district_of(s, a).food_price}; }

namespace {

bool source_near(const WorldState& s, const Recipe& recipe, Vec2i c) {
    if (recipe.gathers == Resource::Count) return clay_near(s, c);
    for (int dy = -kGatherReach; dy <= kGatherReach; ++dy)
        for (int dx = -kGatherReach; dx <= kGatherReach; ++dx) {
            const Vec2i p{static_cast<std::int16_t>(c.x + dx), static_cast<std::int16_t>(c.y + dy)};
            if (s.world.in_bounds(p) && s.world.at(p).amount > 0 && terrain_resource(s.world.at(p).terrain) == recipe.gathers) return true;
        }
    return false;
}

std::optional<std::size_t> production_index(BuildingKind k) {
    for (std::size_t i = 0; i < kProductionKinds.size(); ++i)
        if (kProductionKinds[i] == k) return i;
    return std::nullopt;
}

const std::vector<Vec2i>& spot_candidates(const WorldState& s, std::size_t index) {
    const auto& roadside = roadside_lots(s);
    auto& cache = s.modern.spot_cache;
    auto& tiles = cache.tiles[index];
    if (!cache.filled[index]) {
        cache.filled[index] = true;
        const Recipe& recipe = row_of(kProductionKinds[index]).recipe;
        for (Vec2i p : roadside)
            if (source_near(s, recipe, p)) tiles.push_back(p);
    }
    return tiles;
}

}  // namespace

std::optional<Vec2i> production_spot(const WorldState& s, BuildingKind k, Vec2i from) {
    const auto index = production_index(k);
    if (!index) return std::nullopt;
    constexpr int kSearchRadius = 30;
    std::optional<Vec2i> best;
    int best_d = kSearchRadius + 1;
    for (Vec2i p : spot_candidates(s, *index)) {
        const int d = chebyshev(p, from);
        if (d < best_d && free_lot(s, p)) {
            best_d = d;
            best = p;
        }
    }
    return best;
}

Validation modern_open_check(const WorldState& s, AgentId a, BuildingKind k) {
    const BuildingRow& row = row_of(k);
    if (!s.modern.active() || !s.cfg.modern.production || !is_production_kind(k)) return {false, "cannot build that"};
    if (Validation v = opener_check(s, a, k); !v.ok) return v;
    if (!production_spot(s, k, s.pop.pos[a]))
        return {false, std::format("no {} near a street", row.recipe.gathers == Resource::Wood ? "forest" : row.recipe.gathers == Resource::Stone ? "stone" : "clay ground")};
    return {};
}

namespace {

void fill_sites(const WorldState& s) {
    auto& c = s.modern.observe;
    if (c.sites) return;
    c.sites = true;
    const auto& all = s.world.buildings();
    c.first_owned_site_of_kind.assign(256, kNoSiteIndex);
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Building& b = all[i];
        if (b.complete) continue;
        c.sites_of_owner[b.owner].push_back(static_cast<std::uint32_t>(i));
        auto& first = c.first_owned_site_of_kind[static_cast<std::size_t>(b.kind)];
        if (b.owner != kNoAgent && first == kNoSiteIndex) first = static_cast<std::uint32_t>(i);
    }
    for (const auto& e : s.modern.establishments)
        if (e.live()) c.establishment_owners.push_back(e.owner);
    std::ranges::sort(c.establishment_owners);
}

}  // namespace

const std::vector<std::uint32_t>& owned_sites(const WorldState& s, AgentId a) {
    static const std::vector<std::uint32_t> none;
    fill_sites(s);
    const auto& c = s.modern.observe;
    const auto it = c.sites_of_owner.find(a);
    return it == c.sites_of_owner.end() ? none : it->second;
}

Validation opener_check(const WorldState& s, AgentId a, BuildingKind k) {
    const auto& m = s.modern;
    if (s.pop.stage(a) < LifeStage::Adult) return {false, std::format("only an adult can open a {}", to_string(k))};
    const std::int64_t bill = opening_bill(s, k);
    const std::int64_t living = living_reserve(s, a);
    if (m.people[a].money < bill + living)
        return {false, std::format("opening a {} costs about {} reais, and you need {} more to live on; you have {}", to_string(k), bill, living,
                                   m.people[a].money)};
    if (m.observe.on) {
        const auto& all = s.world.buildings();
        if (const auto& mine = owned_sites(s, a); !mine.empty())
            return {false, std::format("you already have a {} being built", to_string(all[mine.front()].kind))};
        if (std::ranges::binary_search(m.observe.establishment_owners, a)) return {false, "you already run an establishment"};
        if (const std::uint32_t i = m.observe.first_owned_site_of_kind[static_cast<std::size_t>(k)]; i != kNoSiteIndex)
            return {false, std::format("someone is already building a {} at ({},{})", to_string(k), all[i].pos.x, all[i].pos.y)};
        return {};
    }
    for (const auto& b : s.world.buildings())
        if (!b.complete && b.owner == a) return {false, std::format("you already have a {} being built", to_string(b.kind))};
    for (const auto& e : m.establishments)
        if (e.owner == a && e.live()) return {false, "you already run an establishment"};
    for (const auto& b : s.world.buildings())
        if (!b.complete && b.kind == k && b.owner != kNoAgent)
            return {false, std::format("someone is already building a {} at ({},{})", to_string(k), b.pos.x, b.pos.y)};
    return {};
}

Validation enterprise_open_check(const WorldState& s, AgentId a, BuildingKind k) {
    return is_commerce_kind(k) ? commerce_open_check(s, a, k) : modern_open_check(s, a, k);
}

std::optional<Vec2i> enterprise_spot(const WorldState& s, AgentId a, BuildingKind k, Vec2i at) {
    return is_commerce_kind(k) ? commerce_spot(s, k, commerce_anchor(s, a)) : production_spot(s, k, at);
}

void observe_enterprises(const WorldState& s, AgentId a, ModernView& v) {
    const ModernConfig& c = s.cfg.modern;
    v.material_base = {c.wood_price, c.stone_price, c.brick_price};
    for (std::size_t i = 0; i < kTradedMaterials; ++i) v.material_price[i] = material_price(s, static_cast<Material>(i));
    for (const auto& b : s.world.buildings())
        if (!b.complete && b.owner != kNoAgent)
            if (const auto i = enterprise_index(b.kind)) ++v.sites_started[*i];
    for (const auto& e : s.modern.establishments)
        if (e.open())
            if (const Building* b = s.world.building(e.building))
                if (const auto i = enterprise_index(b->kind)) ++v.open_count[*i];
    for (std::size_t i = 0; i < kEnterpriseKinds.size(); ++i) {
        v.can_open[i] = enterprise_open_check(s, a, kEnterpriseKinds[i]).ok;
        if (v.can_open[i]) v.open_bill[i] = opening_bill(s, kEnterpriseKinds[i]);
    }
    observe_commerce(s, a, v);
}

void begin_production_site(WorldState& s, AgentId owner, BuildingId site) {
    auto& m = s.modern;
    const Building* b = s.world.building(site);
    if (!b) return;
    m.people[owner].money -= kStartCash;
    Establishment e;
    e.building = site;
    e.owner = owner;
    e.cash = kStartCash;
    e.progress_day = s.world.clock.day();
    m.establishments.push_back(e);
}

void modern_on_built(WorldState& s, BuildingId id) {
    auto& m = s.modern;
    const Building* b = s.world.building(id);
    if (!m.active() || !b || !b->complete || !is_enterprise_kind(b->kind)) return;
    const bool commerce = is_commerce_kind(b->kind);
    if (Establishment* held = establishment_at(s, id)) {
        if (!held->live() || held->opened_day >= 0) return;
        held->opened_day = s.world.clock.day();
        regime_on_opened(s, static_cast<std::size_t>(held - m.establishments.data()));
        if (commerce) ++m.commerce.opened[commerce_index(b->kind)];
        s.emit(SimEvent{s.now(), EventKind::EstablishmentOpened, b->owner, kNoAgent, Resource::Count, static_cast<std::int32_t>(held->cash), b->pos, id,
                        to_string(b->kind)});
        return;
    }
    if (b->owner == kNoAgent || b->owner >= m.people.size() || !s.pop.alive[b->owner]) return;
    std::int64_t& purse = m.people[b->owner].money;
    if (purse < kStartCash) return;
    purse -= kStartCash;
    Establishment e;
    e.building = id;
    e.owner = b->owner;
    e.cash = kStartCash;
    e.opened_day = s.world.clock.day();
    m.establishments.push_back(e);
    regime_on_opened(s, m.establishments.size() - 1);
    if (commerce) ++m.commerce.opened[commerce_index(b->kind)];
    s.emit(SimEvent{s.now(), EventKind::EstablishmentOpened, b->owner, kNoAgent, Resource::Count, static_cast<std::int32_t>(kStartCash), b->pos, id,
                    to_string(b->kind)});
}

namespace {

// What a shift buys before anything is sold: a business's inputs, or the wood of a brick shift at today's retail price.
std::int64_t shift_input_cost(const WorldState& s, const Building& b) {
    if (is_commerce_kind(b.kind)) return commerce_input_cost(s, b);
    const Recipe& r = row_of(b.kind).recipe;
    if (r.gathers != Resource::Count || r.in2 != Material::Wood) return 0;
    return static_cast<std::int64_t>(std::max(0, r.in2_n - b.storage[idx(Resource::Wood)])) * material_price(s, Material::Wood);
}

// One shift for every slot: the wages of the workers it has, and the lowest wage for each slot still empty.
std::int64_t payroll_owed(const WorldState& s, const Establishment& e, const JobSlots& jobs) {
    std::int64_t owed = 0;
    int filled = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const auto& c = s.modern.people[a];
        if (!s.pop.alive[a] || c.workplace != e.building || c.job != jobs.occupation) continue;
        owed += regulated_wage(s, production_wage(c.job, c.education));
        ++filled;
    }
    return owed + std::max(0, jobs.count - filled) * regulated_wage(s, production_wage(jobs.occupation, 0.0f));
}

}  // namespace

std::optional<std::pair<Occupation, BuildingId>> free_slot(const WorldState& s, AgentId a) {
    std::optional<std::pair<Occupation, BuildingId>> best;
    int best_d = 1 << 30;
    for (const auto& e : s.modern.establishments) {
        const Building* b = s.world.building(e.building);
        if (!e.open() || !b || !(is_production_kind(b->kind) || is_commerce_kind(b->kind))) continue;
        const JobSlots& jobs = row_of(b->kind).jobs;
        if (e.cash < regulated_wage(s, production_wage(jobs.occupation, s.modern.people[a].education)) + shift_input_cost(s, *b)) continue;
        if (workers_at(s, e.building, jobs.occupation) >= jobs.count) continue;
        const int d = chebyshev(s.pop.pos[a], b->pos);
        if (d < best_d) {
            best_d = d;
            best = std::pair{jobs.occupation, e.building};
        }
    }
    return best;
}

std::string production_shift(WorldState& s, AgentId worker) {
    auto& m = s.modern;
    auto& c = m.people[worker];
    Establishment* e = establishment_at(s, c.workplace);
    Building* b = e ? s.world.building(e->building) : nullptr;
    if (!e || !e->open() || !b || !is_production_job(c.job)) {
        release_worker(s, worker, "left: workplace closed");
        return "the workplace was closed";
    }
    const BuildingRow& row = row_of(b->kind);
    const Recipe& r = row.recipe;
    const std::string_view what = occupation_name(c.job);
    std::string outcome;

    std::uint16_t& out_stock = stock_ref(s, *e, r.out);
    if (out_stock + r.out_n > storage_cap(row)) {
        outcome = "storage full, nothing more to make";
    } else if (r.gathers != Resource::Count) {
        Productivity& prod = establishment_productivity(s, static_cast<std::size_t>(e - m.establishments.data()));
        const int want = productive_output(s, prod, r.out_n);
        const int got = harvest(s, b->pos, r.gathers, std::min(want, storage_cap(row) - out_stock));
        productivity_unmade(prod, want - got);
        out_stock = static_cast<std::uint16_t>(out_stock + got);
        outcome = got > 0 ? std::format("{} {} gathered near the {}", got, resource_name(r.gathers), row.name)
                          : std::format("found no {} within reach", resource_name(r.gathers));
    } else {
        std::uint16_t& wood = b->storage[idx(Resource::Wood)];
        std::uint16_t& clay = stock_ref(s, *e, r.in);
        const bool has_clay = clay >= r.in_n || clay_near(s, b->pos);
        if (has_clay && wood < r.in2_n) {
            const std::int64_t before = e->cash;
            const int bought = buy_material(s, r.in2, r.in2_n - wood, e->cash);
            wood = static_cast<std::uint16_t>(wood + bought);
            e->day_costs += before - e->cash;
        }
        if (!has_clay) {
            outcome = "no clay within reach";
        } else if (wood < r.in2_n) {
            outcome = "no wood to fire the kiln";
        } else {
            if (clay < r.in_n) {
                clay = static_cast<std::uint16_t>(clay + r.in_n);
                m.materials.clay_dug += r.in_n;
            }
            clay = static_cast<std::uint16_t>(clay - r.in_n);
            m.materials.clay_used += r.in_n;
            wood = static_cast<std::uint16_t>(wood - r.in2_n);
            s.ledger.transformed[idx(Resource::Wood)] += r.in2_n;
            Productivity& prod = establishment_productivity(s, static_cast<std::size_t>(e - m.establishments.data()));
            const int fired = productive_output(s, prod, r.out_n);
            const int made = std::min(fired, storage_cap(row) - out_stock);
            productivity_unmade(prod, fired - made);
            out_stock = static_cast<std::uint16_t>(out_stock + made);
            m.materials.brick_made += made;
            outcome = std::format("fired {} bricks", made);
        }
    }
    if (out_stock > 0) {
        const std::int64_t before = e->cash;
        const int sold = sell_material(s, r.out, out_stock, e->cash);
        out_stock = static_cast<std::uint16_t>(out_stock - sold);
        e->day_revenue += e->cash - before;
        if (sold > 0) outcome += std::format("; sold {} for R${}", sold, e->cash - before);
        else if (m.market_id == kNoBuilding || holder(s, Occupation::Shopkeeper) == kNoAgent) outcome += "; nobody to buy it";
    }

    const std::int64_t gross = regulated_wage(s, production_wage(c.job, c.education));
    if (e->cash < gross) {
        ++m.counters.shifts_unpaid;
        s.pop.emotions[worker].anger = std::min(1.0f, s.pop.emotions[worker].anger + 0.2f);
        release_worker(s, worker, "left: unpaid");
        return std::format("{}: {}; the till could not pay the wage", what, outcome);
    }
    e->cash -= gross;
    e->day_costs += gross;
    pay_taxed_wage(s, worker, gross);
    return std::format("{}: {}; paid R${}", what, outcome, gross);
}

void establishments_daily(WorldState& s) {
    // Completed buildings the owner could not fund at the time get another chance each day.
    for (const auto& b : s.world.buildings())
        if (b.complete && is_enterprise_kind(b.kind) && !establishment_at(s, b.id)) modern_on_built(s, b.id);
    for (auto& e : s.modern.establishments) {
        if (e.live() && e.opened_day < 0) {
            abandon_if_stalled(s, e);
            continue;
        }
        if (!e.open()) continue;
        const Building* b = s.world.building(e.building);
        if (!b) continue;
        const bool commerce = is_commerce_kind(b->kind);
        if (!commerce && !is_production_kind(b->kind)) continue;
        const BuildingRow& row = row_of(b->kind);
        const std::int64_t unsold = commerce ? goods_on_shelf(s, static_cast<std::size_t>(&e - s.modern.establishments.data()))
                                             : stock_ref(s, e, row.recipe.out);
        // Unsold stock keeps it from closing for cash, so a till that cannot fund anyone's first shift counts as losing;
        // a business with goods on its shelf has nothing to fund and loses a day when it sells nothing or below its costs.
        const bool idle = e.cash < regulated_wage(s, production_wage(row.jobs.occupation, 0.0f)) + shift_input_cost(s, *b) &&
                          workers_at(s, e.building, row.jobs.occupation) == 0 && (!commerce || unsold == 0);
        const bool unsold_day = commerce && unsold > 0 && e.day_revenue == 0;
        e.losing_days = e.day_revenue < e.day_costs || idle || unsold_day ? static_cast<std::uint8_t>(e.losing_days + 1) : 0;
        e.day_revenue = 0;
        e.day_costs = 0;
        const bool cannot_pay = unsold == 0 && e.cash < payroll_owed(s, e, row.jobs);
        if (e.losing_days >= kCloseAfterLosingDays) close(s, e, false, "left: closed, losing money");
        else if (cannot_pay) close(s, e, false, "left: closed, out of cash");
    }
}

void close_establishments_of(WorldState& s, AgentId owner, Closure why) {
    for (auto& e : s.modern.establishments) {
        if (e.owner != owner) continue;
        if (regime_takeover(s, e, why)) continue;
        if (e.live()) close(s, e, true, closure_note(why));
        if (Building* b = s.world.building(e.building)) b->owner = kNoAgent;
        e.owner = kNoAgent;
    }
}

std::int64_t establishment_cash_total(const WorldState& s) {
    std::int64_t total = 0;
    for (const auto& e : s.modern.establishments) total += e.cash;
    return total;
}

std::int64_t establishment_stock_total(const WorldState& s, Material m) {
    std::int64_t total = 0;
    for (const auto& e : s.modern.establishments) total += e.stock[static_cast<std::size_t>(m)];
    return total;
}

}  // namespace ase
