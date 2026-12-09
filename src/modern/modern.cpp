#include "modern/modern.hpp"

#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>
#include <tuple>
#include <format>
#include <limits>
#include <span>
#include <stdexcept>
#include <type_traits>

#include <nlohmann/json.hpp>

#include "ase/world_view.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "actions/actions.hpp"
#include "brain/mind.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

constexpr int kShiftTicks = 24;
constexpr int kShiftsPerDay = 2;
constexpr int kWorkFromHour = 7, kWorkUntilHour = 18;  // a shift may start in these hours
constexpr int kMarketFoodTarget = 80, kMarketWaterTarget = 30;
constexpr float kRetireAge = 65.0f;
constexpr int kFieldReach = 6;
constexpr std::size_t kMaxCandidates = 4;
constexpr std::size_t kMaxContacts = 5;
constexpr std::size_t kDaySamples = 120;
constexpr int kMaxTax = 40, kMaxBenefit = 100;

using Json = nlohmann::ordered_json;

ModernSystem& M(WorldState& s) { return s.modern; }
const ModernSystem& M(const WorldState& s) { return s.modern; }

int years_to_days(const WorldState& s, float years) {
    return std::max(1, static_cast<int>(std::lround(years * std::max(0.01f, s.cfg.life.days_per_year))));
}

std::int64_t base_wage(Occupation o) {
    switch (o) {
        case Occupation::Doctor: return 140;
        case Occupation::Teacher: return 95;
        case Occupation::Builder: return 85;
        case Occupation::Remote: return 160;
        default: return 0;
    }
}

bool paid_by_town(Occupation o) { return o == Occupation::Doctor || o == Occupation::Teacher || o == Occupation::Builder; }

// With public markets the shopkeeper is a town employee on a wage.
std::int64_t job_base_wage(const WorldState& s, Occupation o) {
    if (o == Occupation::Shopkeeper && regime_on(s, Switch::PublicMarkets)) return s.cfg.modern.shop_wage;
    if (o == Occupation::PublicWorker) return guarantee_wage_now(s);
    return base_wage(o);
}

bool town_pays(const WorldState& s, Occupation o) {
    return paid_by_town(o) || o == Occupation::PublicWorker || (o == Occupation::Shopkeeper && regime_on(s, Switch::PublicMarkets));
}

int item_price(Item i) {
    switch (i) {
        case Item::Phone: return 800;
        case Item::Computer: return 2500;
        case Item::Car: return 15000;
        case Item::Count: break;
    }
    return 0;
}

Vec2i building_pos(const WorldState& s, BuildingId id) {
    const Building* b = s.world.building(id);
    return b ? b->pos : Vec2i{};
}

int distance_to(const WorldState& s, AgentId a, BuildingId id) {
    return id == kNoBuilding ? -1 : chebyshev(s.pop.pos[a], building_pos(s, id));
}

bool adult(const WorldState& s, AgentId a) { return s.pop.stage(a) >= LifeStage::Adult; }

bool at_building(const WorldState& s, AgentId a, BuildingId id) {
    return id != kNoBuilding && chebyshev(s.pop.pos[a], building_pos(s, id)) <= 1;
}

}  // namespace

std::size_t district_index(const WorldState& s, AgentId a) {
    const auto& m = M(s);
    if (m.districts.size() <= 1) return 0;
    auto nearest = [&](Vec2i p) {
        std::size_t best = 0;
        int best_distance = std::numeric_limits<int>::max();
        for (std::size_t d = 0; d < m.districts.size(); ++d)
            if (const int dist = chebyshev(p, building_pos(s, m.districts[d].market)); dist < best_distance) {
                best_distance = dist;
                best = d;
            }
        return best;
    };
    const BuildingId h = s.pop.home[a];
    if (h == kNoBuilding) return nearest(s.pop.pos[a]);
    constexpr std::uint16_t kUnknown = 0xFFFF;
    auto& cache = m.district_of_home;
    if (cache.size() <= h) cache.resize(static_cast<std::size_t>(h) + 1, kUnknown);
    if (cache[h] == kUnknown) cache[h] = static_cast<std::uint16_t>(nearest(building_pos(s, h)));
    return cache[h];
}

const District& district_of(const WorldState& s, AgentId a) { return M(s).districts[district_index(s, a)]; }

AgentId holder_at(const WorldState& s, Occupation job, std::size_t district) {
    const auto& m = M(s);
    const bool one = m.districts.size() <= 1;
    if (auto& c = m.observe; c.on) {
        const std::size_t nd = std::max<std::size_t>(1, m.districts.size());
        if (!c.holders) {
            c.holders = true;
            c.first_holder.assign(kOccupationCount, kNoAgent);
            c.first_holder_in.assign(kOccupationCount * nd, kNoAgent);
            for (AgentId a = 0; a < s.pop.size(); ++a) {
                if (!s.pop.alive[a]) continue;
                const auto j = static_cast<std::size_t>(m.people[a].job);
                if (j >= kOccupationCount) continue;
                if (c.first_holder[j] == kNoAgent) c.first_holder[j] = a;
                if (!one) {
                    AgentId& first = c.first_holder_in[j * nd + district_index(s, a)];
                    if (first == kNoAgent) first = a;
                }
            }
        }
        const auto j = static_cast<std::size_t>(job);
        if (j >= kOccupationCount) return kNoAgent;
        if (one) return c.first_holder[j];
        return district < nd ? c.first_holder_in[j * nd + district] : kNoAgent;
    }
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && m.people[a].job == job && (one || district_index(s, a) == district)) return a;
    return kNoAgent;
}

AgentId holder(const WorldState& s, Occupation job) { return holder_at(s, job, 0); }

namespace {

// Someone of that occupation is in the middle of a shift at the building.
bool on_duty(const WorldState& s, Occupation job, BuildingId where) {
    const auto& m = M(s);
    if (auto& c = m.observe; c.on) {
        if (!c.duty) {
            c.duty = true;
            c.performing.assign(kOccupationCount, {});
            for (AgentId a = 0; a < s.pop.size(); ++a) {
                const auto& st = s.pop.action[a];
                const auto j = static_cast<std::size_t>(m.people[a].job);
                if (s.pop.alive[a] && j < kOccupationCount && st.type == ActionType::Work && st.phase == ActionPhase::Perform)
                    c.performing[j].push_back(a);
            }
        }
        const auto j = static_cast<std::size_t>(job);
        if (j >= kOccupationCount) return false;
        for (AgentId a : c.performing[j])
            if (at_building(s, a, where)) return true;
        return false;
    }
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a] || m.people[a].job != job) continue;
        const auto& st = s.pop.action[a];
        if (st.type == ActionType::Work && st.phase == ActionPhase::Perform && at_building(s, a, where)) return true;
    }
    return false;
}

bool work_hours(const WorldState& s) {
    const int h = s.world.clock.hour();
    return h >= kWorkFromHour && h <= kWorkUntilHour;
}

bool campaign_open(const WorldState& s) {
    const int day = s.world.clock.day();
    const int e = M(s).town.election_day;
    return day < e && day >= e - years_to_days(s, s.cfg.modern.campaign_years);
}

bool election_today(const WorldState& s) { return s.world.clock.day() == M(s).town.election_day; }

// The job an unemployed adult takes by turning up to work: essential services first, then a free slot in a production
// building, then remote work for those equipped and trained for it, the fields for everyone else.
bool guarantee_beats_farming(const WorldState& s, AgentId a);

// A cheap test, once per tick, that some open establishment has a job unfilled and cash for at least the lowest wage
// of it; false means free_slot would find nothing for anyone.
bool any_free_slot(const WorldState& s) {
    const auto& m = M(s);
    const auto tick = static_cast<std::int64_t>(s.now());
    if (m.economy.slot_tick == tick) return m.economy.slot_any;
    m.economy.slot_tick = tick;
    std::vector<int> working(s.world.buildings().size(), 0);
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const BuildingId w = m.people[a].workplace;
        if (!s.pop.alive[a] || w >= working.size()) continue;
        if (m.people[a].job == row_of(s.world.buildings()[w].kind).jobs.occupation) ++working[w];
    }
    m.economy.slot_any = std::ranges::any_of(m.establishments, [&](const Establishment& e) {
        const Building* b = s.world.building(e.building);
        if (!e.open() || !b) return false;
        const JobSlots& jobs = row_of(b->kind).jobs;
        return jobs.count > 0 && working[e.building] < jobs.count && e.cash >= regulated_wage(s, production_wage(jobs.occupation, 0.0f));
    });
    return m.economy.slot_any;
}

Occupation vacancy_for(const WorldState& s, AgentId a, bool guarantee = true, bool slots = true) {
    const auto& c = M(s).people[a];
    const std::size_t d = district_index(s, a);
    if (holder_at(s, Occupation::Shopkeeper, d) == kNoAgent) return Occupation::Shopkeeper;
    if (holder_at(s, Occupation::Doctor, d) == kNoAgent && c.education >= 0.6f) return Occupation::Doctor;
    if (holder_at(s, Occupation::Teacher, d) == kNoAgent && c.education >= 0.5f) return Occupation::Teacher;
    if (holder_at(s, Occupation::Builder, d) == kNoAgent) return Occupation::Builder;
    if (slots)
        if (const auto slot = free_slot(s, a)) return slot->first;
    if ((c.devices & device_bit(Item::Computer)) && c.education >= 0.5f) return Occupation::Remote;
    if (guarantee && regime_on(s, Switch::JobGuarantee) && M(s).town.treasury >= guarantee_wage_now(s) && guarantee_beats_farming(s, a))
        return Occupation::PublicWorker;
    return Occupation::Farmer;
}

// Public work is taken when its pay after tax is at least what a shift in the fields would bring at the outside price.
bool guarantee_beats_farming(const WorldState& s, AgentId a) {
    const std::int64_t wage = guarantee_wage_now(s);
    const double field = (5.0 + 5.0 * s.pop.skills[a].gather[idx(Resource::Food)]) * outside_cost(s, Resource::Food);
    return static_cast<double>(wage - regime_tax(s, wage)) >= field;
}

std::optional<Vec2i> field_near(const WorldState& s, Vec2i from) {
    std::optional<Vec2i> best;
    int best_d = 1 << 30;
    const int r = 24;
    for (int y = from.y - r; y <= from.y + r; ++y)
        for (int x = from.x - r; x <= from.x + r; ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (!s.world.in_bounds(p)) continue;
            const Tile& t = s.world.at(p);
            if (t.terrain != Terrain::Field || t.amount < 2) continue;
            const int d = chebyshev(p, from);
            if (d < best_d) { best_d = d; best = p; }
        }
    return best;
}

std::optional<Vec2i> track_near(const WorldState& s, Vec2i from) {
    std::optional<Vec2i> best;
    int best_d = 1 << 30;
    const int r = 16;
    for (int y = from.y - r; y <= from.y + r; ++y)
        for (int x = from.x - r; x <= from.x + r; ++x) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (!s.world.in_bounds(p) || s.world.at(p).road != kTrack || !pavable(s, p)) continue;
            const int d = chebyshev(p, from);
            if (d < best_d) { best_d = d; best = p; }
        }
    return best;
}

}  // namespace

Building* market(WorldState& s) { return s.world.building(M(s).market_id); }
const Building* market(const WorldState& s) { return s.world.building(M(s).market_id); }
Building* market_of(WorldState& s, AgentId a) { return s.world.building(district_of(s, a).market); }
const Building* market_of(const WorldState& s, AgentId a) { return s.world.building(district_of(s, a).market); }

int wholesale(const WorldState& s, int retail) { return std::max(1, retail * s.cfg.modern.wholesale_pct / 100); }

float normal(Rng& rng, float mean, float sd) {
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i) sum += rng.unit();
    return mean + sd * (sum - 2.0f) * 1.7320508f;
}

std::array<float, kCultureDims> outside_culture(Rng& rng, float age) {
    std::array<float, kCultureDims> v{};
    v[static_cast<std::size_t>(CultureDim::Religiosity)] = std::clamp(normal(rng, 0.6f, 0.2f), 0.0f, 1.0f);
    v[static_cast<std::size_t>(CultureDim::Tradition)] = std::clamp(normal(rng, 0.35f + 0.006f * age, 0.15f), 0.0f, 1.0f);
    v[static_cast<std::size_t>(CultureDim::Collectivism)] = std::clamp(normal(rng, 0.5f, 0.2f), 0.0f, 1.0f);
    v[static_cast<std::size_t>(CultureDim::Technology)] = std::clamp(normal(rng, 0.95f - 0.008f * age, 0.12f), 0.0f, 1.0f);
    return v;
}

Faith census_faith(Rng& rng) {
    float u = rng.unit();
    for (std::size_t i = 1; i < kFaithCount; ++i) {
        if (u < kFaithShares[i]) return static_cast<Faith>(i);
        u -= kFaithShares[i];
    }
    return Faith::Catholic;
}

namespace {

// Pay from outside the village; taxed like any income.
void earn(WorldState& s, AgentId a, std::int64_t gross, bool from_outside, bool taxed) {
    auto& m = M(s);
    const std::int64_t tax = taxed ? regime_tax(s, gross) : 0;
    if (from_outside) m.ledger.inflow += gross;
    m.people[a].money += gross - tax;
    m.people[a].earned += gross;
    regime_collect_tax(s, tax);
    m.counters.taxes += tax;
    m.counters.wages_paid += gross;
    m.day_output += gross;
}

std::string money_str(std::int64_t v) { return std::format("R${}", v); }

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

bool susceptible(const Citizen& c) { return !c.sick() && c.immune_days == 0; }

void fall_ill(WorldState& s, AgentId a, AgentId from, const char* how) {
    auto& m = M(s);
    m.people[a].sick_days = 1;
    ++m.counters.illnesses;
    ++m.day_cases;
    s.emit(SimEvent{s.now(), EventKind::FellIll, a, from, Resource::Count, 0, s.pop.pos[a], 0, how});
}

void get_well(WorldState& s, AgentId a, const char* how) {
    auto& m = M(s);
    auto& c = m.people[a];
    c.sick_days = 0;
    c.immune_days = static_cast<std::uint8_t>(std::clamp(s.cfg.modern.disease_immunity_days, 0, 250));
    ++m.counters.recoveries;
    s.emit(SimEvent{s.now(), EventKind::Recovered, a, kNoAgent, Resource::Count, 0, s.pop.pos[a], 0, how});
}

// Where outside influence leads, leaving religion included: the 2022 census shares (other religions left out).
constexpr std::array<float, kFaithCount> kOutsideFaith = {0.093f, 0.567f, 0.269f, 0.018f, 0.010f};

void change_faith(WorldState& s, AgentId a, AgentId from, Faith to) {
    auto& m = M(s);
    m.people[a].faith = to;
    if (to == Faith::None) ++m.counters.faith_lost;
    else ++m.counters.conversions;
    ++m.day_conversions;
    s.emit(SimEvent{s.now(), EventKind::Converted, a, from, Resource::Count, 0, s.pop.pos[a], static_cast<std::uint32_t>(to),
                    std::string(faith_name(to))});
}

// The illness runs its course once a day: damage, recovery, spread at home, and new arrivals from outside.
void disease_day(WorldState& s) {
    auto& m = M(s);
    const auto& cfg = s.cfg.modern;
    auto& pop = s.pop;
    Rng rng(mix_seed(s.cfg.simulation.seed, 0xD15E), s.now());
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a]) continue;
        auto& c = m.people[a];
        if (c.immune_days > 0 && !c.sick()) --c.immune_days;
        if (!c.sick()) continue;
        c.sick_days = static_cast<std::uint8_t>(std::min(250, c.sick_days + 1));
        const auto stage = pop.stage(a);
        const float frail = stage == LifeStage::Elder ? 1.6f : stage == LifeStage::Adult ? 1.0f : 1.25f;
        pop.health[a] -= cfg.disease_damage * frail;
        pop.needs[a].fatigue = std::min(100.0f, pop.needs[a].fatigue + 15.0f);
        pop.emotions[a].fear = std::min(1.0f, pop.emotions[a].fear + 0.1f);
        if (pop.health[a] <= 0.0f) {
            ++m.counters.illness_deaths;
            ++m.day_illness_deaths;
            die(s, a, Resource::Count, "illness");
            continue;
        }
        if (c.sick_days > 2 && rng.chance(cfg.disease_recovery)) get_well(s, a, "got well");
    }
    std::vector<AgentId> ill;
    for (AgentId a = 0; a < pop.size(); ++a)
        if (pop.alive[a] && m.people[a].sick()) ill.push_back(a);
    for (AgentId a : ill)
        for (AgentId b = 0; b < pop.size(); ++b)
            if (b != a && pop.alive[b] && pop.home[b] != kNoBuilding && pop.home[b] == pop.home[a] && pop.flat[b] == pop.flat[a] && susceptible(m.people[b]) &&
                rng.chance(cfg.disease_household))
                fall_ill(s, b, a, "caught it at home");
    if (rng.chance(cfg.disease_arrival)) {
        std::vector<AgentId> open;
        for (AgentId a = 0; a < pop.size(); ++a)
            if (pop.alive[a] && susceptible(m.people[a])) open.push_back(a);
        if (!open.empty()) fall_ill(s, open[rng.below(static_cast<std::uint32_t>(open.size()))], kNoAgent, "caught it outside the village");
    }
}

// Deaths in the first year come mostly from conditions around birth, not from contagion; one yearly hazard stands for them.
void first_year_deaths(WorldState& s) {
    auto& m = M(s);
    const float daily = std::min(1.0f, s.cfg.modern.infant_death / std::max(0.01f, s.cfg.life.days_per_year));
    const auto year = static_cast<Tick>(std::lround(kTicksPerDay * std::max(0.01f, s.cfg.life.days_per_year)));
    Rng rng(mix_seed(s.cfg.simulation.seed, 0x1AFA), s.now());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        const Tick born = s.pop.born_at[a];
        // Born in (now - one year, now]: every baby meets the end of a day this many times in its first year.
        if (!s.pop.alive[a] || born == kNever || born >= s.now() || s.now() - born > year || !rng.chance(daily)) continue;
        ++m.counters.illness_deaths;
        ++m.day_illness_deaths;
        die(s, a, Resource::Count, "illness in the first year");
    }
}

void sample_day(WorldState& s) {
    auto& m = M(s);
    DaySample d;
    d.day = s.world.clock.day();
    std::vector<double> wealth;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a]) continue;
        d.money_total += m.people[a].money;
        if (adult(s, a)) {
            ++d.adults;
            wealth.push_back(static_cast<double>(std::max<std::int64_t>(0, m.people[a].money)));
            const auto j = m.people[a].job;
            d.employed += j != Occupation::None && j != Occupation::Retired && j != Occupation::Student;
        }
    }
    std::sort(wealth.begin(), wealth.end());
    double cum = 0, total = 0;
    for (std::size_t i = 0; i < wealth.size(); ++i) {
        cum += static_cast<double>(i + 1) * wealth[i];
        total += wealth[i];
    }
    if (total > 0 && wealth.size() > 1) {
        const double n = static_cast<double>(wealth.size());
        d.gini = static_cast<float>((2.0 * cum) / (n * total) - (n + 1.0) / n);
    }
    d.treasury = m.town.treasury;
    d.output = m.day_output;
    d.tax_pct = m.town.tax_pct;
    d.benefit = m.town.benefit;
    d.food_price = m.market.food_price;
    for (AgentId a = 0; a < s.pop.size(); ++a) d.sick += s.pop.alive[a] && m.people[a].sick();
    d.new_cases = m.day_cases;
    d.illness_deaths = m.day_illness_deaths;
    d.conversions = m.day_conversions;
    m.day_cases = m.day_illness_deaths = m.day_conversions = 0;
    m.days.push_back(d);
    if (m.days.size() > kDaySamples) m.days.erase(m.days.begin());
}

