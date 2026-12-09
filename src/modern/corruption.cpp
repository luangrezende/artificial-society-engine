#include "modern/economy.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/rng.hpp"
#include "modern/establishments.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

constexpr float kCaseYears = 5.0f;  // an undetected case older than this is closed as never found

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

float per_day(const WorldState& s, float yearly) { return std::min(1.0f, yearly / std::max(0.01f, s.cfg.life.days_per_year)); }

std::int64_t* pool_cash(WorldState& s, Pool p) {
    switch (p) {
        case Pool::Treasury: return &s.modern.town.treasury;
        case Pool::Fund: return &s.modern.regime.fund;
        default: return nullptr;
    }
}

// The till of the cooperative `who` manages.
std::int64_t* pool_cash(WorldState& s, Pool p, AgentId who) {
    if (p != Pool::Coop) return pool_cash(s, p);
    for (std::size_t i = 0; i < s.modern.establishments.size(); ++i) {
        auto& e = s.modern.establishments[i];
        if (e.owner == who && e.open() && is_coop(s, i)) return &e.cash;
    }
    return nullptr;
}

void replace_manager(WorldState& s, AgentId who) {
    for (std::size_t i = 0; i < s.modern.establishments.size(); ++i) {
        auto& e = s.modern.establishments[i];
        if (e.owner != who || !is_coop(s, i)) continue;
        AgentId next = kNoAgent;
        float best = -1.0f;
        for (AgentId a : coop_members(s, i)) {
            if (a == who) continue;
            const float score = s.pop.personality[a].get(Trait::Conscientiousness) + s.modern.people[a].education;
            if (score > best) {
                best = score;
                next = a;
            }
        }
        if (next == kNoAgent) continue;
        e.owner = next;
        if (Building* b = s.world.building(e.building)) b->owner = next;
        ++s.modern.economy.removals;
    }
}

Rng case_rng(const WorldState& s, const Graft& g) {
    return Rng(mix_seed(s.cfg.simulation.seed, 0x1F2ull ^ (static_cast<std::uint64_t>(g.day) << 32) ^ g.who ^ 0x800000000000ull), s.now());
}

void remove_from_office(WorldState& s, AgentId who, std::int64_t amount) {
    auto& t = s.modern.town;
    if (t.mayor != who) return;
    t.mayor = kNoAgent;
    const int campaign = std::max(1, static_cast<int>(std::lround(s.cfg.modern.campaign_years * std::max(0.01f, s.cfg.life.days_per_year))));
    t.election_day = std::min(t.election_day, s.world.clock.day() + 1 + campaign);
    ++s.modern.economy.removals;
    const Building* hall = s.world.building(s.modern.town_hall);
    s.emit(SimEvent{s.now(), EventKind::Election, who, kNoAgent, Resource::Count, 0, hall ? hall->pos : s.pop.pos[who], 0,
                    std::format("{} removed from office for diverting R${}", s.pop.names[who], amount)});
}

void expose(WorldState& s, Graft& g) {
    auto& eco = s.modern.economy;
    g.detected = 1;
    g.found_day = s.world.clock.day();
    ++eco.graft_detected;
    std::int64_t* pool = pool_cash(s, g.pool, g.who);
    if (g.who < s.pop.size()) {
        auto& money = s.modern.people[g.who].money;
        const std::int64_t back = std::min(g.amount, std::max<std::int64_t>(0, money));
        money -= back;
        (pool ? *pool : s.modern.town.treasury) += back;
        eco.recovered += back;
        const std::int64_t fine = std::min(g.amount, std::max<std::int64_t>(0, money));
        money -= fine;
        s.modern.town.treasury += fine;
        if (s.pop.alive[g.who]) remove_from_office(s, g.who, g.amount);
        if (s.pop.alive[g.who] && g.pool == Pool::Coop) replace_manager(s, g.who);
        auto& c = s.modern.people[g.who];
        if (s.pop.alive[g.who] && g.who != s.modern.town.mayor && c.job == Occupation::Shopkeeper && regime_on(s, Switch::PublicMarkets)) {
            c.job = Occupation::None;
            ++eco.removals;
            s.emit(SimEvent{s.now(), EventKind::JobChanged, g.who, kNoAgent, Resource::Count, 0, s.pop.pos[g.who],
                            static_cast<std::uint32_t>(Occupation::None), std::format("dismissed from the market for diverting R${}", g.amount)});
        }
    }
}

}  // namespace

