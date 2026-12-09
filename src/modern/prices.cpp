#include "modern/economy.hpp"

#include <algorithm>
#include <cmath>

#include "modern/establishments.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

int review_period(const WorldState& s) {
    return std::max(1, static_cast<int>(std::lround(s.cfg.modern.plan_review_years * std::max(0.01f, s.cfg.life.days_per_year))));
}

int market_price(const WorldState& s, Resource r, int stock, int target) {
    const double scarcity = target > 0 ? static_cast<double>(target - stock) / static_cast<double>(target) : 0.0;
    const double usual = outside_cost(s, r) * (1.0 + s.cfg.modern.markup_pct / 100.0);
    return std::max(1, static_cast<int>(std::lround(usual * std::clamp(1.0 + 0.6 * scarcity, 0.8, 1.6))));
}

int planned_price(const WorldState& s, int plan, std::int64_t cost, std::int64_t units) {
    if (units <= 0) return plan;
    // Public markets sell at cost.
    const int margin = regime_on(s, Switch::PublicMarkets) ? 0 : s.cfg.modern.plan_margin_pct;
    const double price = static_cast<double>(cost) / static_cast<double>(units) * (1.0 + margin / 100.0);
    // At or above cost the plan rounds up, so a zero margin never sells below what the units cost.
    const double rounded = margin >= 0 ? std::ceil(price - 1e-9) : std::round(price);
    return std::max(1, static_cast<int>(rounded));
}

}  // namespace

double outside_cost(const WorldState& s, Resource r) {
    const auto& c = s.cfg.modern;
    const int base = r == Resource::Water ? c.water_price : c.food_price;
    return static_cast<double>(base) * c.wholesale_pct / 100.0;
}

void prices_daily(WorldState& s) {
    auto& m = s.modern;
    const int today = s.world.clock.day();
    const bool administered = s.cfg.modern.price_rule == "administered" || regime_on(s, Switch::PublicMarkets);
    auto& eco = m.economy.districts;
    while (eco.size() < m.districts.size()) {
        DistrictEconomy e;
        e.plan_food = s.cfg.modern.food_price;
        e.plan_water = s.cfg.modern.water_price;
        e.next_review_day = today + review_period(s);
        eco.push_back(e);
    }
    for (std::size_t i = 0; i < m.districts.size(); ++i) {
        District& d = m.districts[i];
        DistrictEconomy& e = eco[i];
        const Building* mk = s.world.building(d.market);
        if (!mk) continue;
        const int food = mk->storage[idx(Resource::Food)], water = mk->storage[idx(Resource::Water)];
        if (food == 0 || water == 0) ++e.stockout_days;
        if (administered) {
            if (today >= e.next_review_day) {
                e.plan_food = planned_price(s, e.plan_food, e.period_cost_food, e.period_units_food);
                e.plan_water = planned_price(s, e.plan_water, e.period_cost_water, e.period_units_water);
                e.period_cost_food = e.period_cost_water = e.period_units_food = e.period_units_water = 0;
                e.next_review_day = today + review_period(s);
            }
            d.food_price = e.plan_food;
            d.water_price = e.plan_water;
        } else {
            d.food_price = market_price(s, Resource::Food, food, d.food_target);
            d.water_price = market_price(s, Resource::Water, water, d.water_target);
        }
    }
    if (!m.districts.empty()) {
        m.market.food_price = m.districts.front().food_price;
        m.market.water_price = m.districts.front().water_price;
    }
}

void economy_sample(WorldState& s) {
    auto& m = s.modern;
    auto& eco = m.economy;
    EconomyDay d;
    d.day = m.macro.empty() ? s.world.clock.day() : m.macro.back().day;
    double sum = 0.0;
    int open = 0;
    for (std::size_t i = 0; i < m.establishments.size(); ++i) {
        if (!m.establishments[i].open()) continue;
        sum += i < eco.establishments.size() ? eco.establishments[i].level : 1.0f;
        ++open;
    }
    d.productivity_mean = open ? static_cast<float>(sum / open) : 0.0f;
    double farms = 0.0;
    for (std::size_t i = 0; i < m.districts.size(); ++i) farms += i < eco.farms.size() ? eco.farms[i].level : 1.0f;
    d.farm_mean = m.districts.empty() ? 0.0f : static_cast<float>(farms / static_cast<double>(m.districts.size()));
    for (const District& dist : m.districts)
        if (const Building* mk = s.world.building(dist.market); mk && (mk->storage[idx(Resource::Food)] == 0 || mk->storage[idx(Resource::Water)] == 0))
            ++d.stockout_districts;
    d.informal_sales = eco.informal.sales;
    d.informal_value = eco.informal.value[0] + eco.informal.value[1];
    d.diverted = eco.diverted;
    d.open_cases = static_cast<std::int32_t>(eco.grafts.size());
    d.investments_won = static_cast<std::uint32_t>(eco.investments_won);
    eco.days.push_back(d);
}

void prices_note_restock(WorldState& s, std::size_t district, Resource r, int units, std::int64_t cost, bool shelf_was_empty) {
    auto& eco = s.modern.economy.districts;
    if (district >= eco.size() || units <= 0) return;
    DistrictEconomy& e = eco[district];
    if (r == Resource::Water) {
        e.period_cost_water += cost;
        e.period_units_water += units;
    } else {
        e.period_cost_food += cost;
        e.period_units_food += units;
    }
    if (shelf_was_empty) e.short_units += static_cast<std::uint64_t>(units);
}

}  // namespace ase
