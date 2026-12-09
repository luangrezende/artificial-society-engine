#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "actions/decision.hpp"
#include "core/types.hpp"
#include "modern/commerce.hpp"
#include "modern/regime.hpp"
#include "modern/economy.hpp"
#include "modern/establishments.hpp"
#include "modern/materials.hpp"
#include "modern/observe_cache.hpp"
#include "modern/vocab.hpp"

namespace ase {

struct WorldState;
struct EngineConfig;
class World;
class Rng;
struct HomeAssignment;
struct AgentObservation;
struct Validation;
struct Option;
namespace view {
struct CitizenInfo;
struct TownInfo;
}  // namespace view

// One person's place in the modern economy and culture. Money is whole reais.
struct Citizen {
    std::int64_t money = 0;
    std::int64_t earned = 0;  // lifetime pay before tax
    Occupation job = Occupation::None;
    std::uint8_t devices = 0;  // device_bit(Item) flags
    std::uint8_t shifts_today = 0;
    std::uint8_t voted = 0;  // kVotedElection, kVotedLaw
    float education = 0.0f;  // 0..1
    std::array<float, kCultureDims> culture{};
    std::array<float, kCultureDims> core{};  // family values inherited from the parents' own, which culture keeps returning to
    Faith faith = Faith::None;
    std::uint8_t sick_days = 0;    // days ill so far; 0 = well
    std::uint8_t immune_days = 0;  // days left of immunity after an illness
    std::array<std::uint16_t, 2> held{};  // brick, clay (see held_index)
    BuildingId workplace = kNoBuilding;  // the establishment a production job belongs to
    bool sick() const { return sick_days > 0; }
};
inline constexpr std::uint8_t kVotedElection = 1, kVotedLaw = 2;

struct LawProposal {
    bool open = false;
    LawKind kind = LawKind::Count;
    std::int32_t value = 0;
    AgentId proposer = kNoAgent;
    std::int32_t opened_day = 0;
    std::int32_t closes_day = 0;  // votes count until the end of this day
    std::uint16_t yes = 0, no = 0;
};

struct LawRecord {
    std::int32_t day = 0;
    LawKind kind = LawKind::Count;
    std::int32_t value = 0, previous = 0;
    AgentId proposer = kNoAgent;
    std::uint16_t yes = 0, no = 0;
    bool passed = false;
};

struct ElectionRecord {
    std::int32_t day = 0;
    AgentId winner = kNoAgent;
    AgentId incumbent = kNoAgent;
    std::uint16_t winner_votes = 0, turnout = 0, candidates = 0, electorate = 0;
};

struct Town {
    std::int64_t treasury = 0;
    std::int32_t tax_pct = 15;
    std::int32_t benefit = 0;  // per day to adults without pay or pension
    AgentId mayor = kNoAgent;
    std::int32_t election_day = 0;  // ballots are cast on this day and counted when it ends
    std::vector<AgentId> candidates;
    std::vector<std::uint16_t> tally;  // per candidate
    LawProposal proposal;
    std::vector<LawRecord> laws;
    std::vector<ElectionRecord> elections;
};

struct Market {
    std::int32_t food_price = 12, water_price = 3;  // retail, per unit
    std::int64_t day_sales = 0;
    std::array<std::int32_t, kTradedMaterials> material_price{}, cost_basis{};
    std::uint16_t brick_stock = 0;
};

// Money that enters from or leaves for the rest of the country; inside the village it only changes hands.
struct MoneyLedger {
    std::int64_t initial = 0, inflow = 0, outflow = 0;
    std::int64_t expected() const { return initial + inflow - outflow; }
};

struct ModernCounters {
    std::uint64_t shifts = 0, shifts_unpaid = 0, purchases = 0, sales = 0, items_bought = 0, calls = 0;
    std::uint64_t ballots = 0, law_ballots = 0, candidacies = 0, elections = 0, laws_proposed = 0, laws_passed = 0;
    std::uint64_t worship = 0, study = 0, doctor_visits = 0, leisure = 0, jobs_taken = 0, restocks = 0;
    std::int64_t wages_paid = 0, taxes = 0, benefits = 0, pensions = 0, imports = 0, exports = 0;
    std::uint64_t illnesses = 0, recoveries = 0, illness_deaths = 0, treated = 0, conversions = 0, faith_lost = 0;
    std::uint64_t departures = 0;
};

struct DaySample {
    std::int32_t day = 0;
    std::int64_t money_total = 0, treasury = 0, output = 0;
    std::int32_t employed = 0, adults = 0, tax_pct = 0, benefit = 0, food_price = 0;
    float gini = 0.0f;
    std::int32_t sick = 0, new_cases = 0, illness_deaths = 0, conversions = 0;
};

// A neighbourhood with its own market (stock and prices), clinic, school and church; district 0 is the town centre.
struct District {
    BuildingId market = kNoBuilding, clinic = kNoBuilding, school = kNoBuilding, church = kNoBuilding;
    std::int32_t food_price = 0, water_price = 0, food_target = 0, water_target = 0;
};

// The town seen from above once a day: how money is spread, and births and deaths so far.
struct MacroSample {
    std::int32_t day = 0, alive = 0, adults = 0, employed = 0, food_price = 0, water_price = 0;
    float gini = 0.0f, top1_share = 0.0f, top01_share = 0.0f;
    std::int64_t money_total = 0, median_money = 0, rich_money = 0;
    std::int32_t rich_alive = 0, rich_left = 0;
    std::uint64_t births = 0, deaths = 0, departures = 0;
};

// Retail material prices once a day, and the units that reached the market stock; observation only, never hashed.
struct MaterialDay {
    std::int32_t day = 0;
    std::array<std::int32_t, kTradedMaterials> price{};
};
struct MaterialFlow {
    std::array<std::int64_t, kTradedMaterials> local{}, imported{};
};

// One row per flat of every finished block: the rent fixed when the block was finished, and while `live` the tenant
// who pays it.
struct Lease {
    BuildingId building = kNoBuilding;
    std::uint8_t flat = 0;
    AgentId tenant = kNoAgent;
    std::int64_t rent = 0;
    std::int32_t since_day = 0;
    std::int32_t unpaid_days = 0;
    bool live = false;
};
// Observation only; saved, and folded into modern_hash only when one of them is non-zero.
struct HousingCounters {
    std::uint64_t blocks_built = 0, leases_signed = 0, evictions = 0;
    std::int64_t rent_paid = 0;
    std::int32_t home_seekers_peak = 0;
};
// Observation only, never hashed; saved byte for byte, so the layout has no padding.
struct HousingDay {
    std::int32_t day = 0;
    std::array<std::int32_t, 4> homes{};  // finished, in kHomeKinds order
    std::int32_t capacity = 0, residents = 0, over_capacity = 0, homeless = 0, home_seekers = 0, flats = 0, flats_let = 0;
    double mean_rent = 0.0;
};
static_assert(sizeof(HousingDay) == 12 * sizeof(std::int32_t) + sizeof(double));

struct ModernSystem {
    bool enabled = false;
    std::vector<Citizen> people;  // empty unless enabled
    Town town;
    Market market;
    MoneyLedger ledger;
    MaterialLedger materials;
    std::vector<Establishment> establishments;
    mutable ProductionSpotCache spot_cache;
    ModernCounters counters;
    std::vector<DaySample> days;
    std::vector<MacroSample> macro;  // every day of the run
    std::vector<MaterialDay> material_days;
    MaterialFlow material_flow;
    std::vector<std::pair<BuildingId, std::uint16_t>> site_brick;  // brick delivered to unfinished sites, by building
    // House Builds refused for want of a street lot: the last five closed days, newest first, and the running day.
    std::array<std::uint16_t, 5> lot_refusal_days{};
    std::uint16_t lot_refusals_today = 0;
    std::int32_t lot_extensions_owed = 0;  // street tiles still due: one per refusal, at least the daily need
    std::vector<Lease> leases;
    HousingCounters housing;
    std::vector<HousingDay> housing_days;  // one per day of the run
    std::vector<AgentId> rich;       // who started with modern.rich_money
    std::vector<District> districts;
    EconomyState economy;
    CommerceState commerce;
    RegimeState regime;
    mutable std::vector<std::uint16_t> district_of_home;  // cache by BuildingId, rebuilt on demand
    mutable ObserveCache observe;
    BuildingId market_id = kNoBuilding, town_hall = kNoBuilding, clinic = kNoBuilding, school = kNoBuilding, church = kNoBuilding;
    std::int64_t day_output = 0;  // pay and sales of the running day
    std::int32_t day_cases = 0, day_illness_deaths = 0, day_conversions = 0;  // of the running day

