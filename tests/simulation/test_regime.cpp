#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "cognition/utility_policy.hpp"
#include "core/config.hpp"
#include "modern/economy.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "modern/materials.hpp"
#include "modern/modern.hpp"
#include "modern/regime.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/demography.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

EngineConfig modern_config(int population = 10, std::uint64_t seed = 42) {
    auto cfg = test::small_config(population, seed);
    cfg.world.scenario = "modern_village";
    return cfg;
}

std::unique_ptr<Simulation> make_sim(EngineConfig cfg) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

EngineConfig parsed(const nlohmann::json& modern) {
    nlohmann::json j = config_to_json(modern_config());
    for (const char* k : {"public_markets", "cooperatives", "job_guarantee", "pay_band", "tax_brackets", "inheritance_cap", "public_fund",
                          "social_housing"})
        j["modern"].erase(k);
    for (auto& [k, v] : modern.items()) j["modern"][k] = v;
    return config_from_json(j);
}

void pass_law(WorldState& s, LawKind k, int value, int day) {
    s.modern.town.proposal = LawProposal{true, k, value, kNoAgent, day - 1, day - 1, 5, 1};
    s.world.clock.tick = static_cast<Tick>(day) * kTicksPerDay;
    modern_daily(s);
}

}  // namespace

TEST(Regime, MarketPresetLeavesEverySwitchOff) {
    const auto cfg = parsed({{"regime", "market"}});
    auto sim = make_sim(cfg);
    for (std::size_t i = 0; i < static_cast<std::size_t>(Switch::Count); ++i) EXPECT_FALSE(regime_on(sim->state(), static_cast<Switch>(i)));
}

TEST(Regime, SocialismPresetTurnsAllOnAndAKeyOverridesIt) {
    const auto all = parsed({{"regime", "modern_socialism"}});
    EXPECT_TRUE(all.modern.public_markets && all.modern.cooperatives && all.modern.job_guarantee && all.modern.tax_brackets &&
                all.modern.public_fund && all.modern.social_housing);
    EXPECT_FLOAT_EQ(all.modern.pay_band, 3.0f);
    EXPECT_EQ(all.modern.inheritance_cap, 50000);
    const auto some = parsed({{"regime", "modern_socialism"}, {"cooperatives", false}, {"pay_band", 0}});
    EXPECT_FALSE(some.modern.cooperatives);
    EXPECT_FLOAT_EQ(some.modern.pay_band, 0.0f);
    EXPECT_TRUE(some.modern.public_fund);
    EXPECT_THROW(parsed({{"regime", "communism"}}), std::invalid_argument);
}

TEST(Regime, AnUnusedRegimeIsNotHashed) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.world.clock.tick = kTicksPerDay;
    modern_daily(s);
    const std::uint64_t h = modern_hash(s.modern);
    s.modern.regime.laws.pay_band = 7.0f;
    EXPECT_EQ(modern_hash(s.modern), h);
    s.modern.regime.fund = 5;
    EXPECT_NE(modern_hash(s.modern), h);
}

TEST(Regime, SnapshotRoundTripKeepsRegime) {
    auto cfg = modern_config();
    cfg.modern.public_fund = true;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    s.world.clock.tick = kTicksPerDay;
    modern_daily(s);
    s.modern.regime.fund = 1234;
    s.modern.regime.counters.dividends = 77;
    s.modern.regime.social = {3, 9};
    const std::uint64_t h = modern_hash(s.modern);
    ModernSystem copy;
    modern_from_blob(modern_to_blob(s.modern), copy);
    EXPECT_TRUE(copy.regime.started);
    EXPECT_EQ(copy.regime.fund, 1234);
    EXPECT_EQ(copy.regime.counters.dividends, 77);
    EXPECT_EQ(copy.regime.social, (std::vector<BuildingId>{3, 9}));
    EXPECT_EQ(modern_hash(copy), h);
}

TEST(Regime, ABlobWithoutTheRegimeLoadsDefaultsAndLawsFollowConfig) {
    auto cfg = modern_config();
    cfg.modern.audit = 0.35f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    std::string blob = modern_to_blob(s.modern);
    // Cut the regime block: started, switches, laws, fund, counters, and two empty vectors.
    const std::size_t regime_bytes = 1 + 1 + sizeof(RegimeLaws) + sizeof(std::int64_t) + sizeof(RegimeCounters) + 2 * sizeof(std::uint64_t);
    ASSERT_GT(blob.size(), regime_bytes);
    blob.resize(blob.size() - regime_bytes);
    modern_from_blob(blob, s.modern);
    EXPECT_FALSE(s.modern.regime.started);
    EXPECT_FLOAT_EQ(audit_now(s), 0.35f);
}

TEST(Regime, ALawOnAuditChangesTheLiveAudit) {
    auto cfg = modern_config();
    cfg.modern.audit = 0.2f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    ASSERT_TRUE(law_offered(s, LawKind::Audit));
    pass_law(s, LawKind::Audit, 60, 1);
    EXPECT_FLOAT_EQ(audit_now(s), 0.6f);
    EXPECT_EQ(law_value(s, LawKind::Audit), 60);
    EXPECT_TRUE(regime_hashed(s.modern.regime));
}

TEST(Regime, RegimeLawsAreOfferedOnlyWithTheirSwitchAndNeverWhenLocked) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 3.0f;
    auto sim = make_sim(cfg);
    EXPECT_TRUE(law_offered(sim->state(), LawKind::PayBand));
    EXPECT_FALSE(law_offered(sim->state(), LawKind::GuaranteeWage));
    EXPECT_TRUE(law_offered(sim->state(), LawKind::TaxRate));
    cfg.modern.regime_locked = true;
    auto locked = make_sim(cfg);
    EXPECT_FALSE(law_offered(locked->state(), LawKind::PayBand));
    EXPECT_FALSE(law_offered(locked->state(), LawKind::Audit));
    EXPECT_TRUE(law_offered(locked->state(), LawKind::TaxRate));
}