void sample_macro(WorldState& s) {
    auto& m = M(s);
    MacroSample d;
    d.day = s.world.clock.day();
    std::vector<std::int64_t> wealth;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        d.departures += s.pop.left_at[a] != kNever;
        if (!s.pop.alive[a]) continue;
        ++d.alive;
        d.money_total += m.people[a].money;
        if (!adult(s, a)) continue;
        ++d.adults;
        wealth.push_back(std::max<std::int64_t>(0, m.people[a].money));
        const auto j = m.people[a].job;
        d.employed += j != Occupation::None && j != Occupation::Retired && j != Occupation::Student;
    }
    std::sort(wealth.begin(), wealth.end());
    const auto n = wealth.size();
    double total = 0, cum = 0;
    for (std::size_t i = 0; i < n; ++i) {
        total += static_cast<double>(wealth[i]);
        cum += static_cast<double>(i + 1) * static_cast<double>(wealth[i]);
    }
    auto top_share = [&](double fraction) {
        const auto k = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(static_cast<double>(n) * fraction)));
        double top = 0;
        for (std::size_t i = n - std::min(k, n); i < n; ++i) top += static_cast<double>(wealth[i]);
        return static_cast<float>(top / total);
    };
    if (n > 0) d.median_money = wealth[n / 2];
    if (total > 0) {
        d.top1_share = top_share(0.01);
        d.top01_share = top_share(0.001);
        if (n > 1) d.gini = static_cast<float>(2.0 * cum / (static_cast<double>(n) * total) - (static_cast<double>(n) + 1.0) / static_cast<double>(n));
    }
    for (AgentId a : m.rich) {
        d.rich_left += s.pop.left_at[a] != kNever;
        if (s.pop.alive[a]) {
            ++d.rich_alive;
            d.rich_money += m.people[a].money;
        }
    }
    d.food_price = m.market.food_price;
    d.water_price = m.market.water_price;
    d.births = s.counters.births;
    d.deaths = s.counters.deaths;
    m.macro.push_back(d);
}

void sample_materials(WorldState& s) {
    MaterialDay d;
    d.day = s.world.clock.day();
    for (std::size_t i = 0; i < kTradedMaterials; ++i) d.price[i] = M(s).market.material_price[i];
    M(s).material_days.push_back(d);
}

void count_election(WorldState& s, int day) {
    auto& m = M(s);
    auto& t = m.town;
    ElectionRecord r;
    r.day = day;
    r.incumbent = t.mayor;
    for (AgentId a = 0; a < s.pop.size(); ++a) r.electorate += s.pop.alive[a] && adult(s, a);
    for (auto v : t.tally) r.turnout = static_cast<std::uint16_t>(r.turnout + v);
    r.candidates = static_cast<std::uint16_t>(t.candidates.size());
    // Ties go to whoever registered first; a dead candidate cannot take office.
    std::size_t best = t.candidates.size();
    for (std::size_t i = 0; i < t.candidates.size(); ++i) {
        if (!s.pop.alive[t.candidates[i]]) continue;
        if (best == t.candidates.size() || t.tally[i] > t.tally[best]) best = i;
    }
    std::string note;
    if (best < t.candidates.size() && t.tally[best] > 0) {
        r.winner = t.candidates[best];
        r.winner_votes = t.tally[best];
        t.mayor = r.winner;
        note = std::format("{} elected mayor with {} of {} votes", s.pop.names[r.winner], r.winner_votes, r.turnout);
    } else {
        note = t.mayor != kNoAgent && s.pop.alive[t.mayor] ? "no valid candidate; the mayor stays" : "no valid candidate; the office stays empty";
        r.winner = t.mayor;
    }
    t.elections.push_back(r);
    ++m.counters.elections;
    s.emit(SimEvent{s.now(), EventKind::Election, r.winner, r.incumbent, Resource::Count, r.winner_votes, building_pos(s, m.town_hall), r.turnout, note});
    if (r.winner != kNoAgent && s.pop.alive[r.winner])
        mind_reward(s, r.winner, RewardVector{}.with(Drive::Achievement, 1.0f).with(Drive::Belonging, 0.3f));
    for (std::size_t i = 0; i < t.candidates.size(); ++i)
        if (t.candidates[i] != r.winner && s.pop.alive[t.candidates[i]]) {
            s.pop.emotions[t.candidates[i]].frustration = std::min(1.0f, s.pop.emotions[t.candidates[i]].frustration + 0.3f);
            mind_reward(s, t.candidates[i], RewardVector{}.with(Drive::Achievement, -0.5f));
        }
    t.candidates.clear();
    t.tally.clear();
    for (auto& c : m.people) c.voted = static_cast<std::uint8_t>(c.voted & ~kVotedElection);
    t.election_day = day + years_to_days(s, s.cfg.modern.term_years);
}

void close_law(WorldState& s) {
    auto& m = M(s);
    auto& p = m.town.proposal;
    LawRecord r;
    r.day = s.world.clock.day();
    r.kind = p.kind;
    r.value = p.value;
    r.proposer = p.proposer;
    r.yes = p.yes;
    r.no = p.no;
    r.passed = p.yes > p.no && p.yes + p.no >= 2;
    r.previous = law_value(s, p.kind);
    if (r.passed) {
        law_apply(s, p.kind, p.value);
        ++m.counters.laws_passed;
    }
    m.town.laws.push_back(r);
    const std::string note = std::format("{} {} -> {}: {} ({} yes, {} no)", law_name(r.kind), r.previous, r.value,
                                         r.passed ? "passed" : "rejected", r.yes, r.no);
    s.emit(SimEvent{s.now(), EventKind::LawDecided, r.proposer, kNoAgent, Resource::Count, r.value, building_pos(s, m.town_hall),
                    r.passed ? 1u : 0u, note});
    p = LawProposal{};
    for (auto& c : m.people) c.voted = static_cast<std::uint8_t>(c.voted & ~kVotedLaw);
}

void update_prices(WorldState& s) {
    if (!market(s)) return;
    prices_daily(s);
    update_material_prices(s);
}

std::int64_t pay_from_town(WorldState& s, std::int64_t want) {
    auto& t = M(s).town;
    const std::int64_t paid = std::min(want, std::max<std::int64_t>(0, t.treasury));
    t.treasury -= paid;
    return paid;
}

// Who pays at the market: the buyer, or for a minor a parent at home who can cover it.
AgentId payer_for(const WorldState& s, AgentId a, std::int64_t cost) {
    const auto& m = M(s);
    if (m.people[a].money >= cost) return a;
    if (adult(s, a)) return kNoAgent;
    for (AgentId p : {s.pop.mother[a], s.pop.father[a]})
        if (p != kNoAgent && s.pop.alive[p] && s.pop.home[p] == s.pop.home[a] && s.pop.flat[p] == s.pop.flat[a] && m.people[p].money >= cost) return p;
    return kNoAgent;
}

std::int64_t spendable(const WorldState& s, AgentId a) {
    const auto& m = M(s);
    std::int64_t best = m.people[a].money;
    if (!adult(s, a))
        for (AgentId p : {s.pop.mother[a], s.pop.father[a]})
            if (p != kNoAgent && s.pop.alive[p] && s.pop.home[p] == s.pop.home[a] && s.pop.flat[p] == s.pop.flat[a]) best = std::max(best, m.people[p].money);
    return best;
}

// --- serialization -------------------------------------------------------------------------------------------------

class BlobWriter {
public:
    template <class T>
    void pod(const T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* p = reinterpret_cast<const char*>(&v);
        out.append(p, sizeof(T));
    }
    template <class T>
    void pods(const std::vector<T>& v) {
        pod<std::uint64_t>(v.size());
        if (!v.empty()) out.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(T));
    }
    std::string out;
};

class BlobReader {
public:
    explicit BlobReader(const std::string& s) : p_(s.data()), end_(s.data() + s.size()) {}
    template <class T>
    T pod() {
        static_assert(std::is_trivially_copyable_v<T>);
        need(sizeof(T));
        T v;
        std::memcpy(&v, p_, sizeof(T));
        p_ += sizeof(T);
        return v;
    }
    template <class T>
    void pods(std::vector<T>& v) {
        const auto n = pod<std::uint64_t>();
        if (n > (1ull << 30)) throw std::runtime_error("snapshot: implausible modern vector");
        need(n * sizeof(T));
        v.resize(n);
        if (n) std::memcpy(v.data(), p_, n * sizeof(T));
        p_ += n * sizeof(T);
    }

    bool done() const { return p_ == end_; }

private:
    void need(std::size_t n) const {
        if (static_cast<std::size_t>(end_ - p_) < n) throw std::runtime_error("snapshot: modern state truncated");
    }
    const char* p_;
    const char* end_;
};

}  // namespace

AgentId family_payer(const WorldState& s, AgentId a, std::int64_t cost) { return payer_for(s, a, cost); }

// --- scenario ------------------------------------------------------------------------------------------------------

bool modern_scenario(const EngineConfig& cfg) { return cfg.world.scenario == "modern_village"; }

std::vector<int> modern_households(int n) {
    // A young family, a second family, an older couple and two people living alone, repeated as the village grows.
    static constexpr int kPattern[] = {3, 3, 2, 1, 1};
    std::vector<int> out;
    int left = std::max(0, n);
    for (std::size_t i = 0; left > 0; ++i) {
        const int size = std::min(left, kPattern[i % std::size(kPattern)]);
        out.push_back(size);
        left -= size;
    }
    return out;
}

int modern_district_count(int n) { return n <= 300 ? 1 : (n + 249) / 250; }

namespace {

// A market stocks for the people around it: 80 food and 30 water for every ten founders.
std::pair<int, int> market_targets(int residents) {
    const int tens = std::max(1, (residents + 9) / 10);
    return {kMarketFoodTarget * tens, kMarketWaterTarget * tens};
}

// Each market stocks for the people living around it today, so the shop grows or shrinks with its neighbourhood.
void retarget_markets(WorldState& s) {
    auto& m = M(s);
    std::vector<int> residents(m.districts.size(), 0);
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a]) ++residents[district_index(s, a)];
    for (std::size_t d = 0; d < m.districts.size(); ++d)
        std::tie(m.districts[d].food_target, m.districts[d].water_target) = market_targets(residents[d]);
}

int district_core(std::size_t households) {
    return std::max(9, 4 + 2 * static_cast<int>(std::ceil(std::sqrt(static_cast<double>(households)))) + 4);
}

// One neighbourhood around `c`: streets, its services, fields to the east and one house per household.
void lay_district(World& world, ResourceLevel level, Vec2i c, bool centre, std::span<const int> households, int& agent,
                  HomeAssignment& homes) {
    auto at = [&](int dx, int dy) {
        return Vec2i{static_cast<std::int16_t>(std::clamp(c.x + dx, 0, world.width() - 1)),
                     static_cast<std::int16_t>(std::clamp(c.y + dy, 0, world.height() - 1))};
    };
    const int core = district_core(households.size());
    for (int y = -core; y <= core; ++y)
        for (int x = -core; x <= core; ++x)
            if (world.at(at(x, y)).terrain != Terrain::Water) place_terrain(world, at(x, y), Terrain::Grass, level);

    // Paved main street east-west through the plaza and a cross street north-south.
    for (int k = -core; k <= core; ++k) {
        for (Vec2i p : {at(k, 0), at(0, k)})
            if (world.at(p).terrain != Terrain::Water) world.at(p).road = kPaved;
    }
    if (centre) {
        world.add_building(BuildingKind::Plaza, c, kNoAgent, 0);
        world.at(c).road = kNoRoad;
        // The streets meet in a paved ring around the plaza instead of crossing it.
        for (Vec2i p : {at(-1, -1), at(1, -1), at(-1, 1), at(1, 1)})
            if (world.at(p).terrain != Terrain::Water) world.at(p).road = kPaved;
    }
    const BuildingId shop = world.add_building(BuildingKind::Market, at(2, -1), kNoAgent, 0);
    if (centre) world.add_building(BuildingKind::TownHall, at(-2, -1), kNoAgent, 0);
    world.add_building(BuildingKind::Church, at(-2, 1), kNoAgent, 0);
    world.add_building(BuildingKind::Clinic, at(2, 1), kNoAgent, 0);
    world.add_building(BuildingKind::School, at(-4, -1), kNoAgent, 0);

    // Farm fields east of the neighbourhood, beside the street.
    for (int y = -3; y <= 3; ++y)
        for (int x = core - 5; x <= core - 1; ++x) {
            const Vec2i p = at(x, y);
            if (world.at(p).terrain == Terrain::Grass && world.at(p).building == kNoBuilding && world.at(p).road == kNoRoad)
                place_terrain(world, p, Terrain::Field, level);
        }

    // Houses along the two streets, alternating sides, one per household.
    int slot = 0, residents = 0;
    for (int size : households) {
        Vec2i p{};
        for (;; ++slot) {
            const int ring = 3 + 2 * (slot / 8);
            const int side = slot % 8;
            static constexpr int dx[] = {-1, 1, -1, 1, 1, -1, 1, -1}, dy[] = {-1, -1, 1, 1, -1, -1, 1, 1};
            const bool along_x = side < 4;
            p = along_x ? at(-ring * (side % 2 == 0 ? 1 : -1), dy[side]) : at(dx[side], -ring * (side % 2 == 0 ? 1 : -1));
            const Tile& t = world.at(p);
            if (t.building == kNoBuilding && t.terrain != Terrain::Water && t.road == kNoRoad && t.terrain != Terrain::Field) break;
            if (slot > 400) break;
        }
        ++slot;
        place_terrain(world, p, Terrain::Grass, level);
        const BuildingId h = world.add_building(BuildingKind::House, p, static_cast<AgentId>(agent), 0);
        for (int k = 0; k < size; ++k) homes.homes[static_cast<std::size_t>(agent + k)] = h;
        agent += size;
        residents += size;
    }
    // The market opens with stock bought before the run.
    const auto [food, water] = market_targets(residents);
    auto& stock = world.building(shop)->storage;
    stock[idx(Resource::Food)] = static_cast<std::uint16_t>(food);
    stock[idx(Resource::Water)] = static_cast<std::uint16_t>(water);
}

}  // namespace

void modern_generate(World& world, const EngineConfig& cfg, Rng& rng, HomeAssignment& homes) {
    const auto households = modern_households(cfg.population.size);
    const int districts = modern_district_count(cfg.population.size);
    homes.homes.assign(static_cast<std::size_t>(cfg.population.size), kNoBuilding);
    const Vec2i c = world.plaza();
    const std::size_t per = (households.size() + static_cast<std::size_t>(districts) - 1) / static_cast<std::size_t>(districts);
    const int core = district_core(per);
    const int side = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(districts))));
    const int step = 2 * core + 3, mid = side / 2;
    const int reach = mid * step + core;
    if (districts > 1 && (c.x - reach < 0 || c.y - reach < 0 || c.x + reach >= world.width() || c.y + reach >= world.height()))
        // The plaza sits two fifths across the map, so the west side is the tight one.
        throw std::invalid_argument(std::format("modern_village with {} people needs a world of at least {} tiles a side",
                                                cfg.population.size, std::max(2 * reach + 1, (5 * reach + 5) / 2 + 1)));
    // Grid cells nearest the centre first, so district 0 is the town centre.
    std::vector<std::pair<int, int>> cells;
    for (int gy = 0; gy < side; ++gy)
        for (int gx = 0; gx < side; ++gx) cells.emplace_back(gx - mid, gy - mid);
    std::ranges::stable_sort(cells, {}, [](auto cell) { return std::max(std::abs(cell.first), std::abs(cell.second)); });
    int agent = 0;
    for (int d = 0; d < districts; ++d) {
        const std::size_t from = std::min(households.size(), static_cast<std::size_t>(d) * per);
        const std::size_t to = std::min(households.size(), from + per);
        const Vec2i centre{static_cast<std::int16_t>(c.x + cells[d].first * step), static_cast<std::int16_t>(c.y + cells[d].second * step)};
        lay_district(world, cfg.world.resources, centre, d == 0, std::span<const int>(households).subspan(from, to - from), agent, homes);
    }
    // Streets that join the neighbourhoods: one along every row and column of the grid.
    if (districts > 1)
        for (int k = -reach; k <= reach; ++k)
            for (int g = -mid; g <= side - 1 - mid; ++g)
                for (Vec2i p : {Vec2i{static_cast<std::int16_t>(c.x + k), static_cast<std::int16_t>(c.y + g * step)},
                                Vec2i{static_cast<std::int16_t>(c.x + g * step), static_cast<std::int16_t>(c.y + k)}})
                    if (world.at(p).terrain != Terrain::Water && world.at(p).building == kNoBuilding) world.at(p).road = kPaved;
    (void)rng;
}

void modern_populate(WorldState& s) {
    const auto households = modern_households(s.cfg.population.size);
    Rng rng(mix_seed(s.cfg.simulation.seed, 0x30DE));
    s.pop = Population{};
    for (int size : households) {
        // Roles: 3 = couple and child, 2 = older couple, 1 = adult alone.
        std::string family;
        const bool elders = size == 2;
        AgentId first = kNoAgent;
        for (int k = 0; k < size; ++k) {
            const bool child = size == 3 && k == 2;
            const Sex sex = size == 1 ? (rng.chance(0.5f) ? Sex::Female : Sex::Male)
                          : k == 0 ? Sex::Female : k == 1 ? Sex::Male : (rng.chance(0.5f) ? Sex::Female : Sex::Male);
            std::string name = family.empty() ? random_name(rng, sex) : random_name(rng, sex, family);
            const float age = child ? static_cast<float>(rng.range(5, 14))
                            : elders ? static_cast<float>(rng.range(63, 78))
                            : size == 1 ? static_cast<float>(rng.range(19, 34))
                                        : static_cast<float>(rng.range(28, 46));
            const Personality pers = random_personality(rng, s.cfg.population.similar_personalities);
            const AgentId a = s.pop.add(std::move(name), s.world.plaza(), age, pers, sex, kNever);
            if (family.empty()) family = std::string(surname_of(s.pop.names[a]));
            if (k == 0) first = a;
            if (k == 1 && first != kNoAgent) {
                s.pop.partner[a] = first;
                s.pop.partner[first] = a;
            }
            if (child) {
                s.pop.mother[a] = first;
                s.pop.father[a] = first + 1;
            }
            auto& n = s.pop.needs[a];
            n.hunger = static_cast<float>(rng.range(10, 35));
            n.thirst = static_cast<float>(rng.range(10, 35));
            n.fatigue = static_cast<float>(rng.range(10, 35));
            n.loneliness = static_cast<float>(rng.range(15, 40));
            auto& inv = s.pop.inventory[a];
            inv[idx(Resource::Food)] = static_cast<std::uint16_t>(rng.range(2, 5));
            inv[idx(Resource::Water)] = static_cast<std::uint16_t>(rng.range(1, 2));
        }
    }
    s.memory.resize(s.pop.size());
    s.social.resize(s.pop.size());
    s.groups.resize(s.pop.size());
    s.commons_balance.assign(s.pop.size(), 0);
    s.brain = BrainSystem{};
    Rng mind_rng(mix_seed(s.cfg.simulation.seed, 0x6E0F));
    for (AgentId a = 0; a < s.pop.size(); ++a) mind_init_founder(s, a, mind_rng);
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        // A couple chose each other; their bond is part of who they are on day 0.
        if (AgentId p = s.pop.partner[a]; p != kNoAgent) s.social.interact(a, p, {0.9f, 0.7f, 0.7f, true, false}, 0);
    }
    psyche_init(s);
}

