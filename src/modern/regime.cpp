#include "modern/regime.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "world/world.hpp"
#include "simulation/state.hpp"

namespace ase {

namespace {

const RegimeState& R(const WorldState& s) { return s.modern.regime; }
RegimeState& R(WorldState& s) { return s.modern.regime; }

RegimeLaws laws_from_config(const ModernConfig& c) {
    RegimeLaws l;
    l.pay_band = c.pay_band;
    l.audit = c.audit;
    l.dividend_share = c.dividend_share;
    l.informal_legal = c.informal_legal ? 1 : 0;
    l.inheritance_cap = c.inheritance_cap;
    l.guarantee_wage = c.guarantee_wage;
    return l;
}

bool on_in_config(const WorldState& s, Switch w);

// A switch turned on after the start (a saved world loaded with new settings) takes its law from the config then.
void start(WorldState& s) {
    auto& r = R(s);
    const RegimeLaws c = laws_from_config(s.cfg.modern);
    if (!r.started) {
        r.started = true;
        r.laws = c;
    }
    for (std::size_t i = 0; i < static_cast<std::size_t>(Switch::Count); ++i) {
        const auto w = static_cast<Switch>(i);
        if (!on_in_config(s, w) || (r.switches & (1u << i))) continue;
        r.switches = static_cast<std::uint8_t>(r.switches | (1u << i));
        if (w == Switch::PayBand) r.laws.pay_band = c.pay_band;
        if (w == Switch::InheritanceCap) r.laws.inheritance_cap = c.inheritance_cap;
        if (w == Switch::JobGuarantee) r.laws.guarantee_wage = c.guarantee_wage;
        if (w == Switch::PublicFund) r.laws.dividend_share = c.dividend_share;
    }
}

bool on_in_config(const WorldState& s, Switch w) {
    const auto& c = s.cfg.modern;
    switch (w) {
        case Switch::PublicMarkets: return c.public_markets;
        case Switch::Cooperatives: return c.cooperatives;
        case Switch::JobGuarantee: return c.job_guarantee;
        case Switch::PayBand: return c.pay_band > 0.0f;
        case Switch::TaxBrackets: return c.tax_brackets;
        case Switch::InheritanceCap: return c.inheritance_cap > 0;
        case Switch::PublicFund: return c.public_fund;
        case Switch::SocialHousing: return c.social_housing;
        default: return false;
    }
}

float per_day(const WorldState& s, float yearly) { return std::min(1.0f, yearly / std::max(0.01f, s.cfg.life.days_per_year)); }

// The fund's outside investments return money from outside the town; a share of it is paid out equally to adults.
void fund_daily(WorldState& s) {
    auto& r = R(s);
    if (r.fund <= 0) return;
    const std::int64_t ret = std::llround(static_cast<double>(r.fund) * per_day(s, s.cfg.modern.fund_return));
    if (ret <= 0) return;
    r.fund += ret;
    s.modern.ledger.inflow += ret;
    r.counters.fund_return += ret;
    std::vector<AgentId> adults;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) adults.push_back(a);
    if (adults.empty()) return;
    const std::int64_t payout = std::llround(static_cast<double>(ret) * dividend_share_now(s));
    const std::int64_t each = payout / static_cast<std::int64_t>(adults.size());
    if (each <= 0) return;
    for (AgentId a : adults) s.modern.people[a].money += each;
    const std::int64_t paid = each * static_cast<std::int64_t>(adults.size());
    r.fund -= paid;
    r.counters.fund_out += paid;
    r.counters.dividends += paid;
}

std::vector<AgentId> workers_at(const WorldState& s, BuildingId at, AgentId except) {
    std::vector<AgentId> out;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (a != except && s.pop.alive[a] && s.modern.people[a].workplace == at) out.push_back(a);
    return out;
}

// The members choose the most conscientious and educated among them (lowest id on a tie).
AgentId choose_manager(const WorldState& s, const std::vector<AgentId>& members) {
    AgentId best = kNoAgent;
    float best_score = -1.0f;
    for (AgentId a : members) {
        const float score = s.pop.personality[a].get(Trait::Conscientiousness) + s.modern.people[a].education;
        if (score > best_score) {
            best_score = score;
            best = a;
        }
    }
    return best;
}

std::int64_t coop_reserve(const WorldState& s, const std::vector<AgentId>& members) {
    std::int64_t payroll = 0;
    for (AgentId a : members) payroll += production_wage(s.modern.people[a].job, s.modern.people[a].education);
    return kStartCash + 4 * payroll;
}

// What is left in a cooperative's till above its reserve is shared equally among the members as taxed pay, less the
// share the members keep in the till.
void share_surplus(WorldState& s) {
    auto& m = s.modern;
    auto& r = R(s);
    for (std::size_t i = 0; i < m.establishments.size() && i < r.coop.size(); ++i) {
        Establishment& e = m.establishments[i];
        if (!r.coop[i] || !e.open()) continue;
        const std::vector<AgentId> members = coop_members(s, i);
        if (members.empty()) continue;
        const std::int64_t surplus = e.cash - coop_reserve(s, members);
        if (surplus <= 0) continue;
        const auto shared = std::llround(static_cast<double>(surplus) * (100 - s.cfg.modern.coop_reserve_pct) / 100.0);
        const std::int64_t each = shared / static_cast<std::int64_t>(members.size());
        if (each <= 0) continue;
        for (AgentId a : members) {
            e.cash -= each;
            pay_taxed_wage(s, a, each);
        }
        r.counters.coop_shares += each * static_cast<std::int64_t>(members.size());
    }
}

bool social_flat_vacant(const WorldState& s, const Lease& l) {
    return !l.live && regime_social_block(s, l.building) && residents(s, l.building, l.flat) == 0;
}

void let_social_flats(WorldState& s, const std::vector<AgentId>& seekers) {
    auto& m = s.modern;
    std::vector<std::uint8_t> moved(s.pop.size(), 0);
    std::size_t next = 0;
    for (std::size_t i = 0; i < m.leases.size(); ++i) {
        if (!social_flat_vacant(s, m.leases[i])) continue;
        while (next < seekers.size() && moved[seekers[next]]) ++next;
        if (next == seekers.size()) return;
        const AgentId a = seekers[next++];
        for (AgentId x : move_household(s, a, m.leases[i].building, m.leases[i].flat)) moved[x] = 1;
        sign_lease(s, i, a);
        ++R(s).counters.social_leases;
    }
}

// With no block under way and no flat to let, the town lays out a block for the seekers when the fund (the treasury
// with the fund off) holds its bill, on the lot nearest the market of the district where most of them live.
void commission_block(WorldState& s, const std::vector<AgentId>& seekers) {
    auto& r = R(s);
    if (!s.cfg.modern.housing || static_cast<int>(seekers.size()) < kApartmentSeekers) return;
    for (BuildingId b : r.social)
        if (const Building* block = s.world.building(b); block && !block->complete) return;
    if (std::ranges::any_of(s.modern.leases, [&](const Lease& l) { return social_flat_vacant(s, l); })) return;
    const std::int64_t bill = home_bill(s, BuildingKind::Apartment);
    const bool from_fund = regime_on(s, Switch::PublicFund);
    if ((from_fund ? r.fund : s.modern.town.treasury) < bill) return;
    std::vector<int> per_district(std::max<std::size_t>(1, s.modern.districts.size()), 0);
    for (AgentId a : seekers) ++per_district[std::min(district_index(s, a), per_district.size() - 1)];
    const auto most = static_cast<std::size_t>(std::ranges::max_element(per_district) - per_district.begin());
    const Building* market = most < s.modern.districts.size() ? s.world.building(s.modern.districts[most].market) : nullptr;
    const auto lot = housing_lot(s, market ? market->pos : s.world.plaza());
    if (!lot) return;
    const BuildingId id = s.world.add_building(BuildingKind::Apartment, *lot, kNoAgent, s.now());
    s.world.building(id)->complete = false;
    s.modern.spot_cache = ProductionSpotCache{};
    if (from_fund) {
        r.fund -= bill;
        r.counters.fund_out += bill;
        s.modern.town.treasury += bill;
    }
    r.social.push_back(id);
    ++r.counters.blocks_commissioned;
}

}  // namespace