TEST(Regime, AProposalOutsideTheLawsBoundsOrNotOfferedIsRefused) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 3.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    AgentId mayor = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) { mayor = a; break; }
    s.modern.town.mayor = mayor;
    Decision d;
    d.action = ActionType::ProposeLaw;
    d.law = static_cast<std::uint8_t>(LawKind::PayBand);
    d.law_value = 5;
    EXPECT_FALSE(modern_validate(s, mayor, d).ok);
    d.law_value = 20;
    EXPECT_TRUE(modern_validate(s, mayor, d).ok);
    d.law = static_cast<std::uint8_t>(LawKind::DividendShare);
    d.law_value = 60;
    EXPECT_FALSE(modern_validate(s, mayor, d).ok);
}

TEST(Regime, BracketsTaxHighPayMoreThanTheFlatRate) {
    auto cfg = modern_config();
    cfg.modern.tax_brackets = true;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    s.modern.town.tax_pct = 15;
    EXPECT_EQ(regime_tax(s, 50), 0);
    EXPECT_EQ(regime_tax(s, 100), 6);
    EXPECT_EQ(regime_tax(s, 200), 44);  // 40 × 15 % + 50 × 30 % + 50 × 45 % = 43.5
    auto flat = make_sim(modern_config());
    flat->state().modern.town.tax_pct = 15;
    EXPECT_EQ(regime_tax(flat->state(), 200), 30);
}

TEST(Regime, BracketsFollowTheTaxLaw) {
    auto cfg = modern_config();
    cfg.modern.tax_brackets = true;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    s.modern.town.tax_pct = 5;
    EXPECT_EQ(regime_tax(s, 100), 2);  // 40 × 5 %
    s.modern.town.tax_pct = 0;
    EXPECT_EQ(regime_tax(s, 100), 0);
}

TEST(Regime, AnEstateAboveTheCapGoesToTheFundAndHeirsKeepTheCap) {
    auto cfg = modern_config();
    cfg.modern.inheritance_cap = 1000;
    cfg.modern.public_fund = true;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    AgentId parent = kNoAgent, child = kNoAgent;
    for (AgentId a = 0; a < s.pop.size() && child == kNoAgent; ++a)
        if (s.pop.alive[a] && s.pop.mother[a] != kNoAgent && s.pop.alive[s.pop.mother[a]]) { child = a; parent = s.pop.mother[a]; }
    ASSERT_NE(child, kNoAgent);
    s.pop.partner[parent] = kNoAgent;
    s.modern.people[parent].money = 5000;
    const std::int64_t before = s.modern.people[child].money;
    const std::int64_t total = modern_money_total(s);
    modern_on_death(s, parent);
    EXPECT_EQ(s.modern.regime.fund, 4000);
    EXPECT_EQ(s.modern.regime.counters.estate_capped, 4000);
    EXPECT_GT(s.modern.people[child].money, before);
    EXPECT_EQ(modern_money_total(s), total);
}

TEST(Regime, NoCapWithTheSwitchOff) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    EXPECT_EQ(regime_cap_estate(s, 1'000'000), 0);
    EXPECT_EQ(s.modern.regime.fund, 0);
}

TEST(Regime, TheFundGetsItsShareOfEveryTax) {
    auto cfg = modern_config();
    cfg.modern.public_fund = true;
    cfg.modern.fund_tax_share = 0.5f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const std::int64_t treasury = s.modern.town.treasury;
    regime_collect_tax(s, 30);
    EXPECT_EQ(s.modern.regime.fund, 15);
    EXPECT_EQ(s.modern.town.treasury, treasury + 15);
}

TEST(Regime, TheFundsReturnComesFromOutsideAndPaysADividend) {
    auto cfg = modern_config();
    cfg.modern.public_fund = true;
    cfg.modern.fund_return = 0.1f;
    cfg.modern.dividend_share = 1.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    s.modern.regime.fund = 100000;
    const std::int64_t inflow = s.modern.ledger.inflow;
    std::int64_t adults = 0;
    AgentId someone = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) {
            ++adults;
            if (someone == kNoAgent) someone = a;
        }
    ASSERT_GT(adults, 0);
    const std::int64_t money = s.modern.people[someone].money;
    regime_daily(s);
    EXPECT_EQ(s.modern.ledger.inflow - inflow, 10000);
    const std::int64_t each = 10000 / adults;
    EXPECT_EQ(s.modern.people[someone].money - money, each);
    EXPECT_EQ(s.modern.regime.fund, 110000 - each * adults);
}

TEST(Regime, TheDividendShareLawChangesThePayout) {
    auto cfg = modern_config();
    cfg.modern.public_fund = true;
    cfg.modern.fund_return = 0.1f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    pass_law(s, LawKind::DividendShare, 0, 1);
    EXPECT_FLOAT_EQ(dividend_share_now(s), 0.0f);
    s.modern.regime.fund = 100000;
    const std::int64_t paid = s.modern.regime.counters.dividends;
    regime_daily(s);
    EXPECT_EQ(s.modern.regime.fund, 110000);
    EXPECT_EQ(s.modern.regime.counters.dividends, paid);
}

TEST(Regime, TheMayorCanDivertFromTheFund) {
    auto cfg = modern_config();
    cfg.modern.public_fund = true;
    cfg.modern.graft_rate = 1.0f;
    cfg.modern.audit = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    AgentId mayor = kNoAgent;
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) { mayor = a; break; }
    s.modern.town.mayor = mayor;
    for (auto t : {Trait::Agreeableness, Trait::Conscientiousness, Trait::Empathy}) s.pop.personality[mayor].v[static_cast<std::size_t>(t)] = 0;
    s.modern.people[mayor].money = 0;
    s.modern.town.treasury = 0;
    s.modern.regime.fund = 100000;
    const auto pools = custodians(s);
    ASSERT_EQ(pools.size(), 2u);
    EXPECT_EQ(pools[1].second, Pool::Fund);
    corruption_daily(s);
    EXPECT_LT(s.modern.regime.fund, 100000);
    EXPECT_EQ(s.modern.people[mayor].money, 100000 - s.modern.regime.fund);
}