void modern_init(WorldState& s) {
    auto& m = M(s);
    m = ModernSystem{};
    m.enabled = true;
    for (const auto& b : s.world.buildings()) {
        switch (b.kind) {
            case BuildingKind::Market:
                if (m.market_id == kNoBuilding) m.market_id = b.id;
                m.districts.push_back(District{.market = b.id});
                break;
            case BuildingKind::TownHall: m.town_hall = b.id; break;
            case BuildingKind::Clinic: if (m.clinic == kNoBuilding) m.clinic = b.id; break;
            case BuildingKind::School: if (m.school == kNoBuilding) m.school = b.id; break;
            case BuildingKind::Church: if (m.church == kNoBuilding) m.church = b.id; break;
            default: break;
        }
    }
    if (m.districts.empty()) m.districts.emplace_back();
    // Each clinic, school and church serves the neighbourhood of the market nearest to it.
    for (const auto& b : s.world.buildings()) {
        if (b.kind != BuildingKind::Clinic && b.kind != BuildingKind::School && b.kind != BuildingKind::Church) continue;
        District* home = nullptr;
        int best = std::numeric_limits<int>::max();
        for (auto& d : m.districts)
            if (const int dist = chebyshev(b.pos, building_pos(s, d.market)); dist < best) {
                best = dist;
                home = &d;
            }
        if (!home) continue;
        BuildingId& slot = b.kind == BuildingKind::Clinic ? home->clinic : b.kind == BuildingKind::School ? home->school : home->church;
        if (slot == kNoBuilding) slot = b.id;
    }
    const auto& cfg = s.cfg.modern;
    m.town.treasury = cfg.start_treasury;
    m.town.tax_pct = std::clamp(cfg.tax_pct, 0, kMaxTax);
    m.town.benefit = std::clamp(cfg.benefit, 0, kMaxBenefit);
    m.town.election_day = years_to_days(s, cfg.first_election_years);
    m.market.food_price = cfg.food_price;
    m.market.water_price = cfg.water_price;
    m.people.resize(s.pop.size());
    // In a town of several neighbourhoods everyone starts at home, not a walk of hundreds of tiles from the plaza.
    if (m.districts.size() > 1)
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.home[a] != kNoBuilding) s.pop.pos[a] = building_pos(s, s.pop.home[a]);
    retarget_markets(s);
    for (auto& here : m.districts) {
        here.food_price = cfg.food_price;
        here.water_price = cfg.water_price;
    }

    Rng rng(mix_seed(s.cfg.simulation.seed, 0xC171));
    // Working-age adults draw the village's jobs in a seeded order, so who does what varies with the seed.
    static constexpr Occupation kJobs[] = {Occupation::Shopkeeper, Occupation::Doctor, Occupation::Teacher,
                                           Occupation::Farmer, Occupation::Remote, Occupation::Builder};
    std::vector<AgentId> workers;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = m.people[a];
        const float age = s.pop.age_years[a];
        c.culture = outside_culture(rng, age);
        c.core = c.culture;
        if (age < kAdultAge) {
            c.job = age >= kChildAge ? Occupation::Student : Occupation::None;
            c.education = clamp01(0.04f * (age - 4.0f));
            c.money = rng.range(20, 150);
            if (age >= 11.0f) c.devices |= device_bit(Item::Phone);
        } else if (age >= kRetireAge) {
            c.job = Occupation::Retired;
            c.education = clamp01(normal(rng, 0.45f, 0.15f));
            c.money = rng.range(3000, 12000);
            if (rng.chance(0.8f)) c.devices |= device_bit(Item::Phone);
        } else {
            workers.push_back(a);
            c.money = rng.range(800, 4000);
            c.devices |= device_bit(Item::Phone);
        }
    }
    for (std::size_t i = workers.size(); i > 1; --i) std::swap(workers[i - 1], workers[rng.below(static_cast<std::uint32_t>(i))]);
    std::vector<std::size_t> hired(m.districts.size(), 0);
    for (std::size_t i = 0; i < workers.size(); ++i) {
        auto& c = m.people[workers[i]];
        const std::size_t rank = hired[district_index(s, workers[i])]++;
        c.job = rank < std::size(kJobs) ? kJobs[rank] : Occupation::None;
        switch (c.job) {
            case Occupation::Doctor: c.education = clamp01(normal(rng, 0.9f, 0.05f)); break;
            case Occupation::Teacher: c.education = clamp01(normal(rng, 0.8f, 0.06f)); break;
            case Occupation::Remote: c.education = clamp01(normal(rng, 0.75f, 0.08f)); break;
            default: c.education = clamp01(normal(rng, 0.45f, 0.15f)); break;
        }
        if (c.job == Occupation::Doctor || c.job == Occupation::Teacher || c.job == Occupation::Remote) c.devices |= device_bit(Item::Computer);
        if (c.job == Occupation::None && rng.chance(0.4f)) c.devices |= device_bit(Item::Computer);
    }
    if (cfg.start_money >= 0)
        for (auto& c : m.people) c.money = cfg.start_money;
    if (cfg.rich_count > 0) {
        std::vector<AgentId> adults;
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.age_years[a] >= kAdultAge) adults.push_back(a);
        Rng rich_rng(mix_seed(s.cfg.simulation.seed, 0x51C4));
        for (std::size_t i = adults.size(); i > 1; --i) std::swap(adults[i - 1], adults[rich_rng.below(static_cast<std::uint32_t>(i))]);
        for (std::size_t i = 0; i < adults.size() && i < static_cast<std::size_t>(cfg.rich_count); ++i) {
            m.people[adults[i]].money = cfg.rich_money;
            m.rich.push_back(adults[i]);
        }
        std::ranges::sort(m.rich);
    }
    // One car per family that can afford it: the two richest households with adults of working age.
    std::vector<std::pair<std::int64_t, AgentId>> heads;
    for (AgentId a : workers) heads.emplace_back(m.people[a].money, a);
    std::sort(heads.begin(), heads.end(), std::greater<>());
    std::vector<BuildingId> with_car;
    for (const auto& [money, a] : heads) {
        if (with_car.size() >= 2) break;
        if (std::find(with_car.begin(), with_car.end(), s.pop.home[a]) != with_car.end()) continue;
        m.people[a].devices |= device_bit(Item::Car);
        with_car.push_back(s.pop.home[a]);
    }
    // A home shares one religion as a rule; people who care little about religion have none.
    Rng faith_rng(mix_seed(s.cfg.simulation.seed, 0xFA17));
    auto draw = [&] { return census_faith(faith_rng); };
    std::vector<std::pair<BuildingId, Faith>> home_faith;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = m.people[a];
        const Faith own = draw();
        if (c.culture[static_cast<std::size_t>(CultureDim::Religiosity)] < kBelongsToReligion) continue;
        const BuildingId h = s.pop.home[a];
        auto it = std::ranges::find(home_faith, h, &std::pair<BuildingId, Faith>::first);
        if (it == home_faith.end()) {
            home_faith.emplace_back(h, own);
            c.faith = own;
        } else {
            c.faith = faith_rng.chance(0.85f) ? it->second : own;
        }
    }
    m.ledger.initial = modern_money_total(s);
    update_prices(s);
    sample_macro(s);
    economy_sample(s);
}

void pay_taxed_wage(WorldState& s, AgentId a, std::int64_t gross) { earn(s, a, gross, false, true); }

namespace {

std::int64_t band_floor(const WorldState& s) {
    std::int64_t floor = 0;
    for (std::size_t i = 0; i < kOccupationCount; ++i) {
        const auto o = static_cast<Occupation>(i);
        std::int64_t w = 0;
        if (is_production_job(o) || is_commerce_job(o)) w = base_wage_of(o);
        else if (town_pays(s, o)) w = job_base_wage(s, o);
        if (w > 0 && (floor == 0 || w < floor)) floor = w;
    }
    return floor;
}

std::int64_t shift_wage(const WorldState& s, AgentId x) {
    const auto& c = s.modern.people[x];
    if (town_pays(s, c.job)) return job_base_wage(s, c.job);
    if (is_production_job(c.job) || is_commerce_job(c.job)) return production_wage(c.job, c.education);
    return base_wage(c.job);
}

}  // namespace

std::int64_t regulated_wage(const WorldState& s, std::int64_t gross) {
    if (!regime_on(s, Switch::PayBand) || gross <= 0) return gross;
    const std::int64_t floor = band_floor(s);
    if (floor == 0) return gross;
    const auto cap = static_cast<std::int64_t>(std::floor(static_cast<double>(floor) * pay_band_now(s)));
    return std::clamp(gross, floor, std::max(floor, cap));
}

std::int64_t household_pay(const WorldState& s, AgentId a) {
    const auto& pop = s.pop;
    auto pay = [&](AgentId x) -> std::int64_t {
        const auto& c = s.modern.people[x];
        if (c.job == Occupation::Retired) return s.cfg.modern.pension;
        const std::int64_t w = shift_wage(s, x);
        if (w > 0) return 2 * regulated_wage(s, w);
        return pop.stage(x) >= LifeStage::Adult ? s.modern.town.benefit : 0;
    };
    std::int64_t total = pay(a);
    const AgentId p = pop.partner[a];
    if (p != kNoAgent && p < pop.size() && pop.alive[p] && pop.home[p] == pop.home[a] && pop.flat[p] == pop.flat[a]) total += pay(p);
    return total;
}

std::int64_t social_rent(const WorldState& s, AgentId tenant) {
    return std::llround(static_cast<double>(household_pay(s, tenant)) * s.cfg.modern.social_rent_pct / 100.0);
}

// --- life ----------------------------------------------------------------------------------------------------------

void modern_daily(WorldState& s) {
    auto& m = M(s);
    if (!m.active()) return;
    const auto& cfg = s.cfg.modern;
    const int ended = s.world.clock.day() - 1;
    sample_day(s);
    sample_macro(s);
    economy_sample(s);
    sample_materials(s);
    m.day_output = 0;
    m.market.day_sales = 0;
    m.close_lot_refusal_day();
    retarget_markets(s);
    if (cfg.disease) disease_day(s);
    if (cfg.disease && cfg.infant_death > 0.0f) first_year_deaths(s);
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && m.people[a].faith != Faith::None && m.people[a].culture[static_cast<std::size_t>(CultureDim::Religiosity)] < 0.2f)
            change_faith(s, a, kNoAgent, Faith::None);
    // Family values anchor each person (Friedkin-Johnsen): talk pulls toward others, the core pulls back.
    if (cfg.culture_anchor > 0.0f)
        for (AgentId a = 0; a < s.pop.size(); ++a) {
            if (!s.pop.alive[a]) continue;
            auto& c = m.people[a];
            for (std::size_t d = 0; d < kCultureDims; ++d) c.culture[d] += cfg.culture_anchor * (c.core[d] - c.culture[d]);
        }
    if (cfg.faith_switch > 0.0f) {
        Rng rng(mix_seed(s.cfg.simulation.seed, 0x5317C4), s.now());
        for (AgentId a = 0; a < s.pop.size(); ++a) {
            const auto& c = m.people[a];
            if (!s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult || c.culture[static_cast<std::size_t>(CultureDim::Religiosity)] < kBelongsToReligion) continue;
            if (!rng.chance(cfg.faith_switch * (1.0f - c.culture[static_cast<std::size_t>(CultureDim::Tradition)]))) continue;
            float total = 0.0f;
            for (std::size_t i = 0; i < kFaithCount; ++i)
                if (static_cast<Faith>(i) != c.faith) total += kOutsideFaith[i];
            float u = rng.unit() * total;
            Faith to = c.faith;
            for (std::size_t i = 0; i < kFaithCount; ++i) {
                if (static_cast<Faith>(i) == c.faith) continue;
                to = static_cast<Faith>(i);
                if (u < kOutsideFaith[i]) break;
                u -= kOutsideFaith[i];
            }
            change_faith(s, a, kNoAgent, to);
        }
    }

    int alive = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) alive += s.pop.alive[a];
    const std::int64_t transfer = static_cast<std::int64_t>(cfg.transfer_per_capita) * alive;
    m.town.treasury += transfer;
    m.ledger.inflow += transfer;

    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = m.people[a];
        c.shifts_today = 0;
        if (!s.pop.alive[a]) continue;
        const float age = s.pop.age_years[a];
        if (c.job == Occupation::None && age >= kChildAge && age < kAdultAge) c.job = Occupation::Student;
        if (c.job == Occupation::Student && age >= kAdultAge) {
            c.job = Occupation::None;
            s.emit(SimEvent{s.now(), EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, s.pop.pos[a],
                            static_cast<std::uint32_t>(Occupation::None), "finished school"});
        }
        if (age >= kRetireAge && c.job != Occupation::Retired) {
            const Occupation was = c.job;
            c.job = Occupation::Retired;
            c.workplace = kNoBuilding;
            s.emit(SimEvent{s.now(), EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, s.pop.pos[a],
                            static_cast<std::uint32_t>(Occupation::Retired), std::format("retired from {}", occupation_name(was))});
        }
        if (c.job == Occupation::Retired) {
            c.money += cfg.pension;
            m.ledger.inflow += cfg.pension;
            m.counters.pensions += cfg.pension;
        } else if (c.job == Occupation::None && age >= kAdultAge && m.town.benefit > 0) {
            const std::int64_t paid = pay_from_town(s, m.town.benefit);
            c.money += paid;
            m.counters.benefits += paid;
        }
        if ((c.devices & device_bit(Item::Car)) && c.money >= cfg.fuel) {
            c.money -= cfg.fuel;
            m.ledger.outflow += cfg.fuel;
        }
    }
    if (m.town.mayor != kNoAgent && s.pop.alive[m.town.mayor]) {
        const std::int64_t paid = pay_from_town(s, regulated_wage(s, cfg.mayor_salary));
        m.people[m.town.mayor].money += paid;
    } else if (m.town.mayor != kNoAgent) {
        m.town.mayor = kNoAgent;
    }
    // Each home, and each flat of a block, pays its water, power and internet, from whoever living there has the most
    // money (the lowest id on a tie).
    {
        const std::vector<std::uint32_t> slot = flat_slots(s.world);
        std::vector<AgentId> payer(slot.back(), kNoAgent);
        for (AgentId a = 0; a < s.pop.size(); ++a) {
            const BuildingId home = s.pop.home[a];
            if (!s.pop.alive[a] || home == kNoBuilding || row_of(s.world.building(home)->kind).family != Family::Housing) continue;
            AgentId& p = payer[slot[home] + s.pop.flat[a]];
            if (p == kNoAgent || m.people[a].money > m.people[p].money) p = a;
        }
        for (const AgentId p : payer) {
            if (p == kNoAgent) continue;
            if (regime_on(s, Switch::PublicMarkets)) {
                const std::int64_t paid = pay_from_town(s, cfg.utilities);
                m.ledger.outflow += paid;
                m.regime.counters.utilities_paid += paid;
                m.regime.counters.utilities_unpaid += paid < cfg.utilities;
                continue;
            }
            const std::int64_t bill = std::min<std::int64_t>(cfg.utilities, std::max<std::int64_t>(0, m.people[p].money));
            m.people[p].money -= bill;
            m.ledger.outflow += bill;
        }
    }

    housing_daily(s);
    establishments_daily(s);
    commerce_daily(s);
    modern_arrivals(s);
    modern_departures(s);
    if (ended >= m.town.election_day) count_election(s, ended);
    if (m.town.proposal.open && ended >= m.town.proposal.closes_day) close_law(s);
    regime_daily(s);
    productivity_daily(s);
    corruption_daily(s);
    update_prices(s);
}

void modern_on_birth(WorldState& s, AgentId child, AgentId mother, AgentId father) {
    auto& m = M(s);
    if (!m.active()) return;
    m.people.resize(s.pop.size());
    Rng rng(mix_seed(s.cfg.simulation.seed, 0xB0B ^ child), s.now());
    auto& c = m.people[child];
    for (std::size_t d = 0; d < kCultureDims; ++d) {
        float parents = m.people[mother].core[d];
        if (father != kNoAgent) parents = 0.5f * (parents + m.people[father].core[d]);
        c.core[d] = clamp01(normal(rng, parents, 0.08f));
    }
    c.culture = c.core;
    const Faith raised = m.people[mother].faith != Faith::None || father == kNoAgent ? m.people[mother].faith : m.people[father].faith;
    c.faith = c.culture[static_cast<std::size_t>(CultureDim::Religiosity)] < kBelongsToReligion ? Faith::None : raised;
}

void modern_on_death(WorldState& s, AgentId a) {
    auto& m = M(s);
    if (!m.active()) return;
    auto& c = m.people[a];
    close_establishments_of(s, a, Closure::Died);
    write_off_carried(s, a);
    // Savings go to the partner, else split among living children, else to the town.
    std::vector<AgentId> heirs;
    if (AgentId p = s.pop.partner[a]; p != kNoAgent && s.pop.alive[p]) heirs.push_back(p);
    if (heirs.empty())
        for (AgentId k = 0; k < s.pop.size(); ++k)
            if (k != a && s.pop.alive[k] && (s.pop.mother[k] == a || s.pop.father[k] == a)) heirs.push_back(k);
    if (heirs.empty()) {
        m.town.treasury += c.money;
    } else {
        c.money -= regime_cap_estate(s, c.money);
        const std::int64_t share = c.money / static_cast<std::int64_t>(heirs.size());
        for (AgentId h : heirs) m.people[h].money += share;
        m.people[heirs.front()].money += c.money - share * static_cast<std::int64_t>(heirs.size());
    }
    c.money = 0;
    hand_over_blocks(s, a, heirs.empty() ? kNoAgent : heirs.front(), true);
    if (m.town.mayor == a) m.town.mayor = kNoAgent;
}

void modern_exposure(WorldState& s, AgentId a, float exposure) {
    if (!s.modern.active() || !susceptible(M(s).people[a])) return;
    Rng rng(mix_seed(s.cfg.simulation.seed ^ s.now(), 0xC4111), a);
    if (!rng.chance(s.cfg.weather.chill_per_hour * exposure / kTicksPerHour)) return;
    ++s.world.weather.chills;
    fall_ill(s, a, kNoAgent, "caught a chill in the weather");
}

void modern_conversation(WorldState& s, AgentId speaker, AgentId listener, float weight, bool in_person) {
    auto& m = M(s);
    if (!m.active()) return;
    const auto* rel = s.social.find(listener, speaker);
    const float trust = rel ? std::max(0.0f, rel->trust) : 0.0f;
    const auto& cfg = s.cfg.modern;
    const float rate = 0.03f * weight * (0.3f + trust) * (0.5f + s.pop.personality[listener].get(Trait::Agreeableness));
    auto& to = m.people[listener].culture;
    const auto& from = m.people[speaker].culture;
    for (std::size_t d = 0; d < kCultureDims; ++d) to[d] = clamp01(to[d] + rate * (from[d] - to[d]));

    const auto& sp = m.people[speaker];
    auto& li = m.people[listener];
    Rng rng(mix_seed(s.cfg.simulation.seed, 0xC0F ^ (static_cast<std::uint64_t>(speaker) << 24) ^ listener), s.now());
    if (in_person && cfg.disease && sp.sick() && susceptible(li) && rng.chance(cfg.disease_contact * weight))
        fall_ill(s, listener, speaker, "caught it in a conversation");
    if (in_person) corruption_conversation(s, speaker, listener);
    if (sp.faith != Faith::None && li.faith != sp.faith) {
        const float pull = sp.culture[static_cast<std::size_t>(CultureDim::Religiosity)] * (li.faith == Faith::None ? 1.0f : 0.25f) *
                           (1.0f - 0.5f * li.culture[static_cast<std::size_t>(CultureDim::Tradition)]) * (0.5f + trust);
        if (rng.chance(cfg.conversion * weight * pull)) change_faith(s, listener, speaker, sp.faith);
    }
}

bool modern_has(const WorldState& s, AgentId a, Item item) {
    return M(s).active() && a < M(s).people.size() && (M(s).people[a].devices & device_bit(item)) != 0;
}

bool modern_tap_at(const WorldState& s, AgentId a) {
    if (!M(s).active()) return false;
    const BuildingId h = s.pop.home[a];
    return h != kNoBuilding && chebyshev(s.pop.pos[a], building_pos(s, h)) <= 1;
}

// --- actions -------------------------------------------------------------------------------------------------------

bool modern_action(ActionType t) { return t >= ActionType::Work && t < ActionType::Count; }

int modern_duration(ActionType t) {
    switch (t) {
        case ActionType::Work: return kShiftTicks;
        case ActionType::Worship: return 6;
        case ActionType::Study: return 12;
        case ActionType::SeeDoctor: return 3;
        case ActionType::Leisure: return 6;
        case ActionType::Call: return 2;
        default: return 1;
    }
}