bool regime_social_block(const WorldState& s, BuildingId b) { return std::ranges::find(R(s).social, b) != R(s).social.end(); }

bool is_coop(const WorldState& s, std::size_t establishment) {
    return establishment < R(s).coop.size() && R(s).coop[establishment] != 0;
}

std::vector<AgentId> coop_members(const WorldState& s, std::size_t establishment) {
    const Establishment& e = s.modern.establishments[establishment];
    std::vector<AgentId> out = workers_at(s, e.building, e.owner);
    if (e.owner != kNoAgent && e.owner < s.pop.size() && s.pop.alive[e.owner]) out.insert(out.begin(), e.owner);
    return out;
}

bool regime_takeover(WorldState& s, Establishment& e, Closure why) {
    if (!regime_on(s, Switch::Cooperatives) || !e.open() || (why != Closure::Died && why != Closure::MovedAway)) return false;
    const std::vector<AgentId> workers = workers_at(s, e.building, e.owner);
    const AgentId manager = choose_manager(s, workers);
    if (manager == kNoAgent) return false;
    auto& r = R(s);
    const auto index = static_cast<std::size_t>(&e - s.modern.establishments.data());
    if (r.coop.size() < s.modern.establishments.size()) r.coop.resize(s.modern.establishments.size(), 0);
    r.coop[index] = 1;
    ++r.counters.takeovers;
    const AgentId was = e.owner;
    e.owner = manager;
    Building* b = s.world.building(e.building);
    if (b) b->owner = manager;
    s.emit(SimEvent{s.now(), EventKind::JobChanged, manager, was, Resource::Count, 0, b ? b->pos : s.pop.pos[manager],
                    static_cast<std::uint32_t>(s.modern.people[manager].job),
                    std::format("the workers took over the {} as a cooperative; manager", b ? to_string(b->kind) : "workplace")});
    return true;
}