namespace {

AgentId first_with(const WorldState& s, Occupation job) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.modern.people[a].job == job) return a;
    return kNoAgent;
}

AgentId adult_other_than(const WorldState& s, AgentId not_this) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (a != not_this && s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult && s.modern.people[a].job != Occupation::Shopkeeper) return a;
    return kNoAgent;
}

void complete_now(WorldState& s, AgentId a, const Decision& d) {
    s.pop.action[a] = ActionState{};
    s.pop.action[a].type = d.action;
    s.pop.action[a].decision = d;
    modern_complete(s, a);
}

EngineConfig public_markets() {
    auto cfg = modern_config();
    cfg.modern.public_markets = true;
    return cfg;
}

}  // namespace

TEST(Regime, APublicMarketSaleGoesToTheTreasury) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(keeper, kNoAgent);
    const AgentId buyer = adult_other_than(s, keeper);
    Building& mk = *s.world.building(s.modern.districts[0].market);
    mk.storage[idx(Resource::Food)] = 20;
    s.pop.pos[buyer] = mk.pos;
    s.modern.people[buyer].money = 1000;
    const std::int64_t treasury = s.modern.town.treasury, kept = s.modern.people[keeper].money;
    Decision d;
    d.action = ActionType::Buy;
    d.resource = Resource::Food;
    d.amount = 2;
    complete_now(s, buyer, d);
    const std::int64_t paid = 1000 - s.modern.people[buyer].money;
    EXPECT_GT(paid, 0);
    EXPECT_EQ(s.modern.town.treasury - treasury, paid);
    EXPECT_EQ(s.modern.people[keeper].money, kept);
}

TEST(Regime, APublicRestockIsPaidByTheTreasuryAndLimitedByIt) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    Building& mk = *s.world.building(s.modern.districts[0].market);
    mk.storage[idx(Resource::Food)] = 0;
    mk.storage[idx(Resource::Water)] = 0;
    s.pop.pos[keeper] = mk.pos;
    s.modern.people[keeper].money = 0;
    s.modern.town.treasury = 72;  // ten food at 7.2
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, keeper, d);
    EXPECT_EQ(mk.storage[idx(Resource::Food)], 10);
    EXPECT_GT(s.modern.regime.counters.restock_short, 0u);
    EXPECT_GE(s.modern.town.treasury, 0);
}

TEST(Regime, APublicShopkeeperIsPaidAWageByTheTown) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    Building& mk = *s.world.building(s.modern.districts[0].market);
    s.pop.pos[keeper] = mk.pos;
    s.modern.town.treasury = 1'000'000;
    s.modern.people[keeper].money = 0;
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, keeper, d);
    EXPECT_GE(s.modern.people[keeper].money, 90 * 85 / 100);
    EXPECT_GT(s.modern.regime.counters.shop_wages, 0);
}

TEST(Regime, UtilitiesAreFreeAtUseAndPaidByTheTreasury) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    std::int64_t before = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) before += s.modern.people[a].money;
    s.world.clock.tick = kTicksPerDay;
    modern_daily(s);
    EXPECT_GT(s.modern.regime.counters.utilities_paid, 0);
}

TEST(Regime, PublicMarketsUseTheAdministeredPriceAtCost) {
    auto cfg = public_markets();
    cfg.modern.plan_margin_pct = 50;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    auto& d = s.modern.economy.districts[0];
    d.period_cost_food = 720;
    d.period_units_food = 100;
    d.next_review_day = s.world.clock.day();
    prices_daily(s);
    EXPECT_EQ(s.modern.districts[0].food_price, 8);
}

TEST(Regime, APublicShopkeeperHoldsTheTownsMoney) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    bool found = false;
    for (const auto& [who, pool] : custodians(s)) found |= who == keeper && pool == Pool::Treasury;
    EXPECT_TRUE(found);
    auto plain = make_sim(modern_config());
    for (const auto& [who, pool] : custodians(plain->state())) EXPECT_NE(plain->state().modern.people[who].job, Occupation::Shopkeeper);
}

namespace {

// An adult with no job, with every town post in the district taken and no computer, so the fields or public work are left.
AgentId jobless_adult(WorldState& s, float food_skill) {
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        auto& c = s.modern.people[a];
        if (!s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult || c.job != Occupation::None) continue;
        c.devices = 0;
        s.pop.skills[a].gather[idx(Resource::Food)] = food_skill;
        return a;
    }
    return kNoAgent;
}

void fill_town_posts(WorldState& s, AgentId except) {
    std::vector<Occupation> needed = {Occupation::Shopkeeper, Occupation::Doctor, Occupation::Teacher, Occupation::Builder};
    for (AgentId a = 0; a < s.pop.size() && !needed.empty(); ++a) {
        if (a == except || !s.pop.alive[a]) continue;
        const Occupation j = s.modern.people[a].job;
        std::erase(needed, j);
    }
    for (AgentId a = 0; a < s.pop.size() && !needed.empty(); ++a) {
        if (a == except || !s.pop.alive[a] || s.modern.people[a].job != Occupation::None) continue;
        s.modern.people[a].job = needed.back();
        needed.pop_back();
    }
}

EngineConfig guarantee() {
    auto cfg = modern_config(20);
    cfg.modern.job_guarantee = true;
    return cfg;
}

}  // namespace

TEST(Regime, AnUnskilledAdultTakesTheGuaranteedJob) {
    auto sim = make_sim(guarantee());
    auto& s = sim->state();
    const AgentId a = jobless_adult(s, 0.0f);
    ASSERT_NE(a, kNoAgent);
    fill_town_posts(s, a);
    s.modern.town.treasury = 100000;
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, a, d);
    EXPECT_EQ(s.modern.people[a].job, Occupation::PublicWorker);
    EXPECT_EQ(s.modern.regime.counters.guarantee_shifts, 1u);
    EXPECT_EQ(s.modern.regime.counters.guarantee_paid, 60);
}