Validation modern_validate(const WorldState& s, AgentId a, const Decision& d) {
    const auto& m = M(s);
    if (!m.active()) return {false, "not available in this world"};
    const auto& c = m.people[a];
    const bool grown = adult(s, a);
    switch (d.action) {
        case ActionType::Work: {
            if (!grown) return {false, "too young to work"};
            if (c.job == Occupation::Retired) return {false, "retired"};
            if (c.shifts_today >= kShiftsPerDay) return {false, "already worked two shifts today"};
            if (!work_hours(s)) return {false, "outside working hours"};
            const Occupation job = c.job == Occupation::None ? vacancy_for(s, a) : c.job;
            if (job == Occupation::Remote && !(c.devices & device_bit(Item::Computer))) return {false, "remote work needs a computer"};
            if (job == Occupation::Farmer && !field_near(s, s.pop.home[a] != kNoBuilding ? building_pos(s, s.pop.home[a]) : s.pop.pos[a]))
                return {false, "the fields have nothing ready to harvest"};
            if ((is_production_job(job) || is_commerce_job(job)) && c.job == job) {
                const Establishment* e = establishment_at(s, c.workplace);
                if (!e || !e->open()) return {false, "the workplace is closed"};
            }
            return {};
        }
        case ActionType::Buy: {
            if (d.target != kNoAgent && d.item == kNoItem) return informal_validate(s, a, d);
            if (const auto good = good_of_item(d.item)) return commerce_buy_check(s, a, *good);
            const auto& here = district_of(s, a);
            if (here.market == kNoBuilding) return {false, "no market"};
            if (d.item != kNoItem) {
                const auto item = static_cast<Item>(d.item);
                if (d.item >= kItemCount) return {false, "unknown item"};
                if (c.devices & device_bit(item)) return {false, std::format("already has a {}", item_name(item))};
                if (c.money < item_price(item)) return {false, std::format("a {} costs {}", item_name(item), money_str(item_price(item)))};
                if (item == Item::Car && !grown) return {false, "too young to drive"};
                return {};
            }
            if (d.resource != Resource::Food && d.resource != Resource::Water) return {false, "the market sells food and water"};
            if (holder_at(s, Occupation::Shopkeeper, district_index(s, a)) == kNoAgent) return {false, "the market is closed: nobody runs it"};
            const int price = d.resource == Resource::Food ? here.food_price : here.water_price;
            const int n = std::max<int>(1, d.amount);
            if (payer_for(s, a, static_cast<std::int64_t>(price) * n) == kNoAgent) return {false, std::format("not enough money ({} each)", money_str(price))};
            if (market_of(s, a)->storage[idx(d.resource)] < n) return {false, "the market has run out"};
            if (inventory_total(s.pop.inventory[a]) + n > kCarryCap) return {false, "carrying too much"};
            return {};
        }
        case ActionType::Sell: {
            if (d.target != kNoAgent) return informal_validate(s, a, d);
            const auto& here = district_of(s, a);
            if (here.market == kNoBuilding) return {false, "no market"};
            if (d.resource != Resource::Food) return {false, "the market buys only food"};
            const AgentId shop = holder_at(s, Occupation::Shopkeeper, district_index(s, a));
            if (shop == kNoAgent) return {false, "the market is closed: nobody runs it"};
            if (shop == a) return {false, "you run the market"};
            const int n = std::max<int>(1, d.amount);
            if (s.pop.inventory[a][idx(Resource::Food)] < n) return {false, "not that much food to sell"};
            if (market_cash(s, shop) < std::llround(n * outside_cost(s, Resource::Food))) return {false, "the shopkeeper cannot pay"};
            return {};
        }
        case ActionType::Call: {
            if (!(c.devices & device_bit(Item::Phone))) return {false, "no phone"};
            const AgentId b = d.target;
            if (b == a || b >= s.pop.size() || !s.pop.alive[b]) return {false, "nobody to call"};
            if (!s.social.find(a, b)) return {false, "you do not know them"};
            if (!(m.people[b].devices & device_bit(Item::Phone))) return {false, "they have no phone"};
            if (s.pop.action[b].type == ActionType::Sleep) return {false, "they are asleep"};
            if (s.cfg.communication.limited && s.pop.messages_today[a] >= s.cfg.communication.max_messages_per_day)
                return {false, "daily message limit reached"};
            return {};
        }
        case ActionType::Vote: {
            if (!grown) return {false, "too young to vote"};
            if (!election_today(s)) return {false, "no election today"};
            if (c.voted & kVotedElection) return {false, "already voted"};
            const auto& cand = m.town.candidates;
            if (std::find(cand.begin(), cand.end(), d.target) == cand.end()) return {false, "not a candidate"};
            return {};
        }
        case ActionType::VoteLaw: {
            if (!grown) return {false, "too young to vote"};
            if (!m.town.proposal.open) return {false, "no law to vote on"};
            if (c.voted & kVotedLaw) return {false, "already voted on this law"};
            if (d.ballot < 0) return {false, "the ballot must be yes or no"};
            return {};
        }
        case ActionType::RunForOffice: {
            if (!grown) return {false, "too young to run"};
            if (!campaign_open(s)) return {false, "candidacies are not open"};
            const auto& cand = m.town.candidates;
            if (std::find(cand.begin(), cand.end(), a) != cand.end()) return {false, "already a candidate"};
            if (cand.size() >= kMaxCandidates) return {false, "the ballot is full"};
            return {};
        }
        case ActionType::ProposeLaw: {
            if (m.town.mayor != a) return {false, "only the mayor proposes laws"};
            if (m.town.proposal.open) return {false, "a law is already being voted"};
            if (d.law >= kLawKindCount) return {false, "unknown law"};
            const auto kind = static_cast<LawKind>(d.law);
            if (!law_offered(s, kind)) return {false, std::format("{} is not open to a vote", law_name(kind))};
            const int cur = law_value(s, kind);
            const auto [lo, hi] = law_bounds(kind);
            if (d.law_value < lo || d.law_value > hi) return {false, std::format("{} must be {}..{}", law_name(kind), lo, hi)};
            if (d.law_value == cur) return {false, "that is already the law"};
            return {};
        }
        case ActionType::Worship:
            if (district_of(s, a).church == kNoBuilding) return {false, "no church"};
            return {};
        case ActionType::Study:
            if (district_of(s, a).school == kNoBuilding) return {false, "no school"};
            return {};
        case ActionType::SeeDoctor:
            if (district_of(s, a).clinic == kNoBuilding) return {false, "no clinic"};
            if (const AgentId doc = holder_at(s, Occupation::Doctor, district_index(s, a)); doc == kNoAgent)
                return {false, "the village has no doctor"};
            else if (doc == a) return {false, "you are the doctor here"};
            return {};
        case ActionType::Leisure:
            return {};
        default:
            break;
    }
    return {false, "unknown action"};
}

bool modern_destination(const WorldState& s, AgentId a, const Decision& d, Vec2i& dest) {
    const auto& m = M(s);
    auto go = [&](BuildingId id) {
        if (id == kNoBuilding) return false;
        dest = building_pos(s, id);
        return true;
    };
    switch (d.action) {
        case ActionType::Work: {
            const auto& c = m.people[a];
            const Occupation job = c.job == Occupation::None ? vacancy_for(s, a) : c.job;
            switch (job) {
                case Occupation::Shopkeeper: return go(district_of(s, a).market);
                case Occupation::Doctor: return go(district_of(s, a).clinic);
                case Occupation::Teacher: return go(district_of(s, a).school);
                case Occupation::Remote: return go(s.pop.home[a]);
                case Occupation::Farmer: {
                    const Vec2i from = s.pop.home[a] != kNoBuilding ? building_pos(s, s.pop.home[a]) : s.pop.pos[a];
                    if (auto f = field_near(s, from)) { dest = *f; return true; }
                    return false;
                }
                case Occupation::Sawyer: case Occupation::Quarrier: case Occupation::Brickmaker:
                case Occupation::Baker: case Occupation::Cook: case Occupation::ShopAssistant: {
                    if (c.job == job) return go(c.workplace);
                    const auto slot = free_slot(s, a);
                    return slot && go(slot->second);
                }
                case Occupation::Builder: case Occupation::PublicWorker: {
                    if (const Building* site = site_any_near(s, s.pop.pos[a], 30, true)) { dest = site->pos; return true; }
                    const Vec2i centre = m.districts.size() > 1 ? building_pos(s, district_of(s, a).market) : s.world.plaza();
                    if (auto t = track_near(s, centre)) { dest = *t; return true; }
                    return go(m.town_hall);
                }
                default: return false;
            }
        }
        case ActionType::Buy: case ActionType::Sell:
            if (d.target != kNoAgent && d.item == kNoItem) {
                dest = s.pop.pos[d.target];
                return true;
            }
            if (const auto good = good_of_item(d.item); good && d.action == ActionType::Buy) {
                const auto seller = commerce_seller(s, a, *good);
                if (seller) dest = *seller;
                return seller.has_value();
            }
            return go(district_of(s, a).market);
        case ActionType::Vote:
            return go(m.districts.size() > 1 ? district_of(s, a).school : m.town_hall);
        case ActionType::RunForOffice: case ActionType::ProposeLaw: return go(m.town_hall);
        case ActionType::VoteLaw:
            return (m.people[a].devices & device_bit(Item::Phone)) ? false : go(m.town_hall);
        case ActionType::Worship: return go(district_of(s, a).church);
        case ActionType::Study: return go(district_of(s, a).school);
        case ActionType::SeeDoctor: return go(district_of(s, a).clinic);
        default: return false;
    }
}

void modern_complete(WorldState& s, AgentId a) {
    auto& m = M(s);
    auto& pop = s.pop;
    auto& st = pop.action[a];
    const Decision d = st.decision;
    auto& c = m.people[a];
    const Tick now = s.now();

    switch (st.type) {
        case ActionType::Work: {
            if (c.shifts_today >= kShiftsPerDay) { action_failed(s, a, "already worked two shifts today"); return; }
            if (c.job == Occupation::None) {
                c.job = vacancy_for(s, a);
                if (is_production_job(c.job) || is_commerce_job(c.job))
                    if (const auto slot = free_slot(s, a)) c.workplace = slot->second;
                ++m.counters.jobs_taken;
                s.emit(SimEvent{now, EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, pop.pos[a],
                                static_cast<std::uint32_t>(c.job), std::format("became a {}", occupation_name(c.job))});
            } else if (c.job == Occupation::PublicWorker) {
                // Public work is a floor: a real vacancy is taken as soon as there is one.
                const Occupation real = vacancy_for(s, a, false, any_free_slot(s));
                if (real != Occupation::Farmer) {
                    c.job = real;
                    if (is_production_job(c.job) || is_commerce_job(c.job))
                        if (const auto slot = free_slot(s, a)) c.workplace = slot->second;
                    ++m.counters.jobs_taken;
                    s.emit(SimEvent{now, EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, pop.pos[a],
                                    static_cast<std::uint32_t>(c.job), std::format("left public work to become a {}", occupation_name(c.job))});
                }
            }
            ++c.shifts_today;
            ++m.counters.shifts;
            pop.needs[a].fatigue = std::min(100.0f, pop.needs[a].fatigue + 6.0f);
            RewardVector r = RewardVector{}.with(Drive::Achievement, 0.2f);
            std::string outcome;
            const float skill_pay = c.job == Occupation::PublicWorker ? 1.0f : 1.0f + 0.5f * c.education;
            switch (c.job) {
                case Occupation::Farmer: {
                    const float skill = pop.skills[a].gather[idx(Resource::Food)];
                    Productivity& farm = farm_productivity(s, district_index(s, a));
                    int want = productive_output(s, farm, 5 + static_cast<int>(std::lround(5.0f * skill)));
                    const int planned = want;
                    int got = 0;
                    const int room = kCarryCap - inventory_total(pop.inventory[a]);
                    want = std::min(want, room);
                    for (int y = -kFieldReach; y <= kFieldReach && got < want; ++y)
                        for (int x = -kFieldReach; x <= kFieldReach && got < want; ++x) {
                            const Vec2i p{static_cast<std::int16_t>(pop.pos[a].x + x), static_cast<std::int16_t>(pop.pos[a].y + y)};
                            if (!s.world.in_bounds(p)) continue;
                            Tile& t = s.world.at(p);
                            if (t.terrain != Terrain::Field || t.amount == 0) continue;
                            const int take = std::min<int>(t.amount, want - got);
                            t.amount = static_cast<std::uint16_t>(t.amount - take);
                            got += take;
                        }
                    productivity_unmade(farm, planned - got);
                    pop.inventory[a][idx(Resource::Food)] = static_cast<std::uint16_t>(pop.inventory[a][idx(Resource::Food)] + got);
                    pop.skills[a].gather[idx(Resource::Food)] = std::min(1.0f, skill + 0.02f);
                    st.amount = static_cast<std::uint16_t>(got);
                    r.with(Drive::Wealth, static_cast<float>(got) / 6.0f);
                    outcome = std::format("harvested {} food in the fields", got);
                    m.day_output += std::llround(got * outside_cost(s, Resource::Food));
                    // The fields pay no wage: with nothing harvested the farmer has no income, so the benefit applies.
                    if (got == 0) {
                        c.job = Occupation::None;
                        s.emit(SimEvent{now, EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, pop.pos[a],
                                        static_cast<std::uint32_t>(Occupation::None), "left: the fields gave nothing"});
                    }
                    break;
                }
                case Occupation::Shopkeeper: {
                    const auto& here = district_of(s, a);
                    Building* mk = market_of(s, a);
                    int ordered = 0;
                    std::int64_t& purse = market_purse(s, a);
                    std::int64_t cost = 0;
                    for (auto [res, target] : {std::pair{Resource::Food, here.food_target}, std::pair{Resource::Water, here.water_target}}) {
                        const double unit = outside_cost(s, res);
                        const bool empty = mk->storage[idx(res)] == 0;
                        int want = std::max(0, target - static_cast<int>(mk->storage[idx(res)]));
                        const int asked = want;
                        want = static_cast<int>(std::min<std::int64_t>(want, static_cast<std::int64_t>(std::max<double>(0.0, purse / unit))));
                        while (want > 0 && std::llround(want * unit) > purse) --want;
                        if (want < asked && regime_on(s, Switch::PublicMarkets)) m.regime.counters.restock_short += static_cast<std::uint64_t>(asked - want);
                        if (want <= 0) continue;
                        const std::int64_t bill = std::llround(want * unit);
                        mk->storage[idx(res)] = static_cast<std::uint16_t>(mk->storage[idx(res)] + want);
                        s.ledger.imported[idx(res)] += want;
                        purse -= bill;
                        cost += bill;
                        ordered += want;
                        prices_note_restock(s, district_index(s, a), res, want, bill, empty);
                    }
                    m.ledger.outflow += cost;
                    m.counters.imports += cost;
                    // Building materials are traded at the town centre's market only.
                    if (district_index(s, a) == 0) restock_materials(s, a, shop_food_reserve(s));
                    if (ordered > 0) ++m.counters.restocks;
                    r.with(Drive::Wealth, 0.2f);
                    outcome = ordered > 0 ? std::format("restocked the market with {} units for {}", ordered, money_str(cost))
                                          : "kept the market open; shelves were full";
                    break;
                }
                case Occupation::Builder: case Occupation::PublicWorker: {
                    std::string what = "maintained the village buildings";
                    if (Building* site = const_cast<Building*>(site_any_near(s, pop.pos[a], 2, true))) {
                        supply_site(s, *site);
                        const int work = static_cast<int>(std::lround(kBuilderShiftLabour * (1.0f + 0.5f * pop.skills[a].building)));
                        int labour = std::min(site_labour_allowed(s, *site), site->labour + work);
                        if (labour > site->labour) labour = site->labour + pay_site_labour(s, *site, labour - site->labour);
                        site->labour = static_cast<std::uint16_t>(labour);
                        const bool finished = site->labour >= spec_of(site->kind).labour && site_materials_in(s, *site);
                        if (finished) finish_site(s, a, *site, now, true);
                        what = finished ? std::format("finished building the {} at ({},{})", to_string(site->kind), site->pos.x, site->pos.y)
                                        : std::format("worked on the {} site at ({},{})", to_string(site->kind), site->pos.x, site->pos.y);
                    } else if (Vec2i street{}; m.lot_extensions_owed > 0 && extend_street(s, a, &street)) {
                        what = std::format("extended the street at ({},{})", street.x, street.y);
                    } else if (s.world.at(pop.pos[a]).road == kTrack && pavable(s, pop.pos[a])) {
                        s.ledger.imported[idx(Resource::Stone)] += kRoadStone;
                        s.ledger.transformed[idx(Resource::Stone)] += kRoadStone;
                        s.world.at(pop.pos[a]).road = kPaved;
                        what = std::format("paved the track at ({},{})", pop.pos[a].x, pop.pos[a].y);
                    }
                    pop.skills[a].building = std::min(1.0f, pop.skills[a].building + 0.02f);
                    outcome = what;
                    break;
                }
                case Occupation::Sawyer: case Occupation::Quarrier: case Occupation::Brickmaker:
                    outcome = production_shift(s, a);
                    r.with(Drive::Wealth, is_production_job(c.job) ? 0.4f : -0.3f);
                    break;
                case Occupation::Baker: case Occupation::Cook: case Occupation::ShopAssistant: {
                    bool worked = true;
                    outcome = commerce_shift(s, a, &worked);
                    if (!worked) {
                        --m.counters.shifts;
                        r = RewardVector{};
                    } else {
                        r.with(Drive::Wealth, is_commerce_job(c.job) ? 0.4f : -0.3f);
                    }
                    break;
                }
                case Occupation::Doctor: outcome = "attended at the clinic"; break;
                case Occupation::Teacher: outcome = "taught at the school"; break;
                case Occupation::Remote: outcome = "worked online from home"; break;
                default: outcome = "worked"; break;
            }
            std::int64_t gross = static_cast<std::int64_t>(std::lround(static_cast<float>(job_base_wage(s, c.job)) * skill_pay));
            if (town_pays(s, c.job)) gross = regulated_wage(s, gross);
            if (gross > 0) {
                if (town_pays(s, c.job)) {
                    const std::int64_t paid = pay_from_town(s, gross);
                    if (c.job == Occupation::PublicWorker) {
                        ++m.regime.counters.guarantee_shifts;
                        m.regime.counters.guarantee_paid += paid;
                        m.regime.counters.guarantee_unpaid += paid < gross;
                    }
                    if (paid < gross) {
                        ++m.counters.shifts_unpaid;
                        pop.emotions[a].anger = std::min(1.0f, pop.emotions[a].anger + 0.2f);
                        c.money += paid;
                        c.earned += paid;
                        m.counters.wages_paid += paid;
                        r.with(Drive::Wealth, -0.3f);
                        outcome += std::format("; the town could pay only {} of {}", money_str(paid), money_str(gross));
                        if (c.job == Occupation::PublicWorker) {
                            c.job = Occupation::None;
                            s.emit(SimEvent{now, EventKind::JobChanged, a, kNoAgent, Resource::Count, 0, pop.pos[a],
                                            static_cast<std::uint32_t>(Occupation::None), "left public work: the town could not pay"});
                        }
                    } else {
                        earn(s, a, gross, false, true);
                        if (c.job == Occupation::Shopkeeper) m.regime.counters.shop_wages += gross;
                        r.with(Drive::Wealth, 0.5f);
                        outcome += std::format("; paid {}", money_str(gross));
                    }
                } else {
                    earn(s, a, gross, true, true);
                    m.counters.exports += gross;
                    r.with(Drive::Wealth, 0.6f);
                    outcome += std::format("; earned {} before tax", money_str(gross));
                }
            }
            action_succeeded(s, a, r, outcome);
            return;
        }
        case ActionType::Buy: {
            if (d.target != kNoAgent && d.item == kNoItem) { informal_complete(s, a, d); return; }
            if (const auto good = good_of_item(d.item)) { commerce_buy(s, a, *good, d.amount); return; }
            if (d.item != kNoItem) {
                const auto item = static_cast<Item>(d.item);
                const int price = item_price(item);
                c.money -= price;
                c.devices |= device_bit(item);
                m.ledger.outflow += price;
                m.counters.imports += price;
                ++m.counters.items_bought;
                pop.emotions[a].happiness = std::min(1.0f, pop.emotions[a].happiness + 0.1f);
                action_succeeded(s, a, RewardVector{}.with(Drive::Comfort, 0.4f).with(Drive::Wealth, -0.3f),
                                 std::format("bought a {} for {}", item_name(item), money_str(price)));
                return;
            }
            const auto& here = district_of(s, a);
            Building* mk = market_of(s, a);
            const AgentId shop = holder_at(s, Occupation::Shopkeeper, district_index(s, a));
            const int price = d.resource == Resource::Food ? here.food_price : here.water_price;
            const int n = std::max<int>(1, d.amount);
            const std::int64_t cost = static_cast<std::int64_t>(price) * n;
            const AgentId payer = payer_for(s, a, cost);
            if (payer == kNoAgent) { action_failed(s, a, "not enough money"); return; }
            mk->storage[idx(d.resource)] = static_cast<std::uint16_t>(mk->storage[idx(d.resource)] - n);
            pop.inventory[a][idx(d.resource)] = static_cast<std::uint16_t>(pop.inventory[a][idx(d.resource)] + n);
            m.people[payer].money -= cost;
            market_purse(s, shop) += cost;
            if (!regime_on(s, Switch::PublicMarkets)) m.people[shop].earned += cost;
            m.market.day_sales += cost;
            m.day_output += cost;
            ++m.counters.purchases;
            st.amount = static_cast<std::uint16_t>(n);
            if (shop != a) s.social.interact(a, shop, Interaction{0.05f, 0.02f, 0.01f, true, false}, now);
            action_succeeded(s, a, RewardVector{}.with(Drive::Survival, 0.3f).with(Drive::Wealth, -0.05f * static_cast<float>(n)),
                             std::format("bought {} {} for {}", n, resource_name(d.resource), money_str(cost)));
            return;
        }
        case ActionType::Sell: {
            if (d.target != kNoAgent) { informal_complete(s, a, d); return; }
            Building* mk = market_of(s, a);
            const AgentId shop = holder_at(s, Occupation::Shopkeeper, district_index(s, a));
            const int n = std::max<int>(1, d.amount);
            const std::int64_t pay = std::llround(n * outside_cost(s, Resource::Food));
            pop.inventory[a][idx(Resource::Food)] = static_cast<std::uint16_t>(pop.inventory[a][idx(Resource::Food)] - n);
            mk->storage[idx(Resource::Food)] = static_cast<std::uint16_t>(mk->storage[idx(Resource::Food)] + n);
            market_purse(s, shop) -= pay;
            c.money += pay;
            c.earned += pay;
            ++m.counters.sales;
            st.amount = static_cast<std::uint16_t>(n);
            s.social.interact(a, shop, Interaction{0.05f, 0.03f, 0.02f, true, false}, now);
            s.social.interact(shop, a, Interaction{0.05f, 0.03f, 0.02f, true, false}, now);
            action_succeeded(s, a, RewardVector{}.with(Drive::Wealth, 0.1f * static_cast<float>(n)),
                             std::format("sold {} food to the market for {}", n, money_str(pay)));
            return;
        }
        case ActionType::Call: {
            const AgentId b = d.target;
            if (!pop.alive[b] || pop.action[b].type == ActionType::Sleep) { action_failed(s, a, "nobody answered"); return; }
            const float aff = 0.03f + 0.03f * pop.personality[b].get(Trait::Agreeableness);
            s.social.interact(a, b, Interaction{0.06f, 0.02f, aff, false, false}, now);
            s.social.interact(b, a, Interaction{0.06f, 0.02f, aff, false, false}, now);
            const float relief = 0.6f * (10.0f + 15.0f * pop.personality[a].get(Trait::Extraversion));
            pop.needs[a].loneliness = std::max(0.0f, pop.needs[a].loneliness - relief);
            pop.needs[b].loneliness = std::max(0.0f, pop.needs[b].loneliness - 0.6f * relief);
            s.memory.record(a, MemoryItem{now, MemoryKind::Talked, b, Resource::Count, 0, pop.pos[a], 0.15f, aff});
            s.memory.record(b, MemoryItem{now, MemoryKind::Talked, a, Resource::Count, 0, pop.pos[b], 0.15f, aff});
            ++pop.messages_today[a];
            ++m.counters.calls;
            ++s.counters.talks;
            s.emit(SimEvent{now, EventKind::Talk, a, b, Resource::Count, 0, pop.pos[a], 1, d.reason});
            mind_conversation(s, a, b);
            modern_conversation(s, a, b, 0.7f, false);
            modern_conversation(s, b, a, 0.7f, false);
            action_succeeded(s, a, RewardVector{}.with(Drive::Belonging, relief / 25.0f + aff), std::format("phoned #{}", b));
            return;
        }
        case ActionType::Vote: {
            auto& t = m.town;
            const auto it = std::find(t.candidates.begin(), t.candidates.end(), d.target);
            ++t.tally[static_cast<std::size_t>(it - t.candidates.begin())];
            c.voted |= kVotedElection;
            ++m.counters.ballots;
            action_succeeded(s, a, RewardVector{}.with(Drive::Belonging, 0.1f).with(Drive::Achievement, 0.1f), "voted in the election");
            return;
        }
        case ActionType::VoteLaw: {
            auto& p = m.town.proposal;
            if (d.ballot > 0) ++p.yes;
            else ++p.no;
            c.voted |= kVotedLaw;
            ++m.counters.law_ballots;
            if (p.proposer != kNoAgent && p.proposer != a && pop.alive[p.proposer])
                s.social.interact(a, p.proposer, Interaction{0.02f, d.ballot > 0 ? 0.03f : -0.03f, d.ballot > 0 ? 0.02f : -0.02f, false, false}, now);
            action_succeeded(s, a, RewardVector{}.with(Drive::Belonging, 0.1f),
                             std::format("voted {} on the {} law", d.ballot > 0 ? "yes" : "no", law_name(p.kind)));
            return;
        }
        case ActionType::RunForOffice: {
            m.town.candidates.push_back(a);
            m.town.tally.push_back(0);
            ++m.counters.candidacies;
            s.emit(SimEvent{now, EventKind::Candidacy, a, kNoAgent, Resource::Count, 0, pop.pos[a], 0, d.reason});
            action_succeeded(s, a, RewardVector{}.with(Drive::Achievement, 0.4f), "registered as a candidate for mayor");
            return;
        }
        case ActionType::ProposeLaw: {
            auto& p = m.town.proposal;
            p = LawProposal{};
            p.open = true;
            p.kind = static_cast<LawKind>(d.law);
            p.value = d.law_value;
            p.proposer = a;
            p.opened_day = s.world.clock.day();
            p.closes_day = p.opened_day + years_to_days(s, s.cfg.modern.law_vote_years);
            ++m.counters.laws_proposed;
            const int cur = law_value(s, p.kind);
            s.emit(SimEvent{now, EventKind::LawProposed, a, kNoAgent, Resource::Count, p.value, pop.pos[a], static_cast<std::uint32_t>(d.law),
                            std::format("{} {} -> {}: {}", law_name(p.kind), cur, p.value, d.reason)});
            action_succeeded(s, a, RewardVector{}.with(Drive::Achievement, 0.3f),
                             std::format("proposed {} {} -> {}", law_name(p.kind), cur, p.value));
            return;
        }
        case ActionType::Worship: {
            const float faith = c.culture[static_cast<std::size_t>(CultureDim::Religiosity)];
            auto& e = pop.emotions[a];
            e.stress = std::max(0.0f, e.stress - 0.2f * faith);
            e.happiness = std::min(1.0f, e.happiness + 0.05f + 0.1f * faith);
            pop.needs[a].loneliness = std::max(0.0f, pop.needs[a].loneliness - 10.0f);
            for (CultureDim dim : {CultureDim::Religiosity, CultureDim::Tradition}) {
                float& v = c.culture[static_cast<std::size_t>(dim)];
                v = clamp01(v + 0.01f * (1.0f - v));
            }
            s.grid.for_each_in_radius(pop.pos[a], 2, [&](AgentId b) {
                if (b == a || !pop.alive[b] || pop.action[b].type != ActionType::Worship) return;
                s.social.interact(a, b, Interaction{0.05f, 0.03f, 0.03f, true, false}, now);
                modern_conversation(s, b, a, 0.5f);
            });
            ++m.counters.worship;
            action_succeeded(s, a, RewardVector{}.with(Drive::Belonging, 0.1f + 0.3f * faith).with(Drive::Comfort, 0.2f * faith), "went to church");
            return;
        }
        case ActionType::Study: {
            const bool teacher = on_duty(s, Occupation::Teacher, district_of(s, a).school);
            const float gain = (teacher ? 0.03f : 0.01f) * (pop.stage(a) == LifeStage::Child ? 1.0f : 0.5f);
            c.education = clamp01(c.education + gain);
            pop.skills[a].social = std::min(1.0f, pop.skills[a].social + 0.005f);
            ++m.counters.study;
            action_succeeded(s, a, RewardVector{}.with(Drive::Knowledge, 0.3f + (teacher ? 0.3f : 0.0f)),
                             std::format("studied at school{} (education {:.2f})", teacher ? " with the teacher" : " alone", c.education));
            return;
        }
        case ActionType::SeeDoctor: {
            if (!on_duty(s, Occupation::Doctor, district_of(s, a).clinic)) { action_failed(s, a, "no doctor on duty at the clinic"); return; }
            const float before = pop.health[a];
            pop.health[a] = std::min(100.0f, pop.health[a] + 30.0f);
            if (c.sick()) {
                Rng rng(mix_seed(s.cfg.simulation.seed, 0xD0C ^ a), now);
                if (rng.chance(0.7f)) {
                    ++m.counters.treated;
                    get_well(s, a, "treated at the clinic");
                }
            }
            pop.emotions[a].fear = std::max(0.0f, pop.emotions[a].fear - 0.2f);
            if (AgentId doc = holder_at(s, Occupation::Doctor, district_index(s, a)); doc != kNoAgent && doc != a) {
                s.social.interact(a, doc, Interaction{0.05f, 0.06f, 0.04f, true, false}, now);
                s.social.interact(doc, a, Interaction{0.05f, 0.02f, 0.02f, true, false}, now);
            }
            ++m.counters.doctor_visits;
            action_succeeded(s, a, RewardVector{}.with(Drive::Survival, (pop.health[a] - before) / 30.0f),
                             std::format("seen at the clinic, health {:.0f}", pop.health[a]));
            return;
        }
        case ActionType::Leisure: {
            const float tech = c.culture[static_cast<std::size_t>(CultureDim::Technology)];
            const bool screens = (c.devices & (device_bit(Item::Phone) | device_bit(Item::Computer))) != 0;
            auto& e = pop.emotions[a];
            e.stress = std::max(0.0f, e.stress - 0.1f);
            pop.needs[a].fatigue = std::max(0.0f, pop.needs[a].fatigue - 5.0f);
            ++m.counters.leisure;
            action_succeeded(s, a, RewardVector{}.with(Drive::Comfort, 0.3f + (screens ? 0.2f * tech : 0.0f)),
                             screens ? "spent some free time online" : "spent some free time");
            return;
        }
        default:
            break;
    }
    action_failed(s, a, "unhandled action");
}

