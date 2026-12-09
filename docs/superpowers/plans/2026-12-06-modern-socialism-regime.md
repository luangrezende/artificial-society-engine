# Modern socialism regime (S1–S8) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Eight switchable regime rules (public essentials, cooperatives, job guarantee, pay band, progressive tax and
capped inheritance, public fund, social housing, laws over the regime) on top of the world economy, so the 200-year
experiment can compare a market town and a modern-socialist town, and each switch alone.

**Architecture:** One new state block `RegimeState` (`src/modern/regime.hpp`) owned by `ModernSystem`, appended to the
modern blob after 2f's commerce block (no snapshot version bump; read with `if (!r.done())`). Rules live in
`src/modern/regime.cpp`; shared files get one-line hooks only. The regime's live parameters (pay band, inheritance cap,
guarantee wage, dividend share, informal trade legal, audit) are town state set from config at start and moved by laws.

**Tech Stack:** C++23, gtest (`tests/simulation/test_regime.cpp`), build `bm.ps1 -Dir socialism`.

**Spec:** `docs/superpowers/specs/2026-12-06-modern-socialism-design.md` ("The regime switches", "Answers to the builder
check" 4–9, 12).

## Global Constraints

- `modern.regime` = `market` (default, every S off) or `modern_socialism` (every S on); each S key can be set alone and
  overrides the preset. `modern.regime_locked` (default false) stops laws over the regime (the locked arm).
- Every money move keeps `money_ok`; outside money (fund return) is booked in `ledger.inflow`.
- New random draws: own stream, tag 0x1F3 (regime). A switch that is off draws nothing and changes nothing: the control
  run's `state_hash` with all S off equals today's.
- Shared files: one-line hooks only, after 2f's OK (function list sent first): `establishments.cpp`
  (`close_establishments_of`, the wage line of `production_shift`), `materials.cpp` (`unpayable`), `vocab.hpp`
  (`Occupation::PublicWorker` and new `LawKind`s appended at the end).
- Assumed constants declared in `docs/ODD.md` and the report; none tuned to a result.

## Review Focus

1. Money leaks when a public wage, dividend or share is paid with an empty treasury, fund or till: pay only what exists,
   count the shortfall (spec answer 4).
2. Cooperative takeover with no worker left, or a manager who dies or leaves: the establishment closes as today.
3. Social flats and the waiting list when a tenant dies, moves or the block's only household leaves.
4. Laws that set a parameter out of range (band < 1, negative cap, audit > 1): clamped by the law's bounds.
5. Snapshot from before the regime (no regime block) loads with every S off and defaults; round trip keeps everything.

---

### Task 1: Regime state, config, laws plumbing (S8 skeleton)

**Files:** Create `src/modern/regime.hpp`, `src/modern/regime.cpp`, `tests/simulation/test_regime.cpp`; modify
`src/core/config.hpp/.cpp`, `src/modern/modern.hpp` (member), `modern.cpp` (blob tail, hash, json, `modern_daily` one
line `regime_daily(s)` before `productivity_daily`, `close_law`/ProposeLaw validate generalised through `law_value` and
`law_apply`), `src/modern/vocab.hpp` (LawKind), `informal.cpp`/`corruption.cpp` (read live legal/audit),
`src/CMakeLists.txt`, `tests/CMakeLists.txt`.

**Interfaces (produces):**
- Config keys: `regime` ("market"|"modern_socialism"), `regime_locked`, `public_markets`, `cooperatives`,
  `job_guarantee`, `pay_band` (float, 3; 0 = no band), `tax_brackets`, `inheritance_cap` (int64, 50000; 0 = none),
  `public_fund`, `fund_tax_share` (0.5), `fund_return` (0.03 per year), `dividend_share` (0.5), `social_housing`,
  `social_rent_pct` (25), `guarantee_wage` (60), `shop_wage` (90), `coop_reserve_pct` (20). S switches are bools,
  default false; the `modern_socialism` preset sets all eight true when the key is absent.
- `struct RegimeState { bool on[8]; float pay_band, audit; std::int64_t inheritance_cap, guarantee_wage; float dividend_share;
  bool informal_legal; std::int64_t fund = 0, fund_in = 0, fund_out = 0, dividends = 0, estate_capped = 0; ... }`
  (exact counters per task); `enum class Switch : uint8_t { PublicMarkets, Cooperatives, JobGuarantee, PayBand,
  TaxBrackets, PublicFund, SocialHousing, Count }` (S8 is always on); `bool regime_on(const WorldState&, Switch)`.
- `void regime_init(WorldState&)` (from `modern_init`), `void regime_daily(WorldState&)`.
- `LawKind` gains, at the end: `PayBand, InheritanceCap, GuaranteeWage, DividendShare, InformalLegal, Audit`;
  `int law_value(const WorldState&, LawKind)`, `void law_apply(WorldState&, LawKind, int)`,
  `std::pair<int,int> law_bounds(LawKind)`, `bool law_offered(const WorldState&, LawKind)` (InformalLegal and Audit in
  every arm; the others only with their switch on; none with `regime_locked`). Integer law values: pay band in tenths
  (30 = 3.0, 10–100), cap in thousands (0–1000), guarantee wage (0–200), dividend share and audit in percent (0–100),
  informal legal 0/1.
- `bool informal_legal_now(const WorldState&)`, `float audit_now(const WorldState&)` used by W1/W4.

- [ ] Tests: `Regime.MarketPresetLeavesEverySwitchOff`, `Regime.SocialismPresetTurnsAllOnAndAKeyOverridesIt`,
  `Regime.ControlHashUnchangedWithRegimeOff` (same seed, 2 days, hash equals a run with the regime keys absent),
  `Regime.SnapshotRoundTripKeepsRegime`, `Regime.SnapshotWithoutRegimeBlockLoadsDefaults`,
  `Regime.LawOnAuditChangesDetection` (pass Audit law → `audit_now` changes), `Regime.LockedArmOffersNoRegimeLaw`,
  `Regime.LawValueClampedToBounds`. Run → FAIL (no symbol).
- [ ] Implement; run `bm.ps1 -Dir socialism -Test -Filter "Regime.*"` → PASS; whole suite green.

### Task 2: S5 progressive tax and capped inheritance

**Files:** `regime.cpp`; one line in `earn()` (`modern.cpp`): `tax = regime_tax(s, gross)` when brackets on; one block
in `modern_on_death` before the heirs split: `c.money -= regime_cap_estate(s, c.money)`.

- Brackets on each pay (marginal, per shift gross): 0 % up to 60, 15 % to 100, 30 % to 150, 45 % above; the TaxRate law
  shifts every non-zero bracket by (tax_pct − 15) points, floor 0.
- Estate above `inheritance_cap` goes to the fund (treasury if the fund is off), only when there are heirs (without heirs
  it all goes to the town as today). Houses and blocks pass as today (ruling).
- [ ] Tests: `Regime.BracketsTaxHighPayMore` (gross 200 → 0+6+15+22.5 = 43.5 → 43 or 44 by llround), `Regime.BracketsFollowTaxLaw`,
  `Regime.EstateAboveCapGoesToFundHeirsKeepCap`, `Regime.NoCapWithSwitchOff`. RED, implement, GREEN, suite.

### Task 3: S6 public fund

**Files:** `regime.cpp`; `earn()` hook (fund_tax_share of each tax to the fund); `corruption.cpp` (`Pool::Fund`, the mayor is
its custodian; `pool_cash`).

- Fund return: each year `fund × fund_return` enters from outside (`ledger.inflow`); `dividend_share` of the return is
  split equally among living adults (remainder stays); the rest stays in the fund.
- The fund pays for social blocks (Task 8). Counters: `fund_in`, `fund_out`, `dividends`.
- [ ] Tests: `Regime.FundGetsTaxShare`, `Regime.FundReturnEntersFromOutsideAndPaysDividend` (money_ok holds),
  `Regime.DividendShareLawChangesPayout`, `Corruption.MayorCanDivertFromFund`. RED, implement, GREEN, suite.

### Task 4: S1 public essentials

**Files:** `modern.cpp` market Buy/Sell/restock lines (who receives or pays: `shop_purse(s, district)` = treasury when
on, else the shopkeeper), utilities block (treasury pays, `pay_from_town`, unpaid counted), shopkeeper wage (`paid_by_town`
includes Shopkeeper when on, at `shop_wage`); price rule forced `administered` with margin 0 when on (`prices.cpp`);
`corruption.cpp` custodians gain each shopkeeper (Pool::Treasury, cap 10 × shop wage).
- [ ] Tests: `Regime.PublicMarketSaleGoesToTreasury`, `Regime.PublicRestockPaidByTreasuryAndLimitedByIt`,
  `Regime.PublicShopkeeperPaidAWage`, `Regime.UtilitiesFreeAtUseWithTreasury`, `Regime.PublicMarketsUseAdministeredPrice`,
  `Corruption.PublicShopkeeperIsACustodian`. RED, implement, GREEN, suite.

### Task 5: S3 job guarantee

**Files:** `vocab.hpp` (`Occupation::PublicWorker` appended, name "public_worker"); `modern.cpp` `vacancy_for` (before
Farmer: PublicWorker when on and `guarantee_wage` after tax ≥ the person's farm shift value at outside cost,
(5 + 5 × food skill) × outside food cost); Work case `PublicWorker`: Builder's maintenance labour (site, street, paving)
without the town Builder's wage, paid `guarantee_wage` from the treasury (`paid_by_town`); at each shift start a public
worker takes a real vacancy if one is free (vacancy_for without the guarantee).
- [ ] Tests: `Regime.UnskilledAdultTakesGuaranteeJob`, `Regime.SkilledFarmerKeepsFarming`, `Regime.GuaranteeWageFromTreasuryUnpaidWhenEmpty`,
  `Regime.PublicWorkerMovesToRealVacancy`, `Regime.NoGuaranteeWhenOff`. RED, implement, GREEN, suite.

### Task 6: S4 pay band

**Files:** `regime.cpp` `std::int64_t regulated_wage(const WorldState&, std::int64_t gross)`; applied in the Work wage line
(town jobs; not Remote, paid from outside), mayor salary, guarantee and shop wage, and the one wage line of 2f's
`production_shift` (before the till is charged).
- Floor = the lowest base wage paid inside the town today (production 70, guarantee when on, shop when on, town jobs);
  cap = band × floor. Wages above the cap are cut to it; below the floor raised to it.
- [ ] Tests: `Regime.BandCapsDoctorWage`, `Regime.BandRaisesLowestToFloor`, `Regime.RemoteWorkNotBanded`,
  `Regime.ProductionWageBandedAndTillChargedTheSame` (money_ok). RED, implement, GREEN, suite.

### Task 7: S2 cooperatives

**Files:** `regime.cpp`; `RegimeState.coop` (vector<uint8_t> by establishment index), `close_establishments_of` hook
(`if (regime_takeover(s, e, why)) continue;` for Died and MovedAway), a hook where an establishment opens
(`regime_on_opened(s, index)` from `modern_on_built`/`begin_production_site`, mine via the `modern_on_built` caller);
`productivity.cpp` investment: a coop's chance uses the members' mean openness/curiosity; `corruption.cpp`:
`Pool::Coop`, the manager of each coop is a custodian of its till (cap 10 × the members' mean wage).
- Takeover: with at least one worker, the establishment stays open; the manager is the worker with the highest
  conscientiousness + education (members' choice by trust is a later refinement — ruling), owner = manager.
- Surplus each day: `cash − (kStartCash + 4 × slots × wage)` above zero, times (1 − coop_reserve_pct), split equally
  among members (taxed pay); remainder stays.
- [ ] Tests: `Regime.OwnerDeathTurnsEstablishmentIntoCoop`, `Regime.NoWorkersMeansItCloses`, `Regime.NewEstablishmentOpensAsCoop`,
  `Regime.CoopSurplusSharedEquallyAndTaxed`, `Regime.CoopInvestmentUsesMembers`, `Corruption.CoopManagerCanDivertTill`. RED,
  implement, GREEN, suite.

### Task 8: S7 social housing

**Files:** `regime.cpp`; `RegimeState.social` (vector<BuildingId>); `materials.cpp` `unpayable` one condition
(`&& !regime_social_site(s, site.id)`), `housing.cpp` (mine): `free_flat` skips social blocks; `housing_daily` rent of a
social lease = `social_rent_pct` % of the household's daily pay (2 shifts at the job's base wage, else pension or
benefit), paid to the fund (treasury if off).
- Commission: once a day, with no social block unfinished, at least `kApartmentSeekers` home seekers, and the fund
  (treasury if the fund is off) holding the block's bill, the town lays an Apartment site on the housing lot nearest the
  district with most seekers and moves the bill to the treasury, which pays its materials and labour as for any town site.
- Waiting list: each day vacant social flats go to seekers by need (homeless first, then crowded, then lowest household
  pay, then id); `sign_lease` and the household moves in.
- [ ] Tests: `Regime.TownCommissionsBlockWhenSeekersWait`, `Regime.SocialRentIsAShareOfPay`, `Regime.WaitingListByNeed`,
  `Regime.PrivateMoversDoNotTakeSocialFlats`, `Regime.NoSocialBlocksWhenOff`. RED, implement, GREEN, suite.

### Task 9: S8 laws over the regime and the arms

**Files:** `modern.cpp` `modern_options` ProposeLaw (mayor) and VoteLaw (voter) utility for the new kinds;
`experiments/18*.json` (control, socialism, socialism-locked, each S alone) on the 17a town with arrivals and departures
on.
- Mayor proposes (when offered): collectivist (> 0.55) tightens the band by 0.5, raises guarantee wage by 10 or
  dividend share by 10 when the payer holds a year of it; individualist (< 0.45) loosens the band, raises the cap,
  legalises street trade; anyone raises audit by 10 after a removal for graft in the last term.
- Voter: yes by collectivism and own interest (earners above the cap oppose a tighter band; heirs-to-be with savings
  above the cap oppose a lower cap; those on the guarantee or poor favour guarantee and dividend; street sellers favour
  legal street trade), minus tradition × change, as today's laws.
- [ ] Tests: `Regime.CollectivistMayorProposesTighterBand`, `Regime.EarnerAboveCapVotesAgainstTighterBand`,
  `Regime.LockedArmNoProposal`. RED, implement, GREEN, suite. Short run of each S alone and the full regime, 10 days at
  300 people: money_ok, conservation_ok, no hunger rise.

### Task 10: Docs

`docs/ODD.md` (one row per S), `CIVILIZATION_MODEL.md`, `CLAUDE.md` command line, `docs/DECISIONS.md` untouched (owner
decisions are already there), report section stub for plan 3.