TEST(Regime, ASkilledFarmerKeepsFarming) {
    auto sim = make_sim(guarantee());
    auto& s = sim->state();
    const AgentId a = jobless_adult(s, 1.0f);
    ASSERT_NE(a, kNoAgent);
    fill_town_posts(s, a);
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, a, d);
    EXPECT_NE(s.modern.people[a].job, Occupation::PublicWorker);
}

TEST(Regime, TheGuaranteedWageIsUnpaidWhenTheTreasuryIsEmpty) {
    auto sim = make_sim(guarantee());
    auto& s = sim->state();
    const AgentId a = jobless_adult(s, 0.0f);
    fill_town_posts(s, a);
    s.modern.town.treasury = 20;
    s.modern.people[a].job = Occupation::PublicWorker;
    const std::int64_t money = s.modern.people[a].money;
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, a, d);
    EXPECT_EQ(s.modern.people[a].money - money, 20);
    EXPECT_EQ(s.modern.regime.counters.guarantee_unpaid, 1u);
    EXPECT_EQ(s.modern.town.treasury, 0);
    EXPECT_EQ(s.modern.people[a].job, Occupation::None) << "unpaid public work is left, so the fields and the benefit open again";
}

TEST(Regime, APublicWorkerMovesToARealVacancy) {
    auto sim = make_sim(guarantee());
    auto& s = sim->state();
    const AgentId a = jobless_adult(s, 0.0f);
    fill_town_posts(s, a);
    s.modern.people[a].job = Occupation::PublicWorker;
    for (AgentId b = 0; b < s.pop.size(); ++b)
        if (b != a && s.modern.people[b].job == Occupation::Builder) s.modern.people[b].job = Occupation::None;
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, a, d);
    EXPECT_EQ(s.modern.people[a].job, Occupation::Builder);
}

TEST(Regime, NoGuaranteedJobWithTheSwitchOff) {
    auto sim = make_sim(modern_config(20));
    auto& s = sim->state();
    const AgentId a = jobless_adult(s, 0.0f);
    fill_town_posts(s, a);
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, a, d);
    EXPECT_NE(s.modern.people[a].job, Occupation::PublicWorker);
    EXPECT_EQ(s.modern.regime.counters.guarantee_shifts, 0u);
}

TEST(Regime, TheBandCapsTheHighestWage) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 2.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    EXPECT_EQ(regulated_wage(s, 200), 120);  // lowest base wage in town: shop assistant 60
    EXPECT_EQ(regulated_wage(s, 100), 100);
}

TEST(Regime, TheBandRaisesWagesBelowTheLowestBase) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 3.0f;
    auto sim = make_sim(cfg);
    EXPECT_EQ(regulated_wage(sim->state(), 30), 60);
}

TEST(Regime, TheGuaranteeWageCanBeTheFloor) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 2.0f;
    cfg.modern.job_guarantee = true;
    cfg.modern.guarantee_wage = 40;
    auto sim = make_sim(cfg);
    EXPECT_EQ(regulated_wage(sim->state(), 200), 80);
}

TEST(Regime, WithoutTheBandWagesAreUnchanged) {
    auto sim = make_sim(modern_config());
    EXPECT_EQ(regulated_wage(sim->state(), 500), 500);
    EXPECT_EQ(regulated_wage(sim->state(), 5), 5);
}

TEST(Regime, ADoctorsShiftIsPaidWithinTheBand) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 1.5f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId doc = adult_other_than(s, kNoAgent);
    s.modern.people[doc].job = Occupation::Doctor;
    s.modern.people[doc].education = 1.0f;
    s.modern.town.treasury = 100000;
    s.modern.town.tax_pct = 0;
    const std::int64_t money = s.modern.people[doc].money;
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, doc, d);
    EXPECT_EQ(s.modern.people[doc].money - money, 90);  // 140 × 1.5 = 210, cut to 1.5 × 60
}

TEST(Regime, AProductionWageIsBandedToo) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 1.0f;
    auto sim = make_sim(cfg);
    EXPECT_EQ(regulated_wage(sim->state(), production_wage(Occupation::Brickmaker, 1.0f)), 60);
}

namespace {

Establishment& open_quarry(WorldState& s, AgentId owner) {
    const auto spot = free_spot_near(s, s.world.plaza(), 12);
    const BuildingId id = s.world.add_building(BuildingKind::Quarry, *spot, owner, 0);
    Building* site = s.world.building(id);
    site->complete = false;
    finish_site(s, owner, *site, 0);
    return *establishment_at(s, id);
}

std::size_t index_of(const WorldState& s, const Establishment& e) { return static_cast<std::size_t>(&e - s.modern.establishments.data()); }

// Two adults working at the establishment, the second more conscientious.
std::pair<AgentId, AgentId> hire_two(WorldState& s, const Establishment& e) {
    std::vector<AgentId> got;
    for (AgentId a = 0; a < s.pop.size() && got.size() < 2; ++a) {
        if (a == e.owner || !s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult) continue;
        s.modern.people[a].job = Occupation::Quarrier;
        s.modern.people[a].workplace = e.building;
        s.modern.people[a].education = 0.5f;
        got.push_back(a);
    }
    s.pop.personality[got[0]].v[static_cast<std::size_t>(Trait::Conscientiousness)] = 10;
    s.pop.personality[got[1]].v[static_cast<std::size_t>(Trait::Conscientiousness)] = 90;
    return {got[0], got[1]};
}

AgentId an_owner(WorldState& s) {
    for (AgentId a = 0; a < s.pop.size(); ++a)
        if (s.pop.alive[a] && s.pop.stage(a) >= LifeStage::Adult) {
            s.modern.people[a].money = 100000;
            return a;
        }
    return kNoAgent;
}

EngineConfig coops() {
    auto cfg = modern_config(20);
    cfg.modern.cooperatives = true;
    return cfg;
}

}  // namespace