void regime_close_till(WorldState& s, Establishment& e) {
    const auto index = static_cast<std::size_t>(&e - s.modern.establishments.data());
    if (!is_coop(s, index) || e.cash <= 0) return;
    const std::vector<AgentId> members = coop_members(s, index);
    if (members.empty()) return;
    const std::int64_t each = e.cash / static_cast<std::int64_t>(members.size());
    for (AgentId a : members) s.modern.people[a].money += each;
    s.modern.town.treasury += e.cash - each * static_cast<std::int64_t>(members.size());
    e.cash = 0;
}

void regime_on_opened(WorldState& s, std::size_t establishment) {
    if (!regime_on(s, Switch::Cooperatives)) return;
    auto& r = R(s);
    if (r.coop.size() < s.modern.establishments.size()) r.coop.resize(s.modern.establishments.size(), 0);
    if (establishment >= r.coop.size() || r.coop[establishment]) return;
    r.coop[establishment] = 1;
    ++r.counters.coops_opened;
}

bool regime_on(const WorldState& s, Switch w) { return on_in_config(s, w); }

bool regime_any(const WorldState& s) {
    for (std::size_t i = 0; i < static_cast<std::size_t>(Switch::Count); ++i)
        if (regime_on(s, static_cast<Switch>(i))) return true;
    return false;
}

bool regime_hashed(const RegimeState& r) { return r.switches != 0 || r.fund != 0 || r.counters.regime_laws_passed > 0; }

bool informal_legal_now(const WorldState& s) { return R(s).started ? R(s).laws.informal_legal != 0 : s.cfg.modern.informal_legal; }
float audit_now(const WorldState& s) { return R(s).started ? R(s).laws.audit : s.cfg.modern.audit; }
float pay_band_now(const WorldState& s) { return R(s).started ? R(s).laws.pay_band : s.cfg.modern.pay_band; }
std::int64_t inheritance_cap_now(const WorldState& s) { return R(s).started ? R(s).laws.inheritance_cap : s.cfg.modern.inheritance_cap; }
std::int64_t guarantee_wage_now(const WorldState& s) { return R(s).started ? R(s).laws.guarantee_wage : s.cfg.modern.guarantee_wage; }
float dividend_share_now(const WorldState& s) { return R(s).started ? R(s).laws.dividend_share : s.cfg.modern.dividend_share; }

bool regime_law(LawKind k) { return k != LawKind::TaxRate && k != LawKind::Benefit && k < LawKind::Count; }