float honesty(const WorldState& s, AgentId a) {
    const auto& p = s.pop.personality[a];
    return clamp01(0.4f * p.get(Trait::Agreeableness) + 0.4f * p.get(Trait::Conscientiousness) + 0.2f * p.get(Trait::Empathy));
}

std::vector<std::pair<AgentId, Pool>> custodians(const WorldState& s) {
    std::vector<std::pair<AgentId, Pool>> out;
    const AgentId mayor = s.modern.town.mayor;
    if (mayor != kNoAgent && mayor < s.pop.size() && s.pop.alive[mayor]) {
        out.emplace_back(mayor, Pool::Treasury);
        if (regime_on(s, Switch::PublicFund)) out.emplace_back(mayor, Pool::Fund);
    }
    // Public markets put the town's takings in each shopkeeper's hands.
    if (regime_on(s, Switch::PublicMarkets))
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.alive[a] && s.modern.people[a].job == Occupation::Shopkeeper && a != mayor) out.emplace_back(a, Pool::Treasury);
    // A cooperative's manager holds its till.
    for (std::size_t i = 0; i < s.modern.establishments.size(); ++i) {
        const auto& e = s.modern.establishments[i];
        if (is_coop(s, i) && e.open() && e.owner != kNoAgent && e.owner < s.pop.size() && s.pop.alive[e.owner]) out.emplace_back(e.owner, Pool::Coop);
    }
    return out;
}

void corruption_daily(WorldState& s) {
    auto& m = s.modern;
    const auto& cfg = s.cfg.modern;
    if (!m.active() || !cfg.corruption) return;
    auto& eco = m.economy;
    const int today = s.world.clock.day();
    const int case_days = std::max(1, static_cast<int>(std::lround(kCaseYears * std::max(0.01f, s.cfg.life.days_per_year))));
    for (Graft& g : eco.grafts)
        if (!g.detected && case_rng(s, g).chance(per_day(s, audit_now(s)))) expose(s, g);
    for (const Graft& g : eco.grafts) eco.never_found += !g.detected && today - g.day >= case_days;
    std::erase_if(eco.grafts, [&](const Graft& g) { return g.detected || today - g.day >= case_days; });
    for (const auto& [who, pool] : custodians(s)) {
        std::int64_t* cash = pool_cash(s, pool, who);
        if (!cash || *cash <= 0) continue;
        const float need = m.people[who].money < living_reserve(s, who) ? 1.0f : 0.0f;
        const float temptation = (1.0f - honesty(s, who)) * (0.5f + 0.5f * need) * (1.0f - audit_now(s));
        Rng rng(mix_seed(s.cfg.simulation.seed, 0x1F2ull ^ who ^ (static_cast<std::uint64_t>(pool) << 40)), s.now());
        if (!rng.chance(per_day(s, cfg.graft_rate * temptation * temptation))) continue;
        const std::int64_t salary = who == m.town.mayor ? cfg.mayor_salary : cfg.shop_wage;
        const std::int64_t amount = std::min({*cash, std::llround(static_cast<double>(cfg.graft_share) * static_cast<double>(*cash)),
                                              10LL * salary});
        if (amount <= 0) continue;
        *cash -= amount;
        m.people[who].money += amount;
        eco.diverted += amount;
        ++eco.graft_cases;
        Graft g;
        g.amount = amount;
        g.day = today;
        g.who = who;
        g.pool = pool;
        eco.grafts.push_back(g);
    }
}

void corruption_conversation(WorldState& s, AgentId speaker, AgentId listener) {
    auto& eco = s.modern.economy;
    const auto& cfg = s.cfg.modern;
    if (!s.modern.active() || !cfg.corruption || eco.grafts.empty()) return;
    for (Graft& g : eco.grafts) {
        if (g.who != speaker || g.detected) continue;
        Rng rng(mix_seed(s.cfg.simulation.seed, 0x1F2ull ^ (static_cast<std::uint64_t>(listener) << 32) ^ speaker), s.now());
        if (!rng.chance(cfg.whistle)) return;
        ++g.known_by;
        s.social.interact(listener, speaker, Interaction{0.0f, -0.2f, 0.0f, false, false}, s.now());
        if (g.known_by >= cfg.public_after) {
            expose(s, g);
            std::erase_if(eco.grafts, [](const Graft& x) { return x.detected != 0; });
        }
        return;
    }
}

}  // namespace ase