TEST(Regime, AnOwnersDeathTurnsTheEstablishmentIntoACooperative) {
    auto sim = make_sim(coops());
    auto& s = sim->state();
    const AgentId owner = an_owner(s);
    s.cfg.modern.cooperatives = false;  // opened privately, before the switch
    Establishment& e = open_quarry(s, owner);
    s.cfg.modern.cooperatives = true;
    const std::size_t i = index_of(s, e);
    ASSERT_FALSE(is_coop(s, i));
    const auto [low, high] = hire_two(s, e);
    const std::int64_t till = e.cash;
    close_establishments_of(s, owner, Closure::Died);
    EXPECT_TRUE(s.modern.establishments[i].open());
    EXPECT_TRUE(is_coop(s, i));
    EXPECT_EQ(s.modern.establishments[i].owner, high);
    EXPECT_EQ(s.modern.establishments[i].cash, till);
    EXPECT_EQ(s.modern.regime.counters.takeovers, 1u);
    (void)low;
}

TEST(Regime, WithNobodyWorkingThereItClosesAsBefore) {
    auto sim = make_sim(coops());
    auto& s = sim->state();
    const AgentId owner = an_owner(s);
    Establishment& e = open_quarry(s, owner);
    const std::size_t i = index_of(s, e);
    close_establishments_of(s, owner, Closure::Died);
    EXPECT_FALSE(s.modern.establishments[i].live());
}

TEST(Regime, ANewEstablishmentOpensAsACooperative) {
    auto sim = make_sim(coops());
    auto& s = sim->state();
    Establishment& e = open_quarry(s, an_owner(s));
    EXPECT_TRUE(is_coop(s, index_of(s, e)));
    EXPECT_EQ(s.modern.regime.counters.coops_opened, 1u);
    auto plain = make_sim(modern_config(20));
    Establishment& p = open_quarry(plain->state(), an_owner(plain->state()));
    EXPECT_FALSE(is_coop(plain->state(), index_of(plain->state(), p)));
}

TEST(Regime, ACooperativesSurplusIsSharedEquallyAndTaxed) {
    auto cfg = coops();
    cfg.modern.coop_reserve_pct = 0;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId owner = an_owner(s);
    Establishment& e = open_quarry(s, owner);
    const std::size_t i = index_of(s, e);
    const auto [low, high] = hire_two(s, e);
    const auto members = coop_members(s, i);
    ASSERT_EQ(members.size(), 3u);
    std::int64_t reserve = kStartCash;
    for (AgentId a : members) reserve += 4 * production_wage(s.modern.people[a].job, s.modern.people[a].education);
    e.cash = reserve + 3000;
    s.modern.town.tax_pct = 10;
    const std::int64_t before_low = s.modern.people[low].money, taxes = s.modern.counters.taxes;
    regime_daily(s);
    EXPECT_EQ(s.modern.establishments[i].cash, reserve);
    EXPECT_EQ(s.modern.people[low].money - before_low, 900);
    EXPECT_EQ(s.modern.counters.taxes - taxes, 300);
    (void)high;
}

TEST(Regime, ACooperativeInvestsAsItsMembersLean) {
    auto cfg = coops();
    cfg.modern.invest_rate = 1.0f;
    cfg.modern.invest_success_max = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId owner = an_owner(s);
    Establishment& e = open_quarry(s, owner);
    const std::size_t i = index_of(s, e);
    const auto [low, high] = hire_two(s, e);
    for (AgentId a : coop_members(s, i)) {
        s.pop.personality[a].v[static_cast<std::size_t>(Trait::Openness)] = 0;
        s.pop.personality[a].v[static_cast<std::size_t>(Trait::Curiosity)] = 0;
    }
    s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Openness)] = 100;
    s.pop.personality[owner].v[static_cast<std::size_t>(Trait::Curiosity)] = 100;
    e.cash = 1'000'000;
    int invested = 0;
    for (int day = 0; day < 60; ++day) {
        s.world.clock.tick = static_cast<Tick>(day) * kTicksPerDay;
        const auto before = s.modern.economy.investments;
        productivity_daily(s);
        invested += s.modern.economy.investments > before;
    }
    // The owner alone would invest every day; two members at zero openness and curiosity bring it near five in nine.
    EXPECT_LT(invested, 50);
    EXPECT_GT(invested, 15);
    (void)low;
    (void)high;
}

TEST(Regime, ACooperativeManagerCanDivertTheTill) {
    auto cfg = coops();
    cfg.modern.graft_rate = 1.0f;
    cfg.modern.audit = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const AgentId owner = an_owner(s);
    Establishment& e = open_quarry(s, owner);
    for (auto t : {Trait::Agreeableness, Trait::Conscientiousness, Trait::Empathy}) s.pop.personality[owner].v[static_cast<std::size_t>(t)] = 0;
    s.modern.people[owner].money = 0;
    s.modern.town.mayor = kNoAgent;
    e.cash = 50000;
    bool held = false;
    for (const auto& [who, pool] : custodians(s)) held |= who == owner && pool == Pool::Coop;
    ASSERT_TRUE(held);
    corruption_daily(s);
    EXPECT_EQ(s.modern.establishments[index_of(s, e)].cash, 49500);
    EXPECT_EQ(s.modern.people[owner].money, 500);
}

