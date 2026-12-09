#include "modern/economy.hpp"

#include <algorithm>
#include <cmath>

#include "core/rng.hpp"
#include "modern/establishments.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/buildings.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

constexpr double kSureInvestment = 2000.0;  // reais spent for the success chance to reach its cap

// Cash an establishment keeps before it invests: the start cash and two days of two shifts per slot at the top wage.
std::int64_t invest_reserve(const BuildingRow& row) {
    return kStartCash + 4LL * row.jobs.count * production_wage(row.jobs.occupation, 1.0f);
}

float per_day(const WorldState& s, float yearly) { return std::min(1.0f, yearly / std::max(0.01f, s.cfg.life.days_per_year)); }

void spread(std::vector<Productivity*>& same_kind, float rate) {
    float best = 0.0f;
    for (const Productivity* p : same_kind) best = std::max(best, p->level);
    for (Productivity* p : same_kind) p->level += rate * (best - p->level);
}

}  // namespace

int productive_output(WorldState& s, Productivity& p, int base) {
    if (!s.cfg.modern.innovation || base <= 0) return base;
    const double exact = base * static_cast<double>(p.level) + p.carry;
    // The small slack keeps float noise from losing a whole unit when the fractions add up to one.
    const int made = std::max(0, static_cast<int>(std::floor(exact + 1e-6)));
    p.carry = static_cast<float>(std::max(0.0, exact - made));
    p.cumulative += made;
    const double b = -std::log2(static_cast<double>(s.cfg.modern.learning_ratio));
    const float curve = static_cast<float>(std::pow(1.0 + p.cumulative / 100.0, b));
    p.level = std::min(s.modern.economy.frontier, std::max(p.level, curve));
    return made;
}

void productivity_unmade(Productivity& p, int units) { p.cumulative = std::max(0.0, p.cumulative - std::max(0, units)); }

Productivity& establishment_productivity(WorldState& s, std::size_t establishment) {
    auto& v = s.modern.economy.establishments;
    if (v.size() <= establishment) v.resize(std::max(establishment + 1, s.modern.establishments.size()));
    return v[establishment];
}

Productivity& farm_productivity(WorldState& s, std::size_t district) {
    auto& v = s.modern.economy.farms;
    if (v.size() <= district) v.resize(std::max(district + 1, s.modern.districts.size()));
    return v[district];
}

void productivity_daily(WorldState& s) {
    auto& m = s.modern;
    auto& eco = m.economy;
    const auto& cfg = s.cfg.modern;
    if (!cfg.innovation) return;
    if (eco.establishments.size() < m.establishments.size()) eco.establishments.resize(m.establishments.size());
    if (eco.farms.size() < m.districts.size()) eco.farms.resize(m.districts.size());
    for (std::size_t i = 0; i < m.establishments.size(); ++i) {
        Establishment& e = m.establishments[i];
        if (!e.open() || e.owner == kNoAgent || !s.pop.alive[e.owner]) continue;
        const Building* b = s.world.building(e.building);
        if (!b) continue;
        const std::int64_t reserve = invest_reserve(row_of(b->kind));
        if (e.cash <= reserve) continue;
        // A cooperative invests as its members lean on average; a private one as its owner does.
        float open = 0.0f, curiosity = 0.0f;
        const std::vector<AgentId> deciders = is_coop(s, i) ? coop_members(s, i) : std::vector<AgentId>{e.owner};
        for (AgentId a : deciders) {
            open += s.pop.personality[a].get(Trait::Openness);
            curiosity += s.pop.personality[a].get(Trait::Curiosity);
        }
        const auto n = static_cast<float>(deciders.size());
        const float curious = (0.5f + 0.5f * open / n + 0.5f * curiosity / n) / 1.5f;
        Rng rng(mix_seed(s.cfg.simulation.seed, 0x1F1ull ^ i), s.now());
        if (!rng.chance(per_day(s, cfg.invest_rate * curious))) continue;
        const std::int64_t spent = std::max<std::int64_t>(1, std::llround(cfg.invest_share * static_cast<double>(e.cash - reserve)));
        e.cash -= spent;
        m.ledger.outflow += spent;
        ++eco.investments;
        eco.invested += spent;
        if (rng.chance(std::min(cfg.invest_success_max, static_cast<float>(spent / kSureInvestment)))) {
            Productivity& p = eco.establishments[i];
            p.level *= 1.0f + cfg.invest_step;
            eco.frontier = std::max(eco.frontier, p.level * 1.1f);
            ++eco.investments_won;
        }
    }
    for (BuildingKind k : kProductionKinds) {
        std::vector<Productivity*> same;
        for (std::size_t i = 0; i < m.establishments.size(); ++i) {
            const Building* b = s.world.building(m.establishments[i].building);
            if (m.establishments[i].open() && b && b->kind == k) same.push_back(&eco.establishments[i]);
        }
        spread(same, per_day(s, cfg.diffusion));
    }
    std::vector<Productivity*> farms;
    for (auto& f : eco.farms) farms.push_back(&f);
    spread(farms, per_day(s, cfg.diffusion));
}

}  // namespace ase