// --- cognition -----------------------------------------------------------------------------------------------------

void modern_observe(const WorldState& s, AgentId a, ModernView& v) {
    const auto& m = M(s);
    if (!m.active()) return;
    const auto& c = m.people[a];
    v.on = true;
    v.job = c.job;
    v.money = c.money;
    v.spendable = spendable(s, a);
    v.devices = c.devices;
    v.education = c.education;
    v.culture = c.culture;
    v.faith = c.faith;
    v.sick_days = c.sick_days;
    v.shifts_left = kShiftsPerDay - c.shifts_today;
    v.work_hours = work_hours(s);
    const auto& here = district_of(s, a);
    v.districts = static_cast<int>(m.districts.size());
    v.market_distance = distance_to(s, a, here.market);
    v.town_hall_distance = distance_to(s, a, m.town_hall);
    v.clinic_distance = distance_to(s, a, here.clinic);
    v.school_distance = distance_to(s, a, here.school);
    v.church_distance = distance_to(s, a, here.church);
    v.food_price = here.food_price;
    v.water_price = here.water_price;
    v.sell_price = static_cast<int>(std::llround(outside_cost(s, Resource::Food)));
    if (const Building* mk = market_of(s, a)) {
        v.market_food = mk->storage[idx(Resource::Food)];
        v.market_water = mk->storage[idx(Resource::Water)];
    }
    v.market_open = holder_at(s, Occupation::Shopkeeper, district_index(s, a)) != kNoAgent;
    if (!v.market_open) v.market_food = v.market_water = 0;
    informal_observe(s, a, v.street_sellers, v.street_buyers);
    for (std::size_t i = 0; i < kItemCount; ++i) v.item_price[i] = item_price(static_cast<Item>(i));
    v.doctor_on_duty = on_duty(s, Occupation::Doctor, here.clinic);
    v.teacher_on_duty = on_duty(s, Occupation::Teacher, here.school);
    v.mayor = m.town.mayor;
    if (v.mayor != kNoAgent) v.mayor_name = s.pop.names[v.mayor];
    v.is_mayor = m.town.mayor == a;
    v.treasury = m.town.treasury;
    v.tax_pct = m.town.tax_pct;
    for (std::size_t k = 0; k < kLawKindCount; ++k) {
        v.law_now[k] = law_value(s, static_cast<LawKind>(k));
        if (law_offered(s, static_cast<LawKind>(k))) v.laws_offered = static_cast<std::uint16_t>(v.laws_offered | (1u << k));
    }
    v.own_wage = shift_wage(s, a);
    if (m.town.proposal.open && m.town.proposal.kind == LawKind::PayBand) v.wage_floor = band_floor(s);
    if (v.is_mayor) {
        v.fund = m.regime.fund;
        std::int64_t workers = 0;
        for (AgentId x = 0; x < s.pop.size(); ++x) workers += s.pop.alive[x] && m.people[x].job == Occupation::PublicWorker;
        const auto year = static_cast<std::int64_t>(std::max(1.0f, s.cfg.life.days_per_year));
        v.guarantee_raise_year = 10 * 2 * std::max<std::int64_t>(1, workers) * year;
        const int term = static_cast<int>(std::lround(s.cfg.modern.term_years * std::max(0.01f, s.cfg.life.days_per_year)));
        v.graft_found_this_term = std::ranges::any_of(m.economy.grafts, [&](const Graft& g) {
            return g.found_day >= 0 && g.found_day >= s.world.clock.day() - std::max(1, term);
        });
    }
    v.benefit = m.town.benefit;
    v.election_day = m.town.election_day;
    v.campaign_open = campaign_open(s);
    v.election_today = election_today(s);
    v.voted = (c.voted & kVotedElection) != 0;
    v.law_voted = (c.voted & kVotedLaw) != 0;
    v.proposal = m.town.proposal;
    for (AgentId cand : m.town.candidates) {
        v.is_candidate |= cand == a;
        const auto* r = s.social.find(a, cand);
        v.candidates.push_back(ModernContact{cand, s.pop.names[cand], r ? r->affinity : 0.0f, r ? r->trust : 0.0f});
    }
    if (adult(s, a) && c.job != Occupation::Retired) {
        const Occupation job = c.job == Occupation::None ? vacancy_for(s, a) : c.job;
        v.vacancy = c.job == Occupation::None ? job : Occupation::None;
        Decision probe;
        probe.action = ActionType::Work;
        v.can_work = v.work_hours && v.shifts_left > 0 && modern_validate(s, a, probe).ok;
    }
    if (c.devices & device_bit(Item::Phone)) {
        for (const auto& r : s.social.of(a)) {
            if (r.other >= s.pop.size() || !s.pop.alive[r.other] || !(m.people[r.other].devices & device_bit(Item::Phone))) continue;
            if (s.pop.action[r.other].type == ActionType::Sleep) continue;
            v.contacts.push_back(ModernContact{r.other, s.pop.names[r.other], r.affinity, r.trust});
        }
        std::sort(v.contacts.begin(), v.contacts.end(), [](const ModernContact& x, const ModernContact& y) {
            return x.affinity != y.affinity ? x.affinity > y.affinity : x.id < y.id;
        });
        if (v.contacts.size() > kMaxContacts) v.contacts.resize(kMaxContacts);
    }
    observe_enterprises(s, a, v);
}

void modern_affordances(const AgentObservation& o, std::vector<ActionType>& out) {
    const auto& v = o.modern;
    if (!v.on) return;
    const bool grown = o.stage == LifeStage::Adult || o.stage == LifeStage::Elder;
    if (v.can_work) out.push_back(ActionType::Work);
    const bool affordable = v.spendable >= std::min(v.food_price, v.water_price);
    bool any_item = false;
    for (std::size_t i = 0; i < kItemCount; ++i)
        any_item |= !(v.devices & device_bit(static_cast<Item>(i))) && v.money >= v.item_price[i] && (grown || static_cast<Item>(i) != Item::Car);
    const bool stocked = v.market_food > 0 || v.market_water > 0;
    const bool room = inventory_total(o.inventory) < kCarryCap;
    const bool street_buy = room && std::any_of(v.street_sellers.begin(), v.street_sellers.end(), [&](const StreetPeer& p) {
        return (p.food > 0 && v.spendable >= p.ask_food) || (p.water > 0 && v.spendable >= p.ask_water);
    });
    if ((v.market_distance >= 0 && ((affordable && stocked && room) || any_item)) || street_buy) out.push_back(ActionType::Buy);
    if ((v.market_distance >= 0 && v.market_open && v.job != Occupation::Shopkeeper && o.inventory[idx(Resource::Food)] > 0) ||
        !v.street_buyers.empty())
        out.push_back(ActionType::Sell);
    if (!v.contacts.empty() && o.messages_left > 0) out.push_back(ActionType::Call);
    if (grown && v.election_today && !v.voted && !v.candidates.empty()) out.push_back(ActionType::Vote);
    if (grown && v.proposal.open && !v.law_voted) out.push_back(ActionType::VoteLaw);
    if (grown && v.campaign_open && !v.is_candidate && v.candidates.size() < kMaxCandidates) out.push_back(ActionType::RunForOffice);
    if (v.is_mayor && !v.proposal.open) out.push_back(ActionType::ProposeLaw);
    if (v.church_distance >= 0) out.push_back(ActionType::Worship);
    if (v.school_distance >= 0 && o.stage != LifeStage::Elder) out.push_back(ActionType::Study);
    if (v.clinic_distance >= 0 && v.job != Occupation::Doctor && (o.health < 95.0f || v.sick_days > 0))
        out.push_back(ActionType::SeeDoctor);
    out.push_back(ActionType::Leisure);
}

namespace {

std::string street_offers(const std::vector<StreetPeer>& peers) {
    std::string out;
    for (const StreetPeer& p : peers) {
        if (p.food > 0) out += std::format("{}#{} food R${}", out.empty() ? "" : ", ", p.id, p.ask_food);
        if (p.water > 0) out += std::format("{}#{} water R${}", out.empty() ? "" : ", ", p.id, p.ask_water);
    }
    return out;
}

}  // namespace

std::string modern_hint(ActionType t, const AgentObservation& o) {
    const auto& v = o.modern;
    switch (t) {
        case ActionType::Work:
            return v.vacancy != Occupation::None
                       ? std::format("go to work; you would start as a {} (4 hours)", occupation_name(v.vacancy))
                       : std::format("work a 4-hour shift as a {} ({} left today)", occupation_name(v.job), v.shifts_left);
        case ActionType::Buy: {
            std::string h = std::format("buy at the market: food R${} or water R${} each (resource, amount), or an item (item: phone R${}, computer R${}, car R${})",
                                        v.food_price, v.water_price, v.item_price[0], v.item_price[1], v.item_price[2]);
            if (!v.street_sellers.empty())
                h += std::format("; or from someone nearby at their price each (target: #id, resource, amount): {}", street_offers(v.street_sellers));
            return h;
        }
        case ActionType::Sell: {
            std::string h = std::format("sell food you carry to the market at R${} each (resource: food, amount)", v.sell_price);
            if (!v.street_buyers.empty())
                h += std::format("; or to someone nearby who needs it, at your price each (target: #id, resource, amount): {}", street_offers(v.street_buyers));
            return h;
        }
        case ActionType::Call: return "phone someone you know, wherever they are (target: #id)";
        case ActionType::Vote:
            return v.districts > 1 ? "vote for mayor at your neighbourhood school today (target: candidate #id)"
                                   : "vote for mayor at the town hall today (target: candidate #id)";
        case ActionType::VoteLaw:
            return std::format("vote on the proposed law: {} from {} to {} (ballot: yes/no)", law_name(v.proposal.kind),
                               v.law_now[static_cast<std::size_t>(v.proposal.kind) % kLawKindCount], v.proposal.value);
        case ActionType::RunForOffice: return std::format("register at the town hall as a candidate for mayor (election on day {})", v.election_day);
        case ActionType::ProposeLaw:
        {
            static constexpr std::array<std::string_view, kLawKindCount> kUnits = {
                "percent income tax", "reais a day to adults without income", "tenths: 30 = the top wage at most 3 times the lowest",
                "thousands of reais an heir may receive", "reais a day for public work", "percent of the fund's return paid out",
                "1 = selling food and water on the street allowed", "percent chance a year that the accounts are checked"};
            std::string laws;
            for (std::size_t k = 0; k < kLawKindCount; ++k) {
                if (!(v.laws_offered & (1u << k))) continue;
                const auto [lo, hi] = law_bounds(static_cast<LawKind>(k));
                laws += std::format("{}{} {}..{} ({}, now {})", laws.empty() ? "" : "; ", kLawNames[k], lo, hi, kUnits[k], v.law_now[k]);
            }
            return std::format("as mayor, put a law to the vote (law, value): {}", laws);
        }
        case ActionType::Worship: return "go to church";
        case ActionType::Study: return v.teacher_on_duty ? "study at the school; the teacher is there" : "study at the school";
        case ActionType::SeeDoctor: return v.doctor_on_duty ? "see the doctor at the clinic (free; the doctor is in)" : "go to the clinic (free; no doctor there right now)";
        case ActionType::Leisure: return "take some free time (rest, music, phone, television)";
        default: return "";
    }
}