namespace {

EngineConfig social() {
    auto cfg = modern_config(20);
    cfg.modern.housing = true;
    cfg.modern.social_housing = true;
    return cfg;
}

std::vector<AgentId> make_homeless(WorldState& s, int n) {
    std::vector<AgentId> out;
    for (AgentId a = 0; a < s.pop.size() && static_cast<int>(out.size()) < n; ++a) {
        if (!s.pop.alive[a] || s.pop.stage(a) < LifeStage::Adult) continue;
        if (const AgentId p = s.pop.partner[a]; p != kNoAgent) s.pop.partner[p] = kNoAgent;
        s.pop.partner[a] = kNoAgent;
        s.pop.home[a] = kNoBuilding;
        s.pop.flat[a] = 0;
        out.push_back(a);
    }
    return out;
}

// A finished town block whose flats are all vacant.
BuildingId social_block(WorldState& s) {
    const auto lot = housing_lot(s, s.world.plaza());
    EXPECT_TRUE(lot.has_value());
    const BuildingId id = s.world.add_building(BuildingKind::Apartment, *lot, kNoAgent, s.now());
    s.modern.spot_cache = ProductionSpotCache{};
    open_flats(s, *s.world.building(id));
    s.modern.regime.social.push_back(id);
    return id;
}

std::vector<std::size_t> leases_in(const WorldState& s, BuildingId block) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < s.modern.leases.size(); ++i)
        if (s.modern.leases[i].building == block) out.push_back(i);
    return out;
}

}  // namespace

TEST(Regime, TheTownCommissionsABlockWhenSeekersWait) {
    auto sim = make_sim(social());
    auto& s = sim->state();
    make_homeless(s, kApartmentSeekers);
    const std::int64_t bill = home_bill(s, BuildingKind::Apartment);
    s.modern.town.treasury = 2 * bill;
    const std::int64_t total = modern_money_total(s);
    regime_daily(s);
    ASSERT_EQ(s.modern.regime.social.size(), 1u);
    const Building& site = *s.world.building(s.modern.regime.social[0]);
    EXPECT_EQ(site.kind, BuildingKind::Apartment);
    EXPECT_FALSE(site.complete);
    EXPECT_EQ(site.owner, kNoAgent);
    EXPECT_TRUE(site_fundable(s, site)) << "the town pays for its own block";
    EXPECT_EQ(s.modern.regime.counters.blocks_commissioned, 1u);
    regime_daily(s);
    EXPECT_EQ(s.modern.regime.social.size(), 1u) << "one block at a time";
    EXPECT_EQ(modern_money_total(s), total);
}

TEST(Regime, TheFundPaysTheBlocksBillIntoTheTreasury) {
    auto cfg = social();
    cfg.modern.public_fund = true;
    cfg.modern.fund_return = 0.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    make_homeless(s, kApartmentSeekers);
    const std::int64_t bill = home_bill(s, BuildingKind::Apartment);
    s.modern.regime.fund = bill + 10;
    s.modern.town.treasury = 0;
    const std::int64_t total = modern_money_total(s);
    regime_daily(s);
    ASSERT_EQ(s.modern.regime.social.size(), 1u);
    EXPECT_EQ(s.modern.regime.fund, 10);
    EXPECT_EQ(s.modern.town.treasury, bill);
    EXPECT_EQ(modern_money_total(s), total);
}

TEST(Regime, NoBlockWithoutTheBillOrEnoughSeekers) {
    auto sim = make_sim(social());
    auto& s = sim->state();
    make_homeless(s, kApartmentSeekers);
    s.modern.town.treasury = home_bill(s, BuildingKind::Apartment) - 1;
    regime_daily(s);
    EXPECT_TRUE(s.modern.regime.social.empty());
    auto sim2 = make_sim(social());
    auto& s2 = sim2->state();
    make_homeless(s2, kApartmentSeekers - 1);
    s2.modern.town.treasury = 10 * home_bill(s2, BuildingKind::Apartment);
    regime_daily(s2);
    EXPECT_TRUE(s2.modern.regime.social.empty());
}

TEST(Regime, NoSocialBlocksWithTheSwitchOff) {
    auto cfg = social();
    cfg.modern.social_housing = false;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    make_homeless(s, kApartmentSeekers);
    s.modern.town.treasury = 10 * home_bill(s, BuildingKind::Apartment);
    regime_daily(s);
    EXPECT_TRUE(s.modern.regime.social.empty());
    EXPECT_EQ(s.modern.regime.counters.blocks_commissioned, 0u);
}

TEST(Regime, SocialRentIsAShareOfTheHouseholdsPay) {
    auto sim = make_sim(social());
    auto& s = sim->state();
    const BuildingId block = social_block(s);
    const AgentId a = make_homeless(s, 1)[0];
    s.modern.people[a].job = Occupation::Teacher;
    s.modern.people[a].money = 1000;
    s.pop.home[a] = block;
    s.pop.flat[a] = 0;
    sign_lease(s, leases_in(s, block)[0], a);
    const std::int64_t treasury = s.modern.town.treasury;
    housing_daily(s);
    // Two shifts of a teacher's 95 a day, a quarter of it.
    EXPECT_EQ(1000 - s.modern.people[a].money, 48);
    EXPECT_EQ(s.modern.town.treasury - treasury, 48);
    EXPECT_EQ(s.modern.regime.counters.social_rent, 48);
}

TEST(Regime, TheWaitingListGoesToTheLowestPaidFirst) {
    auto sim = make_sim(social());
    auto& s = sim->state();
    const BuildingId block = social_block(s);
    const auto flats = leases_in(s, block);
    for (std::size_t i = 1; i < flats.size(); ++i) s.modern.leases[flats[i]].live = true;
    const auto two = make_homeless(s, 2);
    s.modern.people[two[0]].job = Occupation::Teacher;
    s.modern.people[two[1]].job = Occupation::None;
    regime_daily(s);
    EXPECT_EQ(s.pop.home[two[1]], block);
    EXPECT_EQ(s.pop.flat[two[1]], s.modern.leases[flats[0]].flat);
    EXPECT_TRUE(s.modern.leases[flats[0]].live);
    EXPECT_EQ(s.modern.leases[flats[0]].tenant, two[1]);
    EXPECT_EQ(s.pop.home[two[0]], kNoBuilding);
    EXPECT_EQ(s.modern.regime.counters.social_leases, 1u);
}

