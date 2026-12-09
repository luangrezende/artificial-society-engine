#pragma once

#include <cstdint>

#include <nlohmann/json_fwd.hpp>
#include <utility>
#include <vector>

#include "core/types.hpp"
#include "modern/vocab.hpp"

namespace ase {

struct WorldState;
struct Establishment;
enum class Closure : std::uint8_t;

// The regime's switches (S8, laws over the regime, is always on).
enum class Switch : std::uint8_t { PublicMarkets, Cooperatives, JobGuarantee, PayBand, TaxBrackets, InheritanceCap, PublicFund, SocialHousing, Count };

// Parameters the town's laws can move; set from config the first day.
struct RegimeLaws {
    float pay_band = 0.0f, audit = 0.0f, dividend_share = 0.0f;
    std::uint8_t informal_legal = 1, pad[3]{};
    std::int64_t inheritance_cap = 0, guarantee_wage = 0;
};
static_assert(sizeof(RegimeLaws) == 32);

struct RegimeCounters {
    std::int64_t fund_in = 0, fund_out = 0, fund_return = 0, dividends = 0, estate_capped = 0;
    std::int64_t coop_shares = 0, guarantee_paid = 0, social_rent = 0, shop_wages = 0, utilities_paid = 0;
    std::uint64_t takeovers = 0, coops_opened = 0, guarantee_shifts = 0, guarantee_unpaid = 0, blocks_commissioned = 0;
    std::uint64_t social_leases = 0, regime_laws_passed = 0, utilities_unpaid = 0, restock_short = 0;
};

struct RegimeState {
    bool started = false;
    std::uint8_t switches = 0;  // bit per Switch, from config at start
    RegimeLaws laws;
    std::int64_t fund = 0;
    RegimeCounters counters;
    std::vector<std::uint8_t> coop;      // by establishment index: 1 = belongs to its workers
    std::vector<BuildingId> social;      // blocks the town built and lets by need
};

bool regime_on(const WorldState& s, Switch w);
bool regime_any(const WorldState& s);
// Whether the regime adds to the state hash: a switch is on, the fund holds money or a regime law passed.
bool regime_hashed(const RegimeState& r);

bool informal_legal_now(const WorldState& s);
float audit_now(const WorldState& s);
float pay_band_now(const WorldState& s);
std::int64_t inheritance_cap_now(const WorldState& s);
std::int64_t guarantee_wage_now(const WorldState& s);
float dividend_share_now(const WorldState& s);

int law_value(const WorldState& s, LawKind k);
void law_apply(WorldState& s, LawKind k, int value);
std::pair<int, int> law_bounds(LawKind k);
bool law_offered(const WorldState& s, LawKind k);
bool regime_law(LawKind k);

// Tax on one pay: the flat rate, or with brackets 0 % up to 60, 15 % to 100, 30 % to 150 and 45 % above, each non-zero
// bracket moved by the tax law's distance from 15 %.
std::int64_t regime_tax(const WorldState& s, std::int64_t gross);
// Puts a collected tax in the treasury, and with the fund on its share in the fund.
void regime_collect_tax(WorldState& s, std::int64_t tax);
// Takes the part of an estate above the inheritance cap into the fund (the treasury with the fund off); returns it.
std::int64_t regime_cap_estate(WorldState& s, std::int64_t estate);
// Money paid into the fund, else the treasury.
void regime_to_public(WorldState& s, std::int64_t amount);

// Where a market's takings go and its purchases come from: the treasury with public markets, else the shopkeeper.
std::int64_t& market_purse(WorldState& s, AgentId shopkeeper);
std::int64_t market_cash(const WorldState& s, AgentId shopkeeper);

// A wage paid inside the town under the pay band: at least the lowest base wage paid in the town, at most the band times
// it. Unchanged with the band off.
std::int64_t regulated_wage(const WorldState& s, std::int64_t gross);

// Cooperatives: an establishment whose owner died or moved away passes to its workers, managed by one of them; false
// (it closes as before) with the switch off, another reason, or nobody working there.
bool regime_takeover(WorldState& s, Establishment& e, Closure why);
// Marks an establishment that just opened as a cooperative when the switch is on.
void regime_on_opened(WorldState& s, std::size_t establishment);
bool is_coop(const WorldState& s, std::size_t establishment);
// A cooperative that closes pays its till out equally to its living members (the odd remainder to the treasury).
void regime_close_till(WorldState& s, Establishment& e);
// Its manager and the workers whose workplace it is, alive, lowest id first.
std::vector<AgentId> coop_members(const WorldState& s, std::size_t establishment);

// Social housing: blocks the town commissions and lets by need, at social_rent_pct of the household's pay.
bool regime_social_block(const WorldState& s, BuildingId b);
// A day's pay of a person and a partner in the same home: two shifts of each wage, else a pension or the benefit.
std::int64_t household_pay(const WorldState& s, AgentId a);
std::int64_t social_rent(const WorldState& s, AgentId tenant);
// Home seekers, neediest first: homeless before crowded, then lowest household pay, then id.
std::vector<AgentId> home_seekers_by_need(const WorldState& s);

void regime_daily(WorldState& s);
std::uint64_t regime_hash(std::uint64_t h, const RegimeState& r);
nlohmann::json regime_json(const WorldState& s);

}  // namespace ase