std::string modern_prompt(const AgentObservation& o) {
    const auto& v = o.modern;
    if (!v.on) return {};
    std::string p;
    std::string devices;
    for (std::size_t i = 0; i < kItemCount; ++i)
        if (v.devices & device_bit(static_cast<Item>(i))) devices += std::format("{}{}", devices.empty() ? "" : ", ", kItemNames[i]);
    p += std::format("Occupation: {}. Money: R${}. Owns: {}.\n", occupation_name(v.job), v.money, devices.empty() ? "nothing of note" : devices);
    if (v.faith != Faith::None) p += std::format("Religion: {}.\n", faith_name(v.faith));
    if (v.sick_days > 0) p += std::format("You are ill (day {}): weak and feverish; the doctor at the clinic can treat it.\n", v.sick_days);
    p += std::format("Village: mayor {}; income tax {}%, benefit R${}/day for people without income; town funds R${}.\n",
                     v.mayor == kNoAgent ? std::string("none") : std::format("{} (#{})", v.mayor_name, v.mayor), v.tax_pct, v.benefit, v.treasury);
    if (v.election_today || v.campaign_open) {
        std::string c;
        for (const auto& k : v.candidates) c += std::format("{}#{} {}", c.empty() ? "" : ", ", k.id, k.name);
        p += std::format("Election for mayor {}; candidates: {}.\n", v.election_today ? (v.districts > 1 ? "today at the neighbourhood schools" : "today at the town hall") : std::format("on day {}", v.election_day),
                         c.empty() ? "none yet" : c);
    }
    if (v.proposal.open)
        p += std::format("Law being voted: {} from {} to {} (proposed by #{}); {} yes, {} no so far.\n", law_name(v.proposal.kind),
                         v.law_now[static_cast<std::size_t>(v.proposal.kind) % kLawKindCount], v.proposal.value, v.proposal.proposer, v.proposal.yes, v.proposal.no);
    auto dist = [](int d) { return d < 0 ? std::string("none") : std::format("{} tiles", d); };
    p += std::format("Services: market {} (food R${}, {} in stock; water R${}), clinic {} ({}), school {} ({}), church {}, town hall {}.\n",
                     dist(v.market_distance), v.food_price, v.market_food, v.water_price, dist(v.clinic_distance),
                     v.doctor_on_duty ? "doctor in" : "no doctor in now", dist(v.school_distance), v.teacher_on_duty ? "class on" : "no class now",
                     dist(v.church_distance), dist(v.town_hall_distance));
    if (!v.contacts.empty()) {
        std::string c;
        for (const auto& k : v.contacts) c += std::format("{}#{} {}", c.empty() ? "" : ", ", k.id, k.name);
        p += "On your phone: " + c + ".\n";
    }
    return p;
}

void modern_schema(ActionType t, const AgentObservation& o, nlohmann::ordered_json& variants) {
    const auto& v = o.modern;
    auto base = [&]() {
        Json props = Json::object();
        props["action"] = Json{{"const", std::string(action_name(t))}};
        return props;
    };
    auto push = [&](Json props) {
        props["reason"] = Json{{"type", "string"}, {"maxLength", 80}};
        Json required = Json::array();
        for (auto& [k, val] : props.items()) required.push_back(k);
        variants.push_back(Json{{"type", "object"}, {"properties", props}, {"required", required}, {"additionalProperties", false}});
    };
    auto ids = [](const std::vector<ModernContact>& cs) {
        Json e = Json::array();
        for (const auto& c : cs) e.push_back(c.id);
        return Json{{"type", "integer"}, {"enum", e}};
    };
    auto street = [&](const std::vector<StreetPeer>& peers) {
        if (peers.empty()) return;
        Json who = Json::array(), res = Json::array();
        bool food = false, water = false;
        for (const StreetPeer& p : peers) {
            who.push_back(p.id);
            food |= p.food > 0;
            water |= p.water > 0;
        }
        if (food) res.push_back("food");
        if (water) res.push_back("water");
        Json props = base();
        props["target"] = Json{{"type", "integer"}, {"enum", who}};
        props["resource"] = Json{{"type", "string"}, {"enum", res}};
        props["amount"] = Json{{"type", "integer"}, {"minimum", 1}, {"maximum", 5}};
        push(props);
    };
    switch (t) {
        case ActionType::Buy: {
            Json res = Json::array();
            if (v.market_food > 0) res.push_back("food");
            if (v.market_water > 0) res.push_back("water");
            if (!res.empty()) {
                Json props = base();
                props["resource"] = Json{{"type", "string"}, {"enum", res}};
                props["amount"] = Json{{"type", "integer"}, {"minimum", 1}, {"maximum", 10}};
                push(props);
            }
            Json items = Json::array();
            for (std::size_t i = 0; i < kItemCount; ++i)
                if (!(v.devices & device_bit(static_cast<Item>(i))) && v.money >= v.item_price[i]) items.push_back(std::string(kItemNames[i]));
            if (!items.empty()) {
                Json props = base();
                props["item"] = Json{{"type", "string"}, {"enum", items}};
                push(props);
            }
            street(v.street_sellers);
            return;
        }
        case ActionType::Sell: {
            if (v.market_distance >= 0 && v.market_open && o.inventory[idx(Resource::Food)] > 0) {
                Json props = base();
                props["resource"] = Json{{"type", "string"}, {"enum", Json::array({"food"})}};
                props["amount"] = Json{{"type", "integer"}, {"minimum", 1}, {"maximum", std::max(1, std::min(10, static_cast<int>(o.inventory[idx(Resource::Food)])))}};
                push(props);
            }
            street(v.street_buyers);
            return;
        }
        case ActionType::Call: {
            Json props = base();
            props["target"] = ids(v.contacts);
            push(props);
            return;
        }
        case ActionType::Vote: {
            Json props = base();
            props["target"] = ids(v.candidates);
            push(props);
            return;
        }
        case ActionType::VoteLaw: {
            Json props = base();
            props["ballot"] = Json{{"type", "string"}, {"enum", Json::array({"yes", "no"})}};
            push(props);
            return;
        }
        case ActionType::ProposeLaw: {
            Json props = base();
            Json names = Json::array();
            int hi = 0;
            for (std::size_t k = 0; k < kLawKindCount; ++k)
                if (o.modern.laws_offered & (1u << k)) {
                    names.push_back(kLawNames[k]);
                    hi = std::max(hi, law_bounds(static_cast<LawKind>(k)).second);
                }
            props["law"] = Json{{"type", "string"}, {"enum", names}};
            props["value"] = Json{{"type", "integer"}, {"minimum", 0}, {"maximum", hi}};
            push(props);
            return;
        }
        default:
            push(base());
            return;
    }
}

void modern_options(const AgentObservation& o, ActionType t, std::vector<Option>& out) {
    const auto& v = o.modern;
    const auto& p = o.personality;
    const auto& n = o.needs;
    const auto& inv = o.inventory;
    auto culture = [&](CultureDim d) { return v.culture[static_cast<std::size_t>(d)]; };
    auto add = [&](float score, Decision d) {
        d.source = DecisionSource::Utility;
        out.push_back({score, std::move(d)});
    };
    Decision d;
    d.action = t;
    const float consc = p.get(Trait::Conscientiousness), ambition = p.get(Trait::Ambition), extra = p.get(Trait::Extraversion);
    const float urgent = std::max(n.hunger, n.thirst) / 100.0f;
    // In a town of several neighbourhoods the town hall can be a long walk from home and its tap.
    const float to_hall = v.districts > 1 ? 0.01f * static_cast<float>(std::max(0, v.town_hall_distance - 15)) : 0.0f;
    switch (t) {
        case ActionType::Work: {
            const float broke = v.money < 300 ? 0.25f : 0.0f;
            add(0.55f + 0.35f * consc + 0.1f * ambition + broke - 0.6f * std::max(0.0f, urgent - 0.6f) - 0.3f * std::max(0.0f, n.fatigue / 100.0f - 0.6f), d);
            break;
        }
        case ActionType::Buy: {
            for (Resource r : {Resource::Food, Resource::Water}) {
                const int stock = r == Resource::Food ? v.market_food : v.market_water;
                const int price = r == Resource::Food ? v.food_price : v.water_price;
                if (stock == 0 || price <= 0) continue;
                const int carried = inv[idx(r)];
                const float need = r == Resource::Food ? n.hunger / 100.0f : 0.5f * n.thirst / 100.0f;
                const int room = kCarryCap - inventory_total(inv);
                if (carried >= 4 || room <= 0) continue;
                const int afford = static_cast<int>(std::min<std::int64_t>(6, v.spendable / price));
                if (afford <= 0) continue;
                Decision b = d;
                b.resource = r;
                b.amount = static_cast<std::uint16_t>(std::max(1, std::min({afford, stock, 6 - carried, room})));
                add(0.25f + need * 1.1f + (carried == 0 ? 0.25f : 0.0f), b);
            }
            for (Resource r : {Resource::Food, Resource::Water}) {
                const bool food = r == Resource::Food;
                const int carried = inv[idx(r)];
                const int room = kCarryCap - inventory_total(inv);
                if (carried >= 4 || room <= 0) continue;
                const auto seller = std::find_if(v.street_sellers.begin(), v.street_sellers.end(), [&](const StreetPeer& p) {
                    return (food ? p.food : p.water) > 0 && v.spendable >= (food ? p.ask_food : p.ask_water);
                });
                if (seller == v.street_sellers.end()) continue;
                const int ask = food ? seller->ask_food : seller->ask_water;
                const bool shelf_out = (food ? v.market_food : v.market_water) == 0 || v.market_distance < 0 || v.market_distance > 30;
                const float urgency = (food ? n.hunger : n.thirst) / 100.0f;
                Decision b = d;
                b.target = seller->id;
                b.resource = r;
                b.offer_amount = static_cast<std::uint16_t>(ask);
                b.amount = static_cast<std::uint16_t>(std::max<std::int64_t>(1, std::min<std::int64_t>({food ? seller->food : seller->water, room, 6 - carried, 5, v.spendable / ask})));
                add(urgency * (shelf_out ? 1.0f : 0.2f), b);
            }
            const float tech = culture(CultureDim::Technology);
            for (std::size_t i = 0; i < kItemCount; ++i) {
                const auto item = static_cast<Item>(i);
                if ((v.devices & device_bit(item)) || v.money < 3 * v.item_price[i]) continue;
                if (item == Item::Car && o.stage == LifeStage::Child) continue;
                Decision b = d;
                b.item = static_cast<std::uint8_t>(i);
                add(0.05f + 0.25f * tech + (item == Item::Phone ? 0.15f : 0.0f), b);
            }
            break;
        }
        case ActionType::Sell: {
            for (Resource r : {Resource::Food, Resource::Water}) {
                const bool food = r == Resource::Food;
                const int spare = inv[idx(r)] - 2;
                const auto buyer = std::find_if(v.street_buyers.begin(), v.street_buyers.end(), [&](const StreetPeer& p) { return (food ? p.food : p.water) > 0; });
                if (spare <= 0 || buyer == v.street_buyers.end()) continue;
                Decision b = d;
                b.target = buyer->id;
                b.resource = r;
                b.amount = static_cast<std::uint16_t>(std::min(2, spare));
                b.offer_amount = static_cast<std::uint16_t>(food ? buyer->ask_food : buyer->ask_water);
                add(0.6f + 0.2f * ambition - 0.3f * (food ? n.hunger : n.thirst) / 100.0f, b);
            }
            const int spare = inv[idx(Resource::Food)] - 4;
            if (spare <= 0 || !v.market_open || v.market_distance < 0) break;
            d.resource = Resource::Food;
            d.amount = static_cast<std::uint16_t>(std::min(10, spare));
            add(0.35f + 0.05f * static_cast<float>(spare) + (v.job == Occupation::Farmer ? 0.3f : 0.0f), d);
            break;
        }
        case ActionType::Call: {
            const ModernContact* best = nullptr;
            for (const auto& c : v.contacts)
                if (!best || c.affinity + c.trust > best->affinity + best->trust) best = &c;
            if (!best) break;
            const bool someone_near = std::any_of(o.agents.begin(), o.agents.end(), [](const SeenAgent& a) { return !a.asleep; });
            d.target = best->id;
            add(n.loneliness / 100.0f * (0.4f + 0.5f * extra) + 0.15f * culture(CultureDim::Technology) - (someone_near ? 0.2f : 0.0f), d);
            break;
        }
        case ActionType::Vote: {
            const ModernContact* best = nullptr;
            float best_score = -1e9f;
            for (const auto& c : v.candidates) {
                const float score = c.id == o.self ? 10.0f : c.affinity + c.trust;
                if (score > best_score) { best_score = score; best = &c; }
            }
            if (!best) break;
            d.target = best->id;
            add(0.55f + 0.3f * consc + 0.2f * culture(CultureDim::Collectivism), d);
            break;
        }
        case ActionType::VoteLaw: {
            const auto& pr = v.proposal;
            const int cur = v.law_now[static_cast<std::size_t>(pr.kind) % kLawKindCount];
            const float up = pr.value > cur ? 1.0f : -1.0f;
            const float coll = culture(CultureDim::Collectivism) - 0.5f;
            const bool earner = v.job != Occupation::None && v.job != Occupation::Retired && v.job != Occupation::Student;
            const bool poor = v.money < 600;
            float yes = 0.0f;
            // Own interest in a regime law: +0.5 when it pays the voter, -0.5 when it costs them.
            switch (pr.kind) {
                case LawKind::TaxRate: yes = up * (coll + (earner ? -0.25f : 0.1f) + (v.treasury < 3000 ? 0.3f : 0.0f)); break;
                case LawKind::PayBand: {
                    const std::int64_t old_cap = v.wage_floor * cur / 10, new_cap = v.wage_floor * pr.value / 10;
                    const float interest = up < 0 ? (v.own_wage > new_cap ? -0.5f : 0.0f) : (v.own_wage > old_cap ? 0.5f : 0.0f);
                    yes = -up * coll + interest;
                    break;
                }
                case LawKind::InheritanceCap: {
                    const bool saver = v.money > static_cast<std::int64_t>(std::min(cur, pr.value)) * 1000;
                    yes = -up * coll + (saver ? 0.5f * up : 0.0f);
                    break;
                }
                case LawKind::GuaranteeWage: yes = up * (coll + (poor || v.job == Occupation::PublicWorker ? 0.4f : -0.1f)); break;
                case LawKind::DividendShare: yes = up * (coll + (poor ? 0.4f : 0.0f)); break;
                case LawKind::InformalLegal: yes = up * (-coll + (poor || v.job == Occupation::None ? 0.3f : 0.0f)); break;
                case LawKind::Audit: yes = up * (coll + 0.2f); break;
                default: yes = up * (coll + (poor || v.job == Occupation::None ? 0.4f : -0.1f) - (v.treasury < 3000 ? 0.3f : 0.0f));
            }
            yes -= 0.25f * (culture(CultureDim::Tradition) - 0.5f);
            Decision b = d;
            b.ballot = static_cast<std::int8_t>(yes >= 0.0f ? 1 : 0);
            add(0.45f + 0.25f * consc + 0.3f * std::abs(yes) - ((v.devices & device_bit(Item::Phone)) ? 0.0f : to_hall), b);
            break;
        }
        case ActionType::RunForOffice:
            add(-0.1f + 0.45f * ambition * extra + 0.25f * ambition + 0.1f * culture(CultureDim::Collectivism) - to_hall, d);
            break;
        case ActionType::ProposeLaw: {
            const float coll = culture(CultureDim::Collectivism);
            if (v.treasury < 3000 && v.tax_pct < kMaxTax) {
                d.law = static_cast<std::uint8_t>(LawKind::TaxRate);
                d.law_value = static_cast<std::int16_t>(std::min(kMaxTax, v.tax_pct + 5));
                add(0.5f + 0.3f * consc - to_hall, d);
            } else if (v.treasury > 15000 && coll > 0.55f && v.benefit < kMaxBenefit) {
                d.law = static_cast<std::uint8_t>(LawKind::Benefit);
                d.law_value = static_cast<std::int16_t>(std::min(kMaxBenefit, v.benefit + 20));
                add(0.2f + 0.4f * coll - to_hall, d);
            } else if (v.treasury > 15000 && coll < 0.45f && v.tax_pct > 0) {
                d.law = static_cast<std::uint8_t>(LawKind::TaxRate);
                d.law_value = static_cast<std::int16_t>(std::max(0, v.tax_pct - 5));
                add(0.2f + 0.4f * (1.0f - coll) - to_hall, d);
            }
            auto propose = [&](LawKind k, int value, float score) {
                const auto i = static_cast<std::size_t>(k);
                const auto [lo, hi] = law_bounds(k);
                value = std::clamp(value, lo, hi);
                if (!(v.laws_offered & (1u << i)) || value == v.law_now[i]) return;
                Decision r = d;
                r.law = static_cast<std::uint8_t>(k);
                r.law_value = static_cast<std::int16_t>(value);
                add(score - to_hall, r);
            };
            auto now = [&](LawKind k) { return v.law_now[static_cast<std::size_t>(k)]; };
            if (coll > 0.55f) {
                propose(LawKind::PayBand, now(LawKind::PayBand) - 5, 0.2f + 0.4f * coll);
                if (v.treasury >= v.guarantee_raise_year)
                    propose(LawKind::GuaranteeWage, now(LawKind::GuaranteeWage) + 10, 0.18f + 0.4f * coll);
                if (v.fund > 0) propose(LawKind::DividendShare, now(LawKind::DividendShare) + 10, 0.16f + 0.4f * coll);
            } else if (coll < 0.45f) {
                propose(LawKind::PayBand, now(LawKind::PayBand) + 5, 0.2f + 0.4f * (1.0f - coll));
                propose(LawKind::InheritanceCap, now(LawKind::InheritanceCap) + 10, 0.18f + 0.4f * (1.0f - coll));
                if (now(LawKind::InformalLegal) == 0) propose(LawKind::InformalLegal, 1, 0.16f + 0.4f * (1.0f - coll));
            }
            if (v.graft_found_this_term) propose(LawKind::Audit, now(LawKind::Audit) + 10, 0.3f + 0.3f * consc);
            break;
        }
        case ActionType::Worship: {
            const float faith = culture(CultureDim::Religiosity);
            const bool morning = o.hour >= 8 && o.hour <= 11;
            add(-0.15f + 0.5f * faith * (morning ? 1.0f : 0.4f) + 0.2f * o.emotions.stress, d);
            break;
        }
        case ActionType::Study: {
            if (o.stage == LifeStage::Child)
                add((o.hour >= 7 && o.hour <= 15 ? 0.8f : 0.1f) + (v.teacher_on_duty ? 0.3f : 0.0f) + 0.2f * consc, d);
            else
                add(-0.1f + 0.3f * p.get(Trait::Curiosity) * (1.0f - v.education), d);
            break;
        }
        case ActionType::SeeDoctor:
            add((100.0f - o.health) / 100.0f * 1.5f + (v.sick_days > 0 ? 0.9f : 0.0f) + (v.doctor_on_duty ? 0.1f : -0.4f) - 0.1f, d);
            break;
        case ActionType::Leisure: {
            const bool evening = o.hour >= 18 && o.hour <= 22;
            add(0.1f + (evening ? 0.25f : 0.0f) + 0.3f * o.emotions.stress + 0.1f * culture(CultureDim::Technology), d);
            break;
        }
        default:
            break;
    }
}