TEST(Regime, PrivateMoversDoNotTakeSocialFlats) {
    auto sim = make_sim(social());
    auto& s = sim->state();
    for (auto& b : s.world.buildings())
        if (b.complete && row_of(b.kind).family == Family::Housing && row_of(b.kind).flats < 2 && residents(s, b.id) == 0) b.kind = BuildingKind::Plaza;
    const BuildingId block = social_block(s);
    const AgentId a = make_homeless(s, 1)[0];
    s.modern.people[a].money = 100000;
    settle_households(s);
    EXPECT_NE(s.pop.home[a], block);
}

namespace {

AgentObservation adult_view(WorldState& s, float collectivism) {
    const AgentId a = adult_other_than(s, kNoAgent);
    auto o = observe(s, a, Trigger::Idle, ObservationLimits{});
    o.modern.culture[static_cast<std::size_t>(CultureDim::Collectivism)] = collectivism;
    o.modern.culture[static_cast<std::size_t>(CultureDim::Tradition)] = 0.5f;
    o.modern.treasury = 10000;
    return o;
}

std::vector<Option> options_of(const AgentObservation& o, ActionType t) {
    std::vector<Option> out;
    modern_options(o, t, out);
    return out;
}

bool proposes(const std::vector<Option>& opts, LawKind k, int value) {
    return std::ranges::any_of(opts, [&](const Option& x) {
        return x.decision.law == static_cast<std::uint8_t>(k) && x.decision.law_value == value;
    });
}

int ballot_on_band(WorldState& s, std::int64_t own_wage, int value) {
    auto o = adult_view(s, 0.6f);
    o.modern.proposal = LawProposal{true, LawKind::PayBand, value, kNoAgent, 0, 5, 0, 0};
    o.modern.own_wage = own_wage;
    o.modern.wage_floor = 60;
    const auto opts = options_of(o, ActionType::VoteLaw);
    EXPECT_EQ(opts.size(), 1u);
    return opts.empty() ? -1 : opts[0].decision.ballot;
}

}  // namespace

TEST(Regime, ACollectivistMayorProposesATighterBand) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 3.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    const auto opts = options_of(adult_view(s, 0.8f), ActionType::ProposeLaw);
    EXPECT_TRUE(proposes(opts, LawKind::PayBand, 25));
    EXPECT_FALSE(proposes(opts, LawKind::PayBand, 35));
    const auto loose = options_of(adult_view(s, 0.2f), ActionType::ProposeLaw);
    EXPECT_TRUE(proposes(loose, LawKind::PayBand, 35));
}

TEST(Regime, AnEarnerAboveTheNewCapVotesAgainstATighterBand) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 3.0f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    // A band of 1.5 caps pay at 90: the one earning 200 loses, the one earning 60 does not.
    EXPECT_EQ(ballot_on_band(s, 200, 15), 0);
    EXPECT_EQ(ballot_on_band(s, 60, 15), 1);
}

TEST(Regime, ALockedRegimeGetsNoRegimeProposal) {
    auto cfg = modern_config();
    cfg.modern.pay_band = 3.0f;
    cfg.modern.regime_locked = true;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    for (float c : {0.2f, 0.8f})
        for (const Option& x : options_of(adult_view(s, c), ActionType::ProposeLaw)) EXPECT_FALSE(regime_law(static_cast<LawKind>(x.decision.law)));
}

TEST(Regime, AMayorRaisesTheAuditAfterAGraftWasFound) {
    auto cfg = modern_config();
    cfg.modern.audit = 0.2f;
    auto sim = make_sim(cfg);
    auto& s = sim->state();
    auto o = adult_view(s, 0.5f);
    EXPECT_FALSE(proposes(options_of(o, ActionType::ProposeLaw), LawKind::Audit, 30));
    o.modern.graft_found_this_term = true;
    EXPECT_TRUE(proposes(options_of(o, ActionType::ProposeLaw), LawKind::Audit, 30));
}

TEST(Regime, APublicMarketImportsBuildingMaterialsWithTheTreasury) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(keeper, kNoAgent);
    s.modern.people[keeper].money = 0;
    s.modern.town.treasury = 100000;
    market(s)->storage[idx(Resource::Wood)] = 0;
    const std::int64_t cost = restock_materials(s, keeper, shop_food_reserve(s));
    EXPECT_GT(market_stock(s, Material::Wood), 0);
    EXPECT_EQ(s.modern.town.treasury, 100000 - cost);
    EXPECT_EQ(s.modern.people[keeper].money, 0);
}

TEST(Regime, MaterialTradeAtAPublicMarketGoesThroughTheTreasury) {
    auto sim = make_sim(public_markets());
    auto& s = sim->state();
    const AgentId keeper = first_with(s, Occupation::Shopkeeper);
    ASSERT_NE(keeper, kNoAgent);
    s.modern.people[keeper].money = 0;
    s.modern.town.treasury = 100000;
    market(s)->storage[idx(Resource::Wood)] = 10;
    std::int64_t buyer = 1000;
    const int bought = buy_material(s, Material::Wood, 2, buyer);
    ASSERT_EQ(bought, 2);
    EXPECT_EQ(s.modern.town.treasury, 100000 + (1000 - buyer));
    EXPECT_EQ(s.modern.people[keeper].money, 0);
    std::int64_t seller = 0;
    const int sold = sell_material(s, Material::Wood, 1, seller);
    ASSERT_EQ(sold, 1);
    EXPECT_EQ(s.modern.town.treasury, 100000 + (1000 - buyer) - seller);
    EXPECT_EQ(s.modern.people[keeper].money, 0);
}

TEST(Regime, NoGuaranteedJobWhenTheTreasuryCannotPayAShift) {
    auto sim = make_sim(guarantee());
    auto& s = sim->state();
    const AgentId a = jobless_adult(s, 0.0f);
    ASSERT_NE(a, kNoAgent);
    fill_town_posts(s, a);
    s.modern.town.treasury = 59;
    Decision d;
    d.action = ActionType::Work;
    complete_now(s, a, d);
    EXPECT_NE(s.modern.people[a].job, Occupation::PublicWorker);
    EXPECT_EQ(s.modern.regime.counters.guarantee_shifts, 0u);
}