    bool active() const { return enabled; }
    int lot_refusals_recent() const {
        int n = lot_refusals_today;
        for (auto v : lot_refusal_days) n += v;
        return n;
    }
    void close_lot_refusal_day() {
        for (std::size_t i = lot_refusal_days.size() - 1; i > 0; --i) lot_refusal_days[i] = lot_refusal_days[i - 1];
        lot_refusal_days[0] = lot_refusals_today;
        lot_refusals_today = 0;
    }
    Citizen& of(AgentId a) { return people[a]; }
    const Citizen& of(AgentId a) const { return people[a]; }
};

// What one agent sees of the modern village; filled by observe() only in the modern scenario.
struct ModernContact {
    AgentId id = kNoAgent;
    std::string name;
    float affinity = 0.0f, trust = 0.0f;
};
// Someone close by for a street sale of food or water, and the price that would be asked.
struct StreetPeer {
    AgentId id = kNoAgent;
    int distance = 0;
    std::uint16_t food = 0, water = 0;  // units to spare (seller) or 1 when they look hungry / thirsty (buyer)
    int ask_food = 0, ask_water = 0;
};
struct ModernView {
    bool on = false;
    Occupation job = Occupation::None;
    std::int64_t money = 0;
    std::int64_t spendable = 0;  // for a minor, the family account counts at the market
    std::uint8_t devices = 0;
    float education = 0.0f;
    std::array<float, kCultureDims> culture{};
    Faith faith = Faith::None;
    int sick_days = 0;  // 0 = well
    int shifts_left = 0;
    bool work_hours = false;
    bool can_work = false;       // a shift is possible now (job or a vacancy, place reachable, equipment)
    Occupation vacancy = Occupation::None;  // the job an unemployed adult would take by working
    int market_distance = -1, town_hall_distance = -1, clinic_distance = -1, school_distance = -1, church_distance = -1;
    int districts = 1;  // neighbourhoods in the town; with several, the ballot is cast at the local school
    bool market_open = false;  // someone runs the market
    std::vector<StreetPeer> street_sellers, street_buyers;
    int food_price = 0, water_price = 0, market_food = 0, market_water = 0, sell_price = 0;
    std::array<int, kItemCount> item_price{};
    bool doctor_on_duty = false, teacher_on_duty = false;
    AgentId mayor = kNoAgent;
    std::string mayor_name;
    bool is_mayor = false;
    std::int64_t treasury = 0;
    int tax_pct = 0, benefit = 0;
    std::array<int, kLawKindCount> law_now{};  // current value of every law
    std::uint16_t laws_offered = 0;            // bit per LawKind the mayor may put to the vote
    std::int64_t own_wage = 0, wage_floor = 0;  // one shift's base pay, and the lowest base wage in town (the band's floor)
    std::int64_t fund = 0;                       // filled for the mayor
    std::int64_t guarantee_raise_year = 0;       // a year of 10 more per public worker's shift; filled for the mayor
    bool graft_found_this_term = false;          // filled for the mayor
    int election_day = 0;
    bool campaign_open = false, election_today = false, is_candidate = false, voted = false;
    std::vector<ModernContact> candidates;
    LawProposal proposal;
    bool law_voted = false;
    std::vector<ModernContact> contacts;  // people one can phone
    std::array<int, kTradedMaterials> material_price{}, material_base{};
    // In kEnterpriseKinds order.
    std::array<bool, kEnterpriseKinds.size()> can_open{};  // the world would let `a` start one now
    std::array<std::int64_t, kEnterpriseKinds.size()> open_bill{};
    std::array<int, kEnterpriseKinds.size()> sites_started{}, open_count{};  // unfinished owned sites, open establishments
    // Per good, the nearest open seller within kServiceReach of home (-1 none) and its served_yesterday / serves.
    std::array<int, kGoodCount> service_distance{-1, -1, -1, -1};
    std::array<float, kGoodCount> service_load{};
    // Per good, the nearest open seller with stock from where `a` stands (-1 none) and its price.
    std::array<int, kGoodCount> seller_distance{-1, -1, -1, -1};
    std::array<int, kGoodCount> price{};
    int bread = 0, clothes = 100, household = 100;  // bread carried; condition of clothes and household goods
    std::int64_t spare_money = 0;                     // money above the living reserve
    std::array<std::int64_t, 4> home_bill{};  // in kHomeKinds order
    std::array<bool, 4> can_build_home{};     // money with the living reserve, a street lot, the kind allowed, no home site already
    BuildingKind home_choice = BuildingKind::House;
    bool crowded = false;  // home_crowded
};

// Scenario.
bool modern_scenario(const EngineConfig& cfg);
// Household sizes and roles for n founders; the world and the population follow the same plan.
std::vector<int> modern_households(int n);
// One neighbourhood per ~250 founders; a village of up to 300 stays one.
int modern_district_count(int n);
void modern_generate(World& world, const EngineConfig& cfg, Rng& rng, HomeAssignment& homes);
void modern_populate(WorldState& s);
void modern_init(WorldState& s);  // after populate and homes; before the ledgers start

// Life.
void modern_daily(WorldState& s);
void modern_arrivals(WorldState& s);    // people who come from outside to live in the village
void modern_departures(WorldState& s);  // hungry households with no money for food move away
void modern_on_birth(WorldState& s, AgentId child, AgentId mother, AgentId father);
void modern_on_death(WorldState& s, AgentId a);
// A face-to-face talk can also pass an illness on; a phone call cannot.
void modern_conversation(WorldState& s, AgentId speaker, AgentId listener, float weight, bool in_person = true);
// One tick out in the weather; `exposure` from 0 to 1 sets the chance of catching a chill.
void modern_exposure(WorldState& s, AgentId a, float exposure);
bool modern_has(const WorldState& s, AgentId a, Item item);
// Water from the home tap: the village network brings it in from outside.
bool modern_tap_at(const WorldState& s, AgentId a);

// Actions.
bool modern_action(ActionType t);
Validation modern_validate(const WorldState& s, AgentId a, const Decision& d);
// Destination of the action; false = performs where the agent stands.
bool modern_destination(const WorldState& s, AgentId a, const Decision& d, Vec2i& dest);
int modern_duration(ActionType t);
void modern_complete(WorldState& s, AgentId a);

// Cognition.
void modern_observe(const WorldState& s, AgentId a, ModernView& v);
void modern_affordances(const AgentObservation& o, std::vector<ActionType>& out);
std::string modern_hint(ActionType t, const AgentObservation& o);
std::string modern_prompt(const AgentObservation& o);
// Appends the schema variants of a modern action (buy has two shapes).
void modern_schema(ActionType t, const AgentObservation& o, nlohmann::ordered_json& variants);
void modern_options(const AgentObservation& o, ActionType t, std::vector<Option>& out);

// Persistence and reporting.
std::string modern_to_blob(const ModernSystem& m);
void modern_from_blob(const std::string& blob, ModernSystem& m);
std::uint64_t modern_hash(const ModernSystem& m);
bool modern_money_ok(const WorldState& s);
std::int64_t modern_money_total(const WorldState& s);
nlohmann::json modern_json(const WorldState& s);
std::string modern_text(const WorldState& s);
std::string modern_agent_text(const WorldState& s, AgentId a);
void modern_citizen(const WorldState& s, AgentId a, view::CitizenInfo& out);
void modern_town(const WorldState& s, view::TownInfo& out);

}  // namespace ase