// --- persistence and reporting -------------------------------------------------------------------------------------

std::string modern_to_blob(const ModernSystem& m) {
    BlobWriter w;
    w.pod<std::uint8_t>(m.enabled ? 1 : 0);
    if (!m.enabled) return std::move(w.out);
    w.pods(m.people);
    w.pod(m.town.treasury);
    w.pod(m.town.tax_pct);
    w.pod(m.town.benefit);
    w.pod(m.town.mayor);
    w.pod(m.town.election_day);
    w.pods(m.town.candidates);
    w.pods(m.town.tally);
    w.pod(m.town.proposal);
    w.pods(m.town.laws);
    w.pods(m.town.elections);
    w.pod(m.market);
    w.pod(m.ledger);
    w.pod(m.counters);
    w.pods(m.days);
    w.pod(m.market_id);
    w.pod(m.town_hall);
    w.pod(m.clinic);
    w.pod(m.school);
    w.pod(m.church);
    w.pod(m.day_output);
    w.pod(m.day_cases);
    w.pod(m.day_illness_deaths);
    w.pod(m.day_conversions);
    w.pod(m.materials);
    w.pods(m.establishments);
    w.pods(m.macro);
    w.pods(m.rich);
    w.pods(m.districts);
    w.pods(m.material_days);
    w.pod(m.material_flow);
    w.pod<std::uint64_t>(m.site_brick.size());
    for (const auto& [id, n] : m.site_brick) {
        w.pod(id);
        w.pod(n);
    }
    w.pod(m.lot_refusal_days);
    w.pod(m.lot_refusals_today);
    w.pod(m.lot_extensions_owed);
    // Field by field: Lease has padding, and a snapshot holds no uninitialised bytes.
    w.pod<std::uint64_t>(m.leases.size());
    for (const Lease& l : m.leases) {
        w.pod(l.building);
        w.pod(l.flat);
        w.pod(l.tenant);
        w.pod(l.rent);
        w.pod(l.since_day);
        w.pod(l.unpaid_days);
        w.pod<std::uint8_t>(l.live ? 1 : 0);
    }
    const HousingCounters& hc = m.housing;
    for (auto v : {hc.blocks_built, hc.leases_signed, hc.evictions}) w.pod(v);
    w.pod(hc.rent_paid);
    w.pod(hc.home_seekers_peak);
    w.pods(m.housing_days);
    w.pods(m.economy.districts);
    w.pod(m.economy.informal);
    w.pods(m.economy.establishments);
    w.pods(m.economy.farms);
    w.pod(m.economy.frontier);
    w.pod(m.economy.investments);
    w.pod(m.economy.investments_won);
    w.pod(m.economy.invested);
    w.pods(m.economy.grafts);
    for (auto v : {m.economy.diverted, m.economy.recovered}) w.pod(v);
    for (auto v : {m.economy.graft_cases, m.economy.graft_detected, m.economy.removals, m.economy.never_found}) w.pod(v);
    w.pods(m.economy.days);
    w.pods(m.commerce.shelves);
    w.pods(m.commerce.people);
    w.pod(m.commerce.ledger);
    w.pod(m.commerce.opened);
    w.pod(m.commerce.closed);
    w.pod(static_cast<std::uint8_t>(m.regime.started));
    w.pod(m.regime.switches);
    w.pod(m.regime.laws);
    w.pod(m.regime.fund);
    w.pod(m.regime.counters);
    w.pods(m.regime.coop);
    w.pods(m.regime.social);
    return std::move(w.out);
}

void modern_from_blob(const std::string& blob, ModernSystem& m) {
    m = ModernSystem{};
    BlobReader r(blob);
    m.enabled = r.pod<std::uint8_t>() != 0;
    if (!m.enabled) return;
    r.pods(m.people);
    m.town.treasury = r.pod<std::int64_t>();
    m.town.tax_pct = r.pod<std::int32_t>();
    m.town.benefit = r.pod<std::int32_t>();
    m.town.mayor = r.pod<AgentId>();
    m.town.election_day = r.pod<std::int32_t>();
    r.pods(m.town.candidates);
    r.pods(m.town.tally);
    m.town.proposal = r.pod<LawProposal>();
    r.pods(m.town.laws);
    r.pods(m.town.elections);
    m.market = r.pod<Market>();
    m.ledger = r.pod<MoneyLedger>();
    m.counters = r.pod<ModernCounters>();
    r.pods(m.days);
    m.market_id = r.pod<BuildingId>();
    m.town_hall = r.pod<BuildingId>();
    m.clinic = r.pod<BuildingId>();
    m.school = r.pod<BuildingId>();
    m.church = r.pod<BuildingId>();
    m.day_output = r.pod<std::int64_t>();
    m.day_cases = r.pod<std::int32_t>();
    m.day_illness_deaths = r.pod<std::int32_t>();
    m.day_conversions = r.pod<std::int32_t>();
    m.materials = r.pod<MaterialLedger>();
    r.pods(m.establishments);
    m.district_of_home.clear();
    // Saved before the macro series or the neighbourhoods existed: the world loads as one neighbourhood.
    if (!r.done()) {
        r.pods(m.macro);
        r.pods(m.rich);
    }
    if (!r.done()) {
        r.pods(m.districts);
        if (!r.done()) {
            r.pods(m.material_days);
            m.material_flow = r.pod<MaterialFlow>();
            if (!r.done()) {
                const auto n = r.pod<std::uint64_t>();
                if (n > (1ull << 30)) throw std::runtime_error("snapshot: implausible modern vector");
                for (std::uint64_t i = 0; i < n; ++i) {
                    const auto id = r.pod<BuildingId>();
                    m.site_brick.emplace_back(id, r.pod<std::uint16_t>());
                }
                if (!r.done()) {
                    m.lot_refusal_days = r.pod<std::array<std::uint16_t, 5>>();
                    m.lot_refusals_today = r.pod<std::uint16_t>();
                    if (!r.done()) m.lot_extensions_owed = r.pod<std::int32_t>();
                    if (!r.done()) {
                        const auto leases = r.pod<std::uint64_t>();
                        if (leases > (1ull << 30)) throw std::runtime_error("snapshot: implausible modern vector");
                        for (std::uint64_t i = 0; i < leases; ++i) {
                            Lease l;
                            l.building = r.pod<BuildingId>();
                            l.flat = r.pod<std::uint8_t>();
                            l.tenant = r.pod<AgentId>();
                            l.rent = r.pod<std::int64_t>();
                            l.since_day = r.pod<std::int32_t>();
                            l.unpaid_days = r.pod<std::int32_t>();
                            l.live = r.pod<std::uint8_t>() != 0;
                            m.leases.push_back(l);
                        }
                        auto& hc = m.housing;
                        hc.blocks_built = r.pod<std::uint64_t>();
                        hc.leases_signed = r.pod<std::uint64_t>();
                        hc.evictions = r.pod<std::uint64_t>();
                        hc.rent_paid = r.pod<std::int64_t>();
                        hc.home_seekers_peak = r.pod<std::int32_t>();
                        if (!r.done()) r.pods(m.housing_days);
                        if (!r.done()) r.pods(m.economy.districts);
                        if (!r.done()) m.economy.informal = r.pod<InformalCounters>();
                        if (!r.done()) {
                            r.pods(m.economy.establishments);
                            r.pods(m.economy.farms);
                            m.economy.frontier = r.pod<float>();
                            m.economy.investments = r.pod<std::uint64_t>();
                            m.economy.investments_won = r.pod<std::uint64_t>();
                            m.economy.invested = r.pod<std::int64_t>();
                        }
                        if (!r.done()) {
                            r.pods(m.economy.grafts);
                            m.economy.diverted = r.pod<std::int64_t>();
                            m.economy.recovered = r.pod<std::int64_t>();
                            m.economy.graft_cases = r.pod<std::uint64_t>();
                            m.economy.graft_detected = r.pod<std::uint64_t>();
                            m.economy.removals = r.pod<std::uint64_t>();
                            m.economy.never_found = r.pod<std::uint64_t>();
                        }
                        if (!r.done()) r.pods(m.economy.days);
                        if (!r.done()) {
                            r.pods(m.commerce.shelves);
                            r.pods(m.commerce.people);
                            m.commerce.ledger = r.pod<GoodsLedger>();
                            m.commerce.opened = r.pod<decltype(m.commerce.opened)>();
                            m.commerce.closed = r.pod<decltype(m.commerce.closed)>();
                            if (m.commerce.shelves.size() > m.establishments.size())
                                throw std::runtime_error("snapshot: more shelves than establishments");
                        }
                        if (!r.done()) {
                            m.regime.started = r.pod<std::uint8_t>() != 0;
                            m.regime.switches = r.pod<std::uint8_t>();
                            m.regime.laws = r.pod<RegimeLaws>();
                            m.regime.fund = r.pod<std::int64_t>();
                            m.regime.counters = r.pod<RegimeCounters>();
                            r.pods(m.regime.coop);
                            r.pods(m.regime.social);
                            if (m.regime.coop.size() > m.establishments.size())
                                throw std::runtime_error("snapshot: more cooperatives than establishments");
                        }
                    }
                }
            }
        }
        return;
    }
    m.districts = {District{m.market_id, m.clinic, m.school, m.church, m.market.food_price, m.market.water_price, kMarketFoodTarget,
                            kMarketWaterTarget}};
}

std::uint64_t modern_hash(const ModernSystem& m) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    auto add = [&](std::uint64_t v) {
        h ^= v;
        h *= 0x100000001B3ull;
    };
    auto addf = [&](float f) { add(std::bit_cast<std::uint32_t>(f)); };
    for (const auto& c : m.people) {
        add(static_cast<std::uint64_t>(c.money));
        add(static_cast<std::uint64_t>(c.job));
        add(c.devices);
        addf(c.education);
        for (float v : c.culture) addf(v);
        for (float v : c.core) addf(v);
        add(static_cast<std::uint64_t>(c.faith));
        add(c.sick_days);
        add(c.immune_days);
        add(c.workplace);
    }
    for (const auto& e : m.establishments) {
        add(e.building);
        add(e.owner);
        for (auto v : {e.cash, e.day_revenue, e.day_costs}) add(static_cast<std::uint64_t>(v));
        add(static_cast<std::uint64_t>(e.opened_day));
        add(static_cast<std::uint64_t>(e.closed_day));
        add(static_cast<std::uint64_t>(e.progress_day));
        add(static_cast<std::uint64_t>(e.progress_mark));
        add(e.losing_days);
        for (auto v : e.stock) add(v);
    }
    add(static_cast<std::uint64_t>(m.town.treasury));
    add(static_cast<std::uint64_t>(m.town.tax_pct));
    add(static_cast<std::uint64_t>(m.town.benefit));
    add(m.town.mayor);
    add(m.town.candidates.size());
    add(m.town.laws.size());
    add(static_cast<std::uint64_t>(m.market.food_price));
    for (AgentId a : m.rich) add(a);
    if (m.districts.size() > 1)
        for (const auto& d : m.districts) {
            for (auto v : {d.market, d.clinic, d.school, d.church}) add(v);
            for (auto v : {d.food_price, d.water_price, d.food_target, d.water_target}) add(static_cast<std::uint64_t>(v));
        }
    if (!m.site_brick.empty()) {
        add(m.site_brick.size());
        for (const auto& [id, n] : m.site_brick) {
            add(id);
            add(n);
        }
    }
    if (m.lot_refusals_recent() > 0) {
        for (auto v : m.lot_refusal_days) add(v);
        add(m.lot_refusals_today);
    }
    if (m.lot_extensions_owed != 0) add(static_cast<std::uint64_t>(m.lot_extensions_owed));
    if (!m.leases.empty()) {
        add(m.leases.size());
        for (const Lease& l : m.leases) {
            add(l.building);
            add(l.flat);
            add(l.tenant);
            add(static_cast<std::uint64_t>(l.rent));
            add(static_cast<std::uint64_t>(l.since_day));
            add(static_cast<std::uint64_t>(l.unpaid_days));
            add(l.live);
        }
    }
    if (const HousingCounters& hc = m.housing; hc.blocks_built || hc.leases_signed || hc.evictions || hc.rent_paid || hc.home_seekers_peak)
        for (auto v : {hc.blocks_built, hc.leases_signed, hc.evictions, static_cast<std::uint64_t>(hc.rent_paid),
                       static_cast<std::uint64_t>(hc.home_seekers_peak)})
            add(v);
    add(m.economy.districts.size());
    for (const DistrictEconomy& e : m.economy.districts)
        for (auto v : {static_cast<std::uint64_t>(e.plan_food), static_cast<std::uint64_t>(e.plan_water),
                       static_cast<std::uint64_t>(e.period_cost_food), static_cast<std::uint64_t>(e.period_cost_water),
                       static_cast<std::uint64_t>(e.period_units_food), static_cast<std::uint64_t>(e.period_units_water),
                       static_cast<std::uint64_t>(e.next_review_day), static_cast<std::uint64_t>(e.stockout_days), e.short_units})
            add(v);
    const InformalCounters& ic = m.economy.informal;
    for (auto v : {ic.sales, ic.fines}) add(v);
    for (std::size_t i = 0; i < 2; ++i)
        for (auto v : {ic.units[i], ic.value[i], ic.official_value[i]}) add(static_cast<std::uint64_t>(v));
    for (const auto* list : {&m.economy.establishments, &m.economy.farms}) {
        add(list->size());
        for (const Productivity& p : *list) {
            addf(p.level);
            addf(p.carry);
            add(std::bit_cast<std::uint64_t>(p.cumulative));
        }
    }
    addf(m.economy.frontier);
    for (auto v : {m.economy.investments, m.economy.investments_won, static_cast<std::uint64_t>(m.economy.invested)}) add(v);
    add(m.economy.grafts.size());
    for (const Graft& g : m.economy.grafts)
        for (auto v : {static_cast<std::uint64_t>(g.amount), static_cast<std::uint64_t>(g.day), static_cast<std::uint64_t>(g.found_day),
                       static_cast<std::uint64_t>(g.who), static_cast<std::uint64_t>(g.known_by), static_cast<std::uint64_t>(g.pool),
                       static_cast<std::uint64_t>(g.detected)})
            add(v);
    for (auto v : {static_cast<std::uint64_t>(m.economy.diverted), static_cast<std::uint64_t>(m.economy.recovered), m.economy.graft_cases,
                   m.economy.graft_detected, m.economy.removals, m.economy.never_found})
        add(v);
    add(m.economy.days.size());
    for (const EconomyDay& d : m.economy.days) {
        addf(d.productivity_mean);
        addf(d.farm_mean);
        for (auto v : {static_cast<std::uint64_t>(d.day), static_cast<std::uint64_t>(d.stockout_districts), d.informal_sales,
                       static_cast<std::uint64_t>(d.informal_value), static_cast<std::uint64_t>(d.diverted),
                       static_cast<std::uint64_t>(d.open_cases), static_cast<std::uint64_t>(d.investments_won)})
            add(v);
    }
    h = commerce_hash(h, m.commerce);
    if (regime_hashed(m.regime)) h = regime_hash(h, m.regime);
    return materials_hash(h, m);
}

std::int64_t modern_money_total(const WorldState& s) {
    std::int64_t total = M(s).town.treasury + M(s).regime.fund;
    for (const auto& c : M(s).people) total += c.money;
    return total + establishment_cash_total(s);
}

bool modern_money_ok(const WorldState& s) { return !M(s).active() || modern_money_total(s) == M(s).ledger.expected(); }

namespace {

constexpr int kPriceWindowFrom = 10, kPriceWindowTo = 60;

nlohmann::json materials_json(const WorldState& s) {
    const auto& m = M(s);
    constexpr std::array<Material, kTradedMaterials> kinds = {Material::Wood, Material::Stone, Material::Brick};
    constexpr std::array<std::string_view, kTradedMaterials> names = {"wood", "stone", "brick"};
    std::array<double, kTradedMaterials> sum{};
    int n = 0;
    for (const auto& d : m.material_days) {
        if (d.day < kPriceWindowFrom || d.day > kPriceWindowTo) continue;
        ++n;
        for (std::size_t i = 0; i < kTradedMaterials; ++i) sum[i] += d.price[i];
    }
    nlohmann::json mean = nlohmann::json::object(), import_cost = nlohmann::json::object(), share = nlohmann::json::object();
    for (std::size_t i = 0; i < kTradedMaterials; ++i) {
        const std::string name(names[i]);
        mean[name] = n > 0 ? nlohmann::json(sum[i] / n) : nlohmann::json(nullptr);
        import_cost[name] = material_import_cost(s, kinds[i]);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const auto supplied = m.material_flow.local[i] + m.material_flow.imported[i];
        share[std::string(names[i])] =
            supplied > 0 ? nlohmann::json(static_cast<double>(m.material_flow.local[i]) / static_cast<double>(supplied)) : nlohmann::json(nullptr);
    }
    int opened = 0, closed = 0, abandoned = 0;
    for (const auto& e : m.establishments) {
        opened += e.opened_day >= 0;
        closed += e.opened_day >= 0 && e.closed_day >= 0;
        abandoned += e.opened_day < 0 && e.closed_day >= 0;
    }
    return {{"price_window", {{"from", kPriceWindowFrom}, {"to", kPriceWindowTo}, {"samples", n}}},
            {"price_mean", mean},
            {"import_cost", import_cost},
            {"establishments", {{"opened", opened}, {"closed", closed}, {"abandoned", abandoned}}},
            {"brick_made", m.materials.brick_made},
            {"brick_imported", m.materials.brick_imported},
            {"local_units", {{"wood", m.material_flow.local[0]}, {"stone", m.material_flow.local[1]}, {"brick", m.material_flow.local[2]}}},
            {"imported_units", {{"wood", m.material_flow.imported[0]}, {"stone", m.material_flow.imported[1]}, {"brick", m.material_flow.imported[2]}}},
            {"local_share", share}};
}

}  // namespace