// Integer law values: pay band in tenths, inheritance cap in thousands, dividend share and audit in percent.
int law_value(const WorldState& s, LawKind k) {
    switch (k) {
        case LawKind::TaxRate: return s.modern.town.tax_pct;
        case LawKind::Benefit: return s.modern.town.benefit;
        case LawKind::PayBand: return static_cast<int>(std::lround(pay_band_now(s) * 10.0f));
        case LawKind::InheritanceCap: return static_cast<int>(inheritance_cap_now(s) / 1000);
        case LawKind::GuaranteeWage: return static_cast<int>(guarantee_wage_now(s));
        case LawKind::DividendShare: return static_cast<int>(std::lround(dividend_share_now(s) * 100.0f));
        case LawKind::InformalLegal: return informal_legal_now(s) ? 1 : 0;
        case LawKind::Audit: return static_cast<int>(std::lround(audit_now(s) * 100.0f));
        default: return 0;
    }
}

std::pair<int, int> law_bounds(LawKind k) {
    switch (k) {
        case LawKind::TaxRate: return {0, 40};
        case LawKind::Benefit: return {0, 100};
        case LawKind::PayBand: return {10, 100};
        case LawKind::InheritanceCap: return {1, 1000};
        case LawKind::GuaranteeWage: return {0, 200};
        case LawKind::DividendShare: return {0, 100};
        case LawKind::InformalLegal: return {0, 1};
        case LawKind::Audit: return {0, 100};
        default: return {0, 0};
    }
}

void law_apply(WorldState& s, LawKind k, int value) {
    const auto [lo, hi] = law_bounds(k);
    value = std::clamp(value, lo, hi);
    auto& t = s.modern.town;
    if (k == LawKind::TaxRate) { t.tax_pct = value; return; }
    if (k == LawKind::Benefit) { t.benefit = value; return; }
    start(s);
    auto& l = R(s).laws;
    switch (k) {
        case LawKind::PayBand: l.pay_band = static_cast<float>(value) / 10.0f; break;
        case LawKind::InheritanceCap: l.inheritance_cap = static_cast<std::int64_t>(value) * 1000; break;
        case LawKind::GuaranteeWage: l.guarantee_wage = value; break;
        case LawKind::DividendShare: l.dividend_share = static_cast<float>(value) / 100.0f; break;
        case LawKind::InformalLegal: l.informal_legal = static_cast<std::uint8_t>(value); break;
        case LawKind::Audit: l.audit = static_cast<float>(value) / 100.0f; break;
        default: return;
    }
    ++R(s).counters.regime_laws_passed;
}

bool law_offered(const WorldState& s, LawKind k) {
    if (!regime_law(k)) return k < LawKind::Count;
    if (s.cfg.modern.regime_locked) return false;
    switch (k) {
        case LawKind::PayBand: return regime_on(s, Switch::PayBand);
        case LawKind::InheritanceCap: return regime_on(s, Switch::InheritanceCap);
        case LawKind::GuaranteeWage: return regime_on(s, Switch::JobGuarantee);
        case LawKind::DividendShare: return regime_on(s, Switch::PublicFund);
        case LawKind::InformalLegal: return true;
        case LawKind::Audit: return s.cfg.modern.corruption;
        default: return false;
    }
}

std::int64_t regime_tax(const WorldState& s, std::int64_t gross) {
    const int flat = s.modern.town.tax_pct;
    if (!regime_on(s, Switch::TaxBrackets)) return gross * flat / 100;
    struct Bracket {
        std::int64_t from;
        int pct;
    };
    static constexpr Bracket kBrackets[] = {{0, 0}, {60, 15}, {100, 30}, {150, 45}};
    const int shift = flat - 15;
    double tax = 0.0;
    for (std::size_t i = 0; i < std::size(kBrackets); ++i) {
        const std::int64_t lo = kBrackets[i].from;
        const std::int64_t hi = i + 1 < std::size(kBrackets) ? kBrackets[i + 1].from : gross;
        if (gross <= lo) break;
        const int pct = kBrackets[i].pct == 0 ? 0 : std::clamp(kBrackets[i].pct + shift, 0, 100);
        tax += static_cast<double>(std::min(gross, hi) - lo) * pct / 100.0;
    }
    return std::min(gross, std::llround(tax));
}

void regime_to_public(WorldState& s, std::int64_t amount) {
    if (amount <= 0) return;
    if (regime_on(s, Switch::PublicFund)) {
        R(s).fund += amount;
        R(s).counters.fund_in += amount;
    } else {
        s.modern.town.treasury += amount;
    }
}