TEST(Regime, ASwitchTurnedOnAfterTheStartTakesItsLawFromConfig) {
    auto sim = make_sim(modern_config());
    auto& s = sim->state();
    s.world.clock.tick = kTicksPerDay;
    modern_daily(s);
    ASSERT_TRUE(s.modern.regime.started);
    s.cfg.modern.pay_band = 3.0f;
    s.cfg.modern.inheritance_cap = 50000;
    regime_daily(s);
    EXPECT_FLOAT_EQ(pay_band_now(s), 3.0f);
    EXPECT_EQ(inheritance_cap_now(s), 50000);
    EXPECT_TRUE(regime_hashed(s.modern.regime));
}

TEST(Regime, ATownSiteWithAnEmptyTreasuryIsNotFundable) {
    auto sim = make_sim(social());
    auto& s = sim->state();
    make_homeless(s, kApartmentSeekers);
    s.modern.town.treasury = home_bill(s, BuildingKind::Apartment);
    regime_daily(s);
    ASSERT_EQ(s.modern.regime.social.size(), 1u);
    const Building& site = *s.world.building(s.modern.regime.social[0]);
    s.modern.town.treasury = 0;
    EXPECT_FALSE(site_fundable(s, site)) << "a stalled town block must not hold back private blocks";
}

TEST(Regime, AClosingCooperativeSharesItsTillAmongTheMembers) {
    auto sim = make_sim(coops());
    auto& s = sim->state();
    const AgentId owner = an_owner(s);
    Establishment& e = open_quarry(s, owner);
    ASSERT_TRUE(is_coop(s, index_of(s, e)));
    const auto [w1, w2] = hire_two(s, e);
    e.cash = 3001;
    const auto m0 = s.modern.people[owner].money, m1 = s.modern.people[w1].money, m2 = s.modern.people[w2].money;
    const auto treasury = s.modern.town.treasury;
    const std::int64_t total = modern_money_total(s);
    close_establishments_of(s, owner, Closure::Failed);
    EXPECT_EQ(s.modern.people[owner].money - m0, 1000);
    EXPECT_EQ(s.modern.people[w1].money - m1, 1000);
    EXPECT_EQ(s.modern.people[w2].money - m2, 1000);
    EXPECT_EQ(s.modern.town.treasury - treasury, 1);
    EXPECT_EQ(modern_money_total(s), total);
}

TEST(Regime, TheObserveCacheAnswersAsTheScansDo) {
    std::ifstream f(std::string(ASE_SOURCE_DIR) + "/experiments/18b-socialism.json");
    ASSERT_TRUE(f.good());
    nlohmann::json j = nlohmann::json::parse(f, nullptr, true, true);
    j["population"] = 600;
    j["seed"] = 1;
    j["output_dir"] = test::temp_dir("regime-observe-cache").generic_string();
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    Simulation sim(config_from_json(j), std::move(o));
    sim.initialize();
    sim.run_ticks(3 * kTicksPerDay);
    const auto& s = sim.state();
    ASSERT_GT(s.modern.districts.size(), 1u);

    constexpr std::array kinds{BuildingKind::Sawmill, BuildingKind::Quarry, BuildingKind::Brickworks,
                               BuildingKind::Bakery,  BuildingKind::Restaurant, BuildingKind::Shop};
    struct Seen {
        std::vector<std::string> prompts, open;
        std::vector<int> duty, homes;
        std::vector<AgentId> holders;
    };
    auto look = [&] {
        Seen out;
        const ObservationLimits lim;
        for (std::size_t j = 0; j < kOccupationCount; ++j)
            for (std::size_t d = 0; d < s.modern.districts.size(); ++d) out.holders.push_back(holder_at(s, static_cast<Occupation>(j), d));
        for (AgentId a = 0; a < s.pop.size(); ++a) {
            if (!s.pop.alive[a]) continue;
            const AgentObservation ob = observe(s, a, Trigger::Morning, lim);
            const ModernView& v = ob.modern;
            out.prompts.push_back(render_prompt(ob));
            out.duty.push_back(v.market_open * 4 + v.doctor_on_duty * 2 + v.teacher_on_duty);
            out.homes.push_back(static_cast<int>(v.home_choice) * 16 + v.can_build_home[0] + v.can_build_home[1] * 2 + v.can_build_home[2] * 4 +
                                v.can_build_home[3] * 8);
            for (BuildingKind k : kinds) {
                const Validation r = opener_check(s, a, k);
                out.open.push_back(std::to_string(r.ok) + r.why);
            }
        }
        return out;
    };
    const Seen plain = look();
    Seen cached;
    {
        const ObserveScope scope(s.modern.observe);
        cached = look();
    }
    EXPECT_EQ(cached.prompts, plain.prompts);
    EXPECT_EQ(cached.open, plain.open);
    EXPECT_EQ(cached.duty, plain.duty);
    EXPECT_EQ(cached.homes, plain.homes);
    EXPECT_EQ(cached.holders, plain.holders);

    auto linear = [&](Vec2i from) {
        std::optional<Vec2i> best;
        int best_d = kLotReach + 1;
        for (Vec2i p : roadside_lots(s))
            if (const int d = chebyshev(p, from); d < best_d && free_lot(s, p)) {
                best_d = d;
                best = p;
            }
        return best;
    };
    int found = 0;
    for (int y = 0; y < s.world.height(); y += 3)
        for (int x = 0; x < s.world.width(); x += 3) {
            const Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            const auto want = linear(p), got = housing_lot(s, p);
            ASSERT_EQ(got.has_value(), want.has_value()) << x << "," << y;
            if (!want) continue;
            ++found;
            ASSERT_EQ(got->x, want->x) << x << "," << y;
            ASSERT_EQ(got->y, want->y) << x << "," << y;
        }
    EXPECT_GT(found, 0);
}