nlohmann::json modern_json(const WorldState& s) {
    const auto& m = M(s);
    if (!m.active()) return nullptr;
    nlohmann::json jobs = nlohmann::json::object();
    std::array<int, kOccupationCount> by_job{};
    std::array<int, kItemCount> devices{};
    std::array<double, kCultureDims> mean{}, sq{};
    int alive = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a]) continue;
        ++alive;
        const auto& c = m.people[a];
        ++by_job[static_cast<std::size_t>(c.job)];
        for (std::size_t i = 0; i < kItemCount; ++i) devices[i] += (c.devices & device_bit(static_cast<Item>(i))) != 0;
        for (std::size_t d = 0; d < kCultureDims; ++d) {
            mean[d] += c.culture[d];
            sq[d] += static_cast<double>(c.culture[d]) * c.culture[d];
        }
    }
    for (std::size_t i = 0; i < kOccupationCount; ++i) jobs[std::string(kOccupationNames[i])] = by_job[i];
    nlohmann::json culture = nlohmann::json::object();
    for (std::size_t d = 0; d < kCultureDims; ++d) {
        const double mu = alive ? mean[d] / alive : 0.0;
        const double var = alive ? std::max(0.0, sq[d] / alive - mu * mu) : 0.0;
        culture[std::string(kCultureNames[d])] = {{"mean", mu}, {"sd", std::sqrt(var)}};
    }
    std::array<int, kFaithCount> faiths{};
    int sick = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a]) {
            ++faiths[static_cast<std::size_t>(m.people[a].faith)];
            sick += m.people[a].sick();
        }
    nlohmann::json faith = nlohmann::json::object();
    for (std::size_t i = 0; i < kFaithCount; ++i) faith[std::string(kFaithNames[i])] = faiths[i];
    nlohmann::json dev = nlohmann::json::object();
    for (std::size_t i = 0; i < kItemCount; ++i) dev[std::string(kItemNames[i])] = devices[i];
    nlohmann::json laws = nlohmann::json::array();
    for (const auto& l : m.town.laws)
        laws.push_back({{"day", l.day}, {"law", law_name(l.kind)}, {"from", l.previous}, {"to", l.value}, {"yes", l.yes}, {"no", l.no},
                        {"passed", l.passed}, {"proposer", l.proposer == kNoAgent ? -1 : static_cast<int>(l.proposer)}});
    nlohmann::json elections = nlohmann::json::array();
    for (const auto& e : m.town.elections)
        elections.push_back({{"day", e.day}, {"winner", e.winner == kNoAgent ? -1 : static_cast<int>(e.winner)},
                             {"incumbent", e.incumbent == kNoAgent ? -1 : static_cast<int>(e.incumbent)}, {"votes", e.winner_votes},
                             {"turnout", e.turnout}, {"electorate", e.electorate}, {"candidates", e.candidates}});
    const auto& k = m.counters;
    const float gini = m.days.empty() ? 0.0f : m.days.back().gini;
    nlohmann::json macro = nlohmann::json::array();
    for (const auto& d : m.macro)
        macro.push_back({{"day", d.day}, {"alive", d.alive}, {"adults", d.adults}, {"employed", d.employed},
                         {"money_total", d.money_total}, {"median_money", d.median_money}, {"gini", d.gini},
                         {"top1_share", d.top1_share}, {"top01_share", d.top01_share}, {"rich_alive", d.rich_alive},
                         {"rich_money", d.rich_money}, {"food_price", d.food_price}, {"water_price", d.water_price},
                         {"births", d.births}, {"deaths", d.deaths},
                         {"departures", d.departures}, {"rich_left", d.rich_left}});
    const InformalCounters& ic = m.economy.informal;
    auto premium = [&](std::size_t i) { return ic.official_value[i] > 0 ? static_cast<double>(ic.value[i]) / static_cast<double>(ic.official_value[i]) - 1.0 : 0.0; };
    const nlohmann::json informal = {{"legal", informal_legal_now(s)}, {"sales", ic.sales}, {"fines", ic.fines},
                                     {"food", {{"units", ic.units[0]}, {"value", ic.value[0]}, {"premium", premium(0)}}},
                                     {"water", {{"units", ic.units[1]}, {"value", ic.value[1]}, {"premium", premium(1)}}}};
    nlohmann::json by_kind = nlohmann::json::object();
    for (BuildingKind kind : kProductionKinds) {
        double sum = 0.0;
        float best = 0.0f;
        int n = 0;
        for (std::size_t i = 0; i < m.establishments.size() && i < m.economy.establishments.size(); ++i) {
            const Building* b = s.world.building(m.establishments[i].building);
            if (!m.establishments[i].open() || !b || b->kind != kind) continue;
            sum += m.economy.establishments[i].level;
            best = std::max(best, m.economy.establishments[i].level);
            ++n;
        }
        by_kind[to_string(kind)] = {{"open", n}, {"mean", n ? sum / n : 0.0}, {"max", best}};
    }
    nlohmann::json farm_levels = nlohmann::json::array();
    for (const Productivity& f : m.economy.farms) farm_levels.push_back(f.level);
    const nlohmann::json productivity = {{"on", s.cfg.modern.innovation}, {"frontier", m.economy.frontier}, {"by_kind", std::move(by_kind)},
                                         {"farms", std::move(farm_levels)}, {"investments", m.economy.investments},
                                         {"investments_won", m.economy.investments_won}, {"invested", m.economy.invested}};
    nlohmann::json eco_days = nlohmann::json::array();
    for (const EconomyDay& d : m.economy.days)
        eco_days.push_back({{"day", d.day}, {"productivity_mean", d.productivity_mean}, {"farm_mean", d.farm_mean},
                            {"stockout_districts", d.stockout_districts}, {"informal_sales", d.informal_sales},
                            {"informal_value", d.informal_value}, {"diverted", d.diverted}, {"open_cases", d.open_cases},
                            {"investments_won", d.investments_won}});
    nlohmann::json eco_districts = nlohmann::json::array();
    std::uint64_t stockout_days = 0, short_units = 0;
    for (std::size_t i = 0; i < m.economy.districts.size() && i < m.districts.size(); ++i) {
        const DistrictEconomy& e = m.economy.districts[i];
        stockout_days += e.stockout_days;
        short_units += e.short_units;
        eco_districts.push_back({{"food_price", m.districts[i].food_price}, {"water_price", m.districts[i].water_price},
                                 {"stockout_days", e.stockout_days}, {"short_units", e.short_units}});
    }
    return {
        {"materials", materials_json(s)},
        {"housing", housing_json(s)},
        {"commerce", commerce_json(s)},
        {"regime", regime_json(s)},
        {"economy", {{"price_rule", s.cfg.modern.price_rule}, {"stockout_days", stockout_days}, {"short_units", short_units},
                     {"districts", std::move(eco_districts)}, {"informal", informal}, {"productivity", productivity},
                     {"corruption", {{"on", s.cfg.modern.corruption}, {"cases", m.economy.graft_cases}, {"detected", m.economy.graft_detected},
                                     {"never_found", m.economy.never_found}, {"open", m.economy.grafts.size()}, {"diverted", m.economy.diverted},
                                     {"recovered", m.economy.recovered}, {"removals", m.economy.removals}}},
                     {"days", std::move(eco_days)}}},
        {"money_total", modern_money_total(s)},
        {"money_ok", modern_money_ok(s)},
        {"money_ledger", {{"initial", m.ledger.initial}, {"inflow", m.ledger.inflow}, {"outflow", m.ledger.outflow}}},
        {"treasury", m.town.treasury},
        {"tax_pct", m.town.tax_pct},
        {"benefit", m.town.benefit},
        {"mayor", m.town.mayor == kNoAgent ? -1 : static_cast<int>(m.town.mayor)},
        {"next_election_day", m.town.election_day},
        {"food_price", m.market.food_price},
        {"water_price", m.market.water_price},
        {"wealth_gini", gini},
        {"rich", m.rich},
        {"macro", macro},
        {"jobs", jobs},
        {"devices", dev},
        {"culture", culture},
        {"faith", faith},
        {"disease", {{"sick", sick}, {"cases", k.illnesses}, {"recoveries", k.recoveries}, {"treated", k.treated},
                     {"deaths", k.illness_deaths}}},
        {"conversions", k.conversions},
        {"faith_lost", k.faith_lost},
        {"departures", k.departures},
        {"laws", laws},
        {"elections", elections},
        {"counters",
         {{"shifts", k.shifts}, {"shifts_unpaid", k.shifts_unpaid}, {"purchases", k.purchases}, {"sales", k.sales},
          {"items_bought", k.items_bought}, {"calls", k.calls}, {"ballots", k.ballots}, {"law_ballots", k.law_ballots},
          {"candidacies", k.candidacies}, {"elections", k.elections}, {"laws_proposed", k.laws_proposed}, {"laws_passed", k.laws_passed},
          {"worship", k.worship}, {"study", k.study}, {"doctor_visits", k.doctor_visits}, {"leisure", k.leisure},
          {"jobs_taken", k.jobs_taken}, {"restocks", k.restocks}, {"wages_paid", k.wages_paid}, {"taxes", k.taxes},
          {"benefits", k.benefits}, {"pensions", k.pensions}, {"imports", k.imports}, {"exports", k.exports}}},
    };
}

std::string modern_text(const WorldState& s) {
    const auto& m = M(s);
    if (!m.active()) return {};
    std::string out = std::format("Modern village: mayor {}, tax {}%, benefit R${}/day, town funds R${}, next election day {}\n",
                                  m.town.mayor == kNoAgent ? std::string("none") : std::format("#{} {}", m.town.mayor, s.pop.names[m.town.mayor]),
                                  m.town.tax_pct, m.town.benefit, m.town.treasury, m.town.election_day);
    out += std::format("Market: food R${} ({} in stock), water R${}; money in the village R${} (ledger {})\n", m.market.food_price,
                       market(s) ? market(s)->storage[idx(Resource::Food)] : 0, m.market.water_price, modern_money_total(s),
                       modern_money_ok(s) ? "ok" : "MISMATCH");
    if (m.town.proposal.open)
        out += std::format("Law being voted: {} -> {} ({} yes, {} no)\n", law_name(m.town.proposal.kind), m.town.proposal.value,
                           m.town.proposal.yes, m.town.proposal.no);
    for (const auto& l : m.town.laws)
        out += std::format("  day {}: {} {} -> {} {} ({}/{})\n", l.day, law_name(l.kind), l.previous, l.value, l.passed ? "passed" : "rejected", l.yes, l.no);
    for (const auto& e : m.town.elections)
        out += std::format("  day {}: election, winner {}, {} votes of {} cast\n", e.day,
                           e.winner == kNoAgent ? std::string("none") : std::format("#{}", e.winner), e.winner_votes, e.turnout);
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a]) out += "  " + modern_agent_text(s, a) + "\n";
    return out;
}

std::string modern_agent_text(const WorldState& s, AgentId a) {
    const auto& m = M(s);
    if (!m.active() || a >= m.people.size()) return {};
    const auto& c = m.people[a];
    std::string devices;
    for (std::size_t i = 0; i < kItemCount; ++i)
        if (c.devices & device_bit(static_cast<Item>(i))) devices += std::format("{}{}", devices.empty() ? "" : "+", kItemNames[i]);
    return std::format("#{} {}: {}, R${}, education {:.2f}, devices {}, culture rel {:.2f} trad {:.2f} coll {:.2f} tech {:.2f}, religion {}{}", a,
                       s.pop.names[a], occupation_name(c.job), c.money, c.education, devices.empty() ? "-" : devices, c.culture[0],
                       c.culture[1], c.culture[2], c.culture[3], faith_name(c.faith),
                       c.sick() ? std::format(", ill (day {})", c.sick_days) : std::string());
}

void modern_citizen(const WorldState& s, AgentId a, view::CitizenInfo& out) {
    const auto& m = M(s);
    if (!m.active() || a >= m.people.size()) return;
    const auto& c = m.people[a];
    out.on = true;
    out.job = std::string(occupation_name(c.job));
    out.money = c.money;
    out.earned = c.earned;
    out.education = c.education;
    for (std::size_t i = 0; i < kItemCount; ++i)
        if (c.devices & device_bit(static_cast<Item>(i))) out.devices.emplace_back(kItemNames[i]);
    for (std::size_t d = 0; d < kCultureDims; ++d) out.culture.push_back({std::string(kCultureNames[d]), c.culture[d]});
    out.shifts_today = c.shifts_today;
    out.faith = std::string(faith_name(c.faith));
    out.sick_days = c.sick_days;
    out.mayor = m.town.mayor == a;
    out.candidate = std::ranges::find(m.town.candidates, a) != m.town.candidates.end();
}

static_assert(std::tuple_size_v<decltype(view::EstablishmentInfo::prices)> == kGoodCount,
              "the feed's per-good arrays are sized to the goods");

void modern_town(const WorldState& s, view::TownInfo& out) {
    const auto& m = M(s);
    if (!m.active()) return;
    const auto& t = m.town;
    out.on = true;
    out.mayor = t.mayor == kNoAgent ? -1 : static_cast<std::int32_t>(t.mayor);
    out.treasury = t.treasury;
    out.tax_pct = t.tax_pct;
    out.benefit = t.benefit;
    out.election_day = t.election_day;
    out.campaign_open = campaign_open(s);
    for (std::size_t i = 0; i < t.candidates.size(); ++i)
        out.candidates.push_back({t.candidates[i], i < t.tally.size() ? static_cast<int>(t.tally[i]) : 0});
    const auto& p = t.proposal;
    out.proposal_open = p.open;
    if (p.open) {
        out.proposal_law = std::string(law_name(p.kind));
        out.proposal_from = law_value(s, p.kind);
        out.proposal_to = p.value;
        out.proposal_closes = p.closes_day;
        out.proposal_yes = p.yes;
        out.proposal_no = p.no;
        out.proposer = p.proposer == kNoAgent ? -1 : static_cast<std::int32_t>(p.proposer);
    }
    for (const auto& l : t.laws)
        out.laws.push_back({l.day, std::string(law_name(l.kind)), l.previous, l.value, l.proposer == kNoAgent ? -1 : static_cast<std::int32_t>(l.proposer),
                            l.yes, l.no, l.passed});
    for (const auto& e : t.elections)
        out.elections.push_back({e.day, e.winner == kNoAgent ? -1 : static_cast<std::int32_t>(e.winner),
                                 e.incumbent == kNoAgent ? -1 : static_cast<std::int32_t>(e.incumbent), e.winner_votes, e.turnout, e.electorate,
                                 e.candidates});
    out.market_open = holder(s, Occupation::Shopkeeper) != kNoAgent;
    out.food_price = m.market.food_price;
    out.water_price = m.market.water_price;
    if (const auto* mk = market(s)) {
        out.market_food = mk->storage[idx(Resource::Food)];
        out.market_water = mk->storage[idx(Resource::Water)];
    }
    for (std::size_t i = 0; i < kTradedMaterials; ++i) {
        const Material mat = static_cast<Material>(i);
        out.material_price[i] = material_price(s, mat);
        out.material_import[i] = material_import_cost(s, mat);
    }
    for (const auto& e : m.establishments) {
        if (e.opened_day < 0) continue;
        const Building* b = s.world.building(e.building);
        if (!b) continue;
        const BuildingRow& row = row_of(b->kind);
        int workers = 0;
        if (e.open())
            for (AgentId a = 0; a < s.pop.size(); ++a) workers += s.pop.alive[a] && m.people[a].workplace == e.building;
        const Material made = row.recipe.out;
        int stock = 0;
        if (made == Material::Count) {
            const auto at = static_cast<std::size_t>(&e - m.establishments.data());
            if (at < m.commerce.shelves.size())
                for (auto n : m.commerce.shelves[at].stock) stock += n;
        } else {
            stock = made == Material::Wood ? b->storage[idx(Resource::Wood)] : made == Material::Stone ? b->storage[idx(Resource::Stone)] : e.stock[static_cast<std::size_t>(made)];
        }
        view::EstablishmentInfo info{static_cast<std::int64_t>(e.building), std::string(row.name), e.owner == kNoAgent ? std::string() : std::string(s.pop.names[e.owner]),
                                     e.cash, workers, stock, e.live(), e.opened_day, e.closed_day};
        if (is_commerce_kind(b->kind)) {
            const auto at = static_cast<std::size_t>(&e - m.establishments.data());
            info.commerce = true;
            info.sales = e.day_revenue;
            info.serves = row.serves;
            for (std::size_t g = 0; g < kGoodCount; ++g) {
                if (!sells(b->kind, static_cast<Good>(g))) continue;
                info.prices[g] = shelf_price(s, at, static_cast<Good>(g));
                info.target[g] = shelf_target(s, at, static_cast<Good>(g));
                if (at < m.commerce.shelves.size()) info.shelf[g] = m.commerce.shelves[at].stock[g];
            }
            if (at < m.commerce.shelves.size()) info.served_yesterday = m.commerce.shelves[at].served_yesterday;
        }
        out.establishments.push_back(std::move(info));
    }
    {
        const std::vector<std::uint32_t> slot = flat_slots(s.world);
        std::vector<int> living(slot.back(), 0);
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.alive[a] && s.pop.home[a] != kNoBuilding) ++living[slot[s.pop.home[a]] + s.pop.flat[a]];
        std::vector<int> let(s.world.buildings().size(), 0);
        std::vector<std::int64_t> rent(s.world.buildings().size(), 0);
        for (const Lease& l : m.leases) {
            let[l.building] += l.live;
            rent[l.building] = l.rent;
        }
        for (const auto& b : s.world.buildings()) {
            const BuildingRow& row = row_of(b.kind);
            if (!b.complete || row.family != Family::Housing) continue;
            int residents = 0;
            for (std::uint32_t k = slot[b.id]; k < slot[b.id + 1]; ++k) residents += living[k];
            out.homes.push_back({static_cast<std::int64_t>(b.id), std::string(row.name),
                                 b.owner == kNoAgent || b.owner >= s.pop.size() ? std::string() : std::string(s.pop.names[b.owner]), static_cast<int>(row.residents),
                                 residents, static_cast<int>(row.flats), let[b.id], rent[b.id]});
        }
        const HousingDay today = housing_day(s);
        out.over_capacity = today.over_capacity;
        out.homeless = today.homeless;
        out.home_seekers = today.home_seekers;
    }
    out.money_total = modern_money_total(s);
    out.ledger_initial = m.ledger.initial;
    out.inflow = m.ledger.inflow;
    out.outflow = m.ledger.outflow;
    out.money_ok = modern_money_ok(s);
    out.wealth_gini = m.days.empty() ? 0.0f : m.days.back().gini;

    std::array<int, kOccupationCount> by_job{};
    std::array<int, kItemCount> devices{};
    std::array<double, kCultureDims> mean{}, sq{};
    double education = 0;
    int alive = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!s.pop.alive[a]) continue;
        ++alive;
        const auto& c = m.people[a];
        ++by_job[static_cast<std::size_t>(c.job)];
        education += c.education;
        for (std::size_t i = 0; i < kItemCount; ++i) devices[i] += (c.devices & device_bit(static_cast<Item>(i))) != 0;
        for (std::size_t d = 0; d < kCultureDims; ++d) {
            mean[d] += c.culture[d];
            sq[d] += static_cast<double>(c.culture[d]) * c.culture[d];
        }
    }
    out.education = alive ? static_cast<float>(education / alive) : 0.0f;
    for (std::size_t i = 0; i < kOccupationCount; ++i) out.jobs.push_back({std::string(kOccupationNames[i]), static_cast<float>(by_job[i])});
    for (std::size_t i = 0; i < kItemCount; ++i) out.devices.push_back({std::string(kItemNames[i]), static_cast<float>(devices[i])});
    for (std::size_t d = 0; d < kCultureDims; ++d) {
        const double mu = alive ? mean[d] / alive : 0.0;
        const double var = alive ? std::max(0.0, sq[d] / alive - mu * mu) : 0.0;
        out.culture.push_back({std::string(kCultureNames[d]), static_cast<float>(mu)});
        out.culture_sd.push_back({std::string(kCultureNames[d]), static_cast<float>(std::sqrt(var))});
    }
    const auto& k = m.counters;
    auto n = [](std::uint64_t v) { return static_cast<std::int64_t>(v); };
    out.activity = {{"shifts", n(k.shifts)},          {"shifts_unpaid", n(k.shifts_unpaid)}, {"purchases", n(k.purchases)},
                    {"sales", n(k.sales)},            {"items_bought", n(k.items_bought)},   {"calls", n(k.calls)},
                    {"ballots", n(k.ballots)},        {"law_ballots", n(k.law_ballots)},     {"candidacies", n(k.candidacies)},
                    {"elections", n(k.elections)},    {"laws_proposed", n(k.laws_proposed)}, {"laws_passed", n(k.laws_passed)},
                    {"worship", n(k.worship)},        {"study", n(k.study)},                 {"doctor_visits", n(k.doctor_visits)},
                    {"leisure", n(k.leisure)},        {"jobs_taken", n(k.jobs_taken)},       {"restocks", n(k.restocks)}};
    out.flows = {{"wages_paid", k.wages_paid}, {"taxes", k.taxes},     {"benefits", k.benefits},
                 {"pensions", k.pensions},     {"imports", k.imports}, {"exports", k.exports}};
    std::array<int, kFaithCount> faiths{};
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a]) {
            ++faiths[static_cast<std::size_t>(m.people[a].faith)];
            out.sick += m.people[a].sick();
        }
    for (std::size_t i = 0; i < kFaithCount; ++i) out.faiths.push_back({std::string(kFaithNames[i]), static_cast<float>(faiths[i])});
    for (const auto& d : m.days)
        out.history.push_back({d.day, d.money_total, d.treasury, d.output, d.employed, d.adults, d.tax_pct, d.benefit, d.food_price, d.gini,
                               d.sick, d.new_cases, d.illness_deaths, d.conversions});
}

}  // namespace ase