void regime_collect_tax(WorldState& s, std::int64_t tax) {
    if (tax <= 0) return;
    std::int64_t to_fund = 0;
    if (regime_on(s, Switch::PublicFund)) to_fund = std::llround(static_cast<double>(tax) * s.cfg.modern.fund_tax_share);
    s.modern.town.treasury += tax - to_fund;
    regime_to_public(s, to_fund);
}

std::int64_t regime_cap_estate(WorldState& s, std::int64_t estate) {
    if (!regime_on(s, Switch::InheritanceCap)) return 0;
    const std::int64_t above = estate - inheritance_cap_now(s);
    if (above <= 0) return 0;
    regime_to_public(s, above);
    R(s).counters.estate_capped += above;
    return above;
}

std::int64_t& market_purse(WorldState& s, AgentId shopkeeper) {
    return regime_on(s, Switch::PublicMarkets) ? s.modern.town.treasury : s.modern.people[shopkeeper].money;
}

std::int64_t market_cash(const WorldState& s, AgentId shopkeeper) {
    return regime_on(s, Switch::PublicMarkets) ? s.modern.town.treasury : s.modern.people[shopkeeper].money;
}

void regime_daily(WorldState& s) {
    if (!s.modern.active()) return;
    start(s);
    if (regime_on(s, Switch::PublicFund)) fund_daily(s);
    if (regime_on(s, Switch::Cooperatives)) share_surplus(s);
    if (regime_on(s, Switch::SocialHousing)) {
        let_social_flats(s, home_seekers_by_need(s));
        commission_block(s, home_seekers_by_need(s));
    }
}

std::uint64_t regime_hash(std::uint64_t h, const RegimeState& r) {
    auto add = [&](std::uint64_t v) {
        h ^= v;
        h *= 0x100000001B3ull;
    };
    auto bytes = [&](const auto& v) {
        const auto* p = reinterpret_cast<const unsigned char*>(&v);
        for (std::size_t i = 0; i < sizeof(v); ++i) add(p[i]);
    };
    add(r.started);
    add(r.switches);
    bytes(r.laws);
    add(static_cast<std::uint64_t>(r.fund));
    bytes(r.counters);
    add(r.coop.size());
    for (auto c : r.coop) add(c);
    add(r.social.size());
    for (auto b : r.social) add(b);
    return h;
}

nlohmann::json regime_json(const WorldState& s) {
    const auto& r = R(s);
    const auto& k = r.counters;
    nlohmann::json on = nlohmann::json::object();
    static constexpr const char* kNames[] = {"public_markets", "cooperatives", "job_guarantee", "pay_band", "tax_brackets",
                                             "inheritance_cap", "public_fund", "social_housing"};
    for (std::size_t i = 0; i < static_cast<std::size_t>(Switch::Count); ++i) on[kNames[i]] = regime_on(s, static_cast<Switch>(i));
    std::size_t coops = 0;
    for (auto c : r.coop) coops += c != 0;
    return {{"regime", s.cfg.modern.regime},
            {"locked", s.cfg.modern.regime_locked},
            {"switches", on},
            {"laws", {{"pay_band", pay_band_now(s)}, {"inheritance_cap", inheritance_cap_now(s)}, {"guarantee_wage", guarantee_wage_now(s)},
                      {"dividend_share", dividend_share_now(s)}, {"informal_legal", informal_legal_now(s)}, {"audit", audit_now(s)},
                      {"passed", k.regime_laws_passed}}},
            {"fund", {{"balance", r.fund}, {"in", k.fund_in}, {"out", k.fund_out}, {"return", k.fund_return}, {"dividends", k.dividends},
                      {"estate_capped", k.estate_capped}}},
            {"cooperatives", {{"count", coops}, {"takeovers", k.takeovers}, {"opened", k.coops_opened}, {"shares", k.coop_shares}}},
            {"job_guarantee", {{"shifts", k.guarantee_shifts}, {"paid", k.guarantee_paid}, {"unpaid", k.guarantee_unpaid}}},
            {"public_markets", {{"shop_wages", k.shop_wages}, {"utilities_paid", k.utilities_paid}, {"utilities_unpaid", k.utilities_unpaid},
                                {"restock_short", k.restock_short}}},
            {"social_housing", {{"blocks", r.social.size()}, {"commissioned", k.blocks_commissioned}, {"leases", k.social_leases},
                                {"rent", k.social_rent}}}};
}

}  // namespace ase
