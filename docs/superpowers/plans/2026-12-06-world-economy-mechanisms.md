# World economy mechanisms (W1–W4) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give the modern village, on by default and for every regime, a price rule anchored to an outside cost (or
administered with lagged information), informal sales between people for money, productivity that grows with
experience and investment, and corruption by whoever handles public money.

**Architecture:** New state lives in one tail block of the modern snapshot (`EconomyState` in a new
`src/modern/economy.hpp`), with one source file per mechanism (`prices.cpp`, `informal.cpp`, `productivity.cpp`,
`corruption.cpp`). Shared files get small hook calls only: `update_prices` (modern.cpp), the `Sell`/`Buy` cases and
the Farmer harvest (modern.cpp), the output line of `production_shift` (establishments.cpp, allowed by 2f), the
daily loop. Every mechanism draws from its own RNG stream (`Rng(mix_seed(seed, tag ^ id), tick)`).

**Tech Stack:** C++23, MSVC, CMake/Ninja, GoogleTest, nlohmann::json.

**Spec:** `docs/superpowers/specs/2026-12-06-modern-socialism-design.md` (sections W1–W4 and "Answers to the
builder check"). This is plan 1 of 3; plan 2 (regime S1–S8) and plan 3 (experiment) are written after this lands.

## Global Constraints

- Modern village only; other scenarios allocate nothing (`ModernSystem::enabled` false → no economy state).
- On by default (owner, `docs/DECISIONS.md` 2026-12-06); every switch can be turned off from the config.
- New hot state into the snapshot and `modern_hash` together; `kSnapshotVersion` 19 → 20 in Task 1 (tell 2f).
- Money only changes hands inside; leaving or entering the town goes through `MoneyLedger` (`money_ok` must hold).
  Resources only move between inventories, storage and land (`conservation_ok` must hold).
- 1 simulated day = 1 year of life (`days_per_year` 1); every "daily" rate is per simulated day.
- Shared files: do not touch `free_slot`, `production_wage`, `payroll_owed`, `cannot_pay` (PEND-097 fix of 2f);
  `materials.cpp`, `housing.cpp`, `actions.cpp`, core proposals and `ActionType` stay untouched (a new action would
  reshape the brain and psyche tables). Re-read a shared file right before each edit; message 2f when a task lands.
- Comments: minimum, only the non-obvious why, no dates or history (`.claude/rules/code-comments.md`).
- Build: `powershell -ExecutionPolicy Bypass -File <scratchpad>\bm.ps1 -Dir socialism -Test [-Filter X]`
  (`build/socialism`); full suite after each task, expected all pass except the native skip.
- No commits (the owner commits); "Commit" steps below are replaced by "update ODD + PENDENCIAS if needed".

## Review Focus

- A person who is both seller and the only one in reach (target == self, or target dead/left): validation refuses,
  no money moves. Pinned in Task 2 (`Informal.CannotSellToYourselfOrToSomeoneGone`).
- A minor buying informally: pays with the family account like the market (`payer_for`), never goes negative.
  Pinned in Task 2 (`Informal.AChildBuysWithTheFamilyMoneyNeverBelowZero`).
- Administered price review with zero units restocked in the period (no cost information): keeps the previous price,
  no division by zero. Pinned in Task 1 (`Prices.AReviewWithNothingRestockedKeepsThePrice`).
- Corruption when the treasury is empty or below the amount: diverts at most what exists, never negative.
  Pinned in Task 4 (`Corruption.NeverTakesMoreThanThePoolHolds`).
- Loading a v19 snapshot: refused with the version message as before (no silent zero state). Covered by the
  existing persistence tests after the version bump; Task 1 adds `Economy.SnapshotRoundTripKeepsTheEconomy`.

---

### Task 1: Economy state block and the price rule (W2)

**Files:**
- Create: `src/modern/economy.hpp` (state), `src/modern/prices.cpp`
- Modify: `src/core/config.hpp` (`ModernConfig`), `src/core/config.cpp` (read/write/validate the keys),
  `src/modern/modern.hpp` (`ModernSystem::economy` member), `src/modern/modern.cpp` (`update_prices` delegates,
  shopkeeper restock unit cost, farmer/`Sell` price, `modern_to_blob`/`from_blob`/`modern_hash` tail, `modern_json`
  "economy" block, failed-buy counting), `src/persistence/snapshot.hpp` (`kSnapshotVersion = 20`),
  `src/CMakeLists.txt` (new sources)
- Test: create `tests/simulation/test_economy.cpp` (add to `tests/CMakeLists.txt`)

**Interfaces:**
- Produces:
  - `enum class PriceRule : std::uint8_t { Market, Administered };` in `economy.hpp`
  - `struct DistrictEconomy { std::int32_t plan_food = 0, plan_water = 0; std::int64_t period_cost_food = 0,
    period_cost_water = 0; std::int64_t period_units_food = 0, period_units_water = 0; std::int32_t next_review_day = 0;
    std::uint32_t stockout_ticks = 0, failed_buys = 0; };`
  - `struct EconomyState { std::vector<DistrictEconomy> districts; /* later tasks append */ };` and
    `EconomyState economy;` in `ModernSystem`
  - `int outside_cost(const WorldState& s, Resource r);` — `cfg.food_price * wholesale_pct / 100` (water likewise), ≥ 1
  - `void prices_daily(WorldState& s);` (called where `update_prices` was), `void prices_note_restock(WorldState& s,
    std::size_t district, Resource r, int units, std::int64_t cost);`, `void prices_note_failed_buy(WorldState& s,
    std::size_t district);`
  - `void economy_to_blob(BlobWriter&, const EconomyState&)`, `void economy_from_blob(BlobReader&, EconomyState&)`,
    `void economy_hash(HashAdd&, const EconomyState&)` (use the types `modern.cpp` already uses for blob and hash)
  - Config: `modern.price_rule` ("market" | "administered", default "market"), `modern.markup_pct` (default 67:
    keeps today's 12 and 3 at the usual stock), `modern.plan_review_years` (default 1.0),
    `modern.plan_margin_pct` (default 0)

- [ ] **Step 1: Write the failing tests** in `test_economy.cpp` (use `modern_config()`/`make_sim()` like
  `test_modern.cpp`):
  - `Prices.MarketRuleKeepsTodaysPriceAtTheUsualStock`: fresh village, `prices_daily(s)` → district 0 food price 12,
    water 3.
  - `Prices.RestockPaysTheOutsideCostWhateverTheShelfPrice`: empty the district-0 market food, run `prices_daily`
    (retail rises to ≥ 18), give the shopkeeper 10 000, complete one shopkeeper Work shift → shopkeeper money
    decreased by exactly `units_ordered * outside_cost(s, Food)` + water part (assert via the `restocked ... for R$X`
    event amount equal to that sum).
  - `Prices.AdministeredPriceHoldsBetweenReviewsAndFollowsLastPeriodCost`: `price_rule` administered,
    `plan_margin_pct` 10; set `period_cost_food = 700`, `period_units_food = 100`, `next_review_day = day`; run
    `prices_daily` → food price 8 (7 × 1.10 rounded); empty the shelf and run `prices_daily` the next day before the
    next review → still 8.
  - `Prices.AReviewWithNothingRestockedKeepsThePrice`: administered, period units 0 at review → price unchanged.
  - `Prices.AnEmptyShelfIsCountedAsAShortage`: empty district-0 food, a hungry adult with money tries `Buy` food →
    `failed_buys` 1 and `stockout_ticks` > 0 after one tick of `prices_daily`'s per-tick hook (see Step 3).
  - `Economy.SnapshotRoundTripKeepsTheEconomy`: set non-default district economy values, save/load blob, equal; and
    `modern_hash` differs when `plan_food` differs.

- [ ] **Step 2: Run** `bm.ps1 -Dir socialism -Test -Filter "Prices.*:Economy.*"` → FAIL (not defined).

- [ ] **Step 3: Implement.** `prices_daily` replaces the body of `update_prices` for food and water (materials keep
  `update_material_prices`). Market rule: `retail = max(1, round(outside_cost × (1 + markup_pct/100) × swing))`, swing
  = today's `clamp(1 + 0.6 × scarcity, 0.8, 1.6)`. Administered: at `day >= next_review_day`, if period units > 0,
  `plan = round(period_cost / period_units × (1 + margin/100))`, reset the period, `next_review_day = day +
  max(1, round(plan_review_years × days_per_year))`; retail = plan (no swing). Shopkeeper restock and farmer/`Sell`
  pay `outside_cost` per unit instead of `wholesale(retail)`; restocks call `prices_note_restock`. Stockout: count one
  tick per district whose market food storage is 0, from the existing per-tick modern hook (or the daily loop × ticks
  if no per-tick hook exists: then the test asserts on the daily count). Failed `Buy` with "out of stock" calls
  `prices_note_failed_buy`. Tail block written after the last existing tail field, read with `if (!r.done())`.
  `modern_json` gains `"economy": {"price_rule", "districts": [{food_price, water_price, stockout_ticks,
  failed_buys}]}`.

- [ ] **Step 4: Run** the filtered tests → PASS; then the full suite → all pass (only `Native*` skipped). Any
  existing test that asserted a restock amount at 60 % of a raised price is updated to the outside cost and the
  change is named in the hand-off.

- [ ] **Step 5: Docs.** ODD rows "Work and money (modern)" (price rule, outside cost) and a new row "Prices
  (modern)"; message 2f (hash moved, snapshot v20).

### Task 2: Informal sale between people (W1)

**Files:**
- Create: `src/modern/informal.cpp`, declarations in `economy.hpp`
- Modify: `src/modern/modern.cpp` (`modern_validate`/`modern_destination`/`modern_complete` cases `Sell` and `Buy`
  branch when `d.target != kNoAgent`; `modern_affordances`/`modern_options` add the person-targeted options;
  `modern_schema` adds `target` and `price` to `sell`/`buy`), `src/core/config.*`
- Test: `tests/simulation/test_economy.cpp`

**Interfaces:**
- Consumes: `outside_cost`, `district_of`, `payer_for`, `EconomyState`.
- Produces:
  - `Decision` reuse: `Sell`/`Buy` with `target` = the other person, `resource` Food or Water, `amount` 1–5,
    `offer_amount` = unit price in reais.
  - `struct InformalCounters { std::uint64_t sales = 0, fines = 0; std::array<std::int64_t, 2> units{}, value{},
    official_value{}; };` appended to `EconomyState` (index 0 food, 1 water; `official_value` = units × official
    retail where the buyer lives, for the premium)
  - `bool informal_buyer_accepts(const WorldState& s, AgentId buyer, Resource r, int amount, int price);`
  - `bool informal_seller_accepts(const WorldState& s, AgentId seller, Resource r, int amount, int price);`
  - `int informal_ask(const WorldState& s, AgentId seller, AgentId buyer, Resource r);` (the price the utility
    policy offers)
  - Config: `modern.informal_legal` (default true), `modern.informal_detection` (default 0.1, chance per illegal
    sale), `modern.informal_fine_days` (default 5: fine = 5 × the official retail of the units)
- Rules (assumed constants, declared in the ODD):
  - Buyer's willingness per unit = official retail where the buyer lives × (1 + 2 × urgency), urgency = need/100
    (hunger for food, thirst for water), and × 1.5 more when the buyer's shelf is empty or the market closed or
    farther than 30 tiles; accepts if price ≤ willingness and the payer can pay.
  - Seller keeps 2 units for themself; reservation = official retail × (1 + need/100); `informal_ask` = official
    retail × (1 + 0.5 × buyer-shelf-empty + 0.3 × ambition), at least the reservation.
  - Money moves payer → seller untaxed; goods seller → buyer inventory. If `informal_legal` is false: with
    `informal_detection` (own stream, tag `0x1F0`) goods go to the buyer's district market storage and the seller pays
    the fine to the treasury (as far as their money goes); event "fined for selling on the street".

- [ ] **Step 1: Failing tests:**
  - `Informal.AHungryNeighbourBuysFoodForMoneyAndNoTaxIsPaid`: seller with 6 food next to a buyer with hunger 90 and
    100 reais, buyer's market food emptied; seller `Sell` target buyer, 2 food at price 20 → buyer food +2, seller
    money +40, buyer money −40, treasury unchanged, `informal.sales` 1, `modern_money_total` unchanged.
  - `Informal.NobodyBuysAboveWhatTheyAreWillingToPay`: buyer hunger 0, shelf stocked, price 100 → refused, nothing
    moves, event outcome contains "would not pay".
  - `Informal.ASellerWontSellBelowTheirReservation`: `Buy` from a hungry seller at price 1 → refused.
  - `Informal.CannotSellToYourselfOrToSomeoneGone`: target self → validation fails; target dead → fails.
  - `Informal.AChildBuysWithTheFamilyMoneyNeverBelowZero`: child with 0, mother with 30; price 20 × 1 → mother
    −20; price 20 × 2 → refused.
  - `Informal.IllegalSaleCanBeFinedAndTheGoodsGoToTheMarket`: `informal_legal` false, `informal_detection` 1.0 →
    goods in market storage, seller fined 5 × retail × units (or all their money), treasury up by the fine.
  - `Informal.TheUtilityPolicyOffersABuyFromANeighbourWhenTheShelfIsEmpty`: hungry adult with money, own market
    empty, a neighbour within perception carrying 6 food → `modern_options` contains a `Buy` with that target.
- [ ] **Step 2: Run** `-Filter "Informal.*"` → FAIL.
- [ ] **Step 3: Implement** the branch in validate/destination (walk to the target like `Talk`)/complete, the
  acceptance rules, counters and events ("sold N food to #id for R$X on the street"), the options (score: seller =
  0.2 + 0.4 × buyer-looks-hungry + 0.2 × ambition − 0.3 × own hunger; buyer = urgency × (shelf empty or closed ?
  1.0 : 0.2)), the schema fields.
- [ ] **Step 4: Run** filtered → PASS; full suite → pass.
- [ ] **Step 5: Docs:** ODD row "Informal sale (modern)"; `modern_json` "economy.informal" (sales, units, value,
  premium = value/official_value − 1, fines).

### Task 3: Productivity and innovation (W3)

**Files:**
- Create: `src/modern/productivity.cpp`, declarations in `economy.hpp`
- Modify: `src/modern/establishments.cpp` (only the output amounts in `production_shift`: the `r.out_n` passed to
  `harvest` and added to `out_stock`), `src/modern/modern.cpp` (Farmer `want` in `modern_complete`; daily call),
  `src/core/config.*`
- Test: `tests/simulation/test_economy.cpp`

**Interfaces:**
- Produces:
  - `struct Productivity { float level = 1.0f, carry = 0.0f; double cumulative = 0.0; };`
  - `EconomyState` gains `std::vector<Productivity> establishments;` (index = `ModernSystem::establishments` index,
    grown on demand), `std::vector<Productivity> farms;` (per district), `float frontier = 1.5f;`,
    `std::uint64_t investments = 0, investments_won = 0; std::int64_t invested = 0;`
  - `int productive_output(WorldState& s, Productivity& p, int base);` — returns `floor(base × level + carry)`, keeps
    the fraction in `carry`, adds the result to `cumulative`, updates `level` by the learning curve.
  - `void productivity_daily(WorldState& s);` — investment and diffusion.
  - Config: `modern.innovation` (default true), `modern.learning_ratio` (0.85), `modern.invest_share` (0.1),
    `modern.invest_step` (0.05), `modern.diffusion` (0.02).
- Rules (Wright's law; assumed values declared):
  - learning: `level = min(frontier, (1 + cumulative / 100)^b)`, `b = -log2(learning_ratio)` (0.234 at 0.85).
  - investment (once a day per open establishment with an owner): if cash > the establishment's two days of
    payroll + its reserve, with chance `0.3 × (0.5 + openness/2 + curiosity/2)/1.5` (own stream, tag `0x1F1`) spend
    `invest_share` of the cash above that to outside (ledger outflow); success chance `min(0.5, spent / 2000)` →
    `level *= 1 + invest_step` and `frontier = max(frontier, level × 1.1)`.
  - diffusion: each establishment moves `diffusion` of the gap toward the best `level` of its kind; farms toward the
    best farm.
  - farms: the Farmer's `want` goes through `productive_output` of the district's farm entry.
- [ ] **Step 1: Failing tests:**
  - `Productivity.MoreCumulativeOutputMeansMoreOutputPerShift`: `Productivity p{}`, call `productive_output(s, p, 5)`
    1 000 times → the last call returns ≥ 6 and `p.level` > 1.2.
  - `Productivity.FractionalGainsAccumulateInsteadOfRounding`: `p.level = 1.01`, 100 calls with base 5 → sum = 505.
  - `Productivity.TheLevelNeverPassesTheFrontier`: frontier 1.5, cumulative 1e9 → level 1.5.
  - `Productivity.ASuccessfulInvestmentRaisesItSpendsCashAndLeavesTheTown`: an open establishment with 20 000 cash,
    force success (test hook: invest chance and success 1.0 via config), `productivity_daily` → level × 1.05, cash
    down by the spent amount, `ledger.outflow` up by the same, `money_ok`.
  - `Productivity.BestPracticeSpreadsToTheSameKind`: two quarries 1.0 and 2.0 → after one day the first is 1.02.
  - `Productivity.FarmHarvestGrowsWithTheDistrictsExperience`: district farm level 1.5, Farmer shift wanting 6 on a
    full field → harvests 9.
- [ ] **Step 2–4:** run (FAIL) → implement → run filtered and full suite (PASS).
- [ ] **Step 5: Docs:** ODD row "Productivity (modern)"; `modern_json` "economy.productivity" (mean and max level by
  kind, farms, frontier, investments, won, invested); macro sample gains `productivity_mean` (observation only).

### Task 4: Corruption (W4)

**Files:**
- Create: `src/modern/corruption.cpp`, declarations in `economy.hpp`
- Modify: `src/modern/modern.cpp` (daily call; `modern_conversation` hook for witnesses; mayor removal path),
  `src/core/config.*`
- Test: `tests/simulation/test_economy.cpp`

**Interfaces:**
- Produces:
  - `enum class Pool : std::uint8_t { Treasury, Count };` (plan 2 appends PublicMarket, Fund, Coop)
  - `struct Graft { AgentId who = kNoAgent; Pool pool = Pool::Treasury; std::int64_t amount = 0; std::int32_t day = 0;
    std::uint16_t known_by = 0; bool detected = false; };`
  - `EconomyState` gains `std::vector<Graft> grafts;` (open cases, last 5 years kept; older undetected are closed as
    "never found"), `std::int64_t diverted = 0, recovered = 0; std::uint64_t graft_cases = 0, graft_detected = 0,
    removals = 0;`
  - `float honesty(const WorldState& s, AgentId a);` — `clamp01(0.4 A + 0.4 C + 0.2 Empathy)`
  - `std::vector<std::pair<AgentId, Pool>> custodians(const WorldState& s);` — today: the living mayor → Treasury
  - `void corruption_daily(WorldState& s);`, `void corruption_conversation(WorldState& s, AgentId speaker, AgentId
    listener);`
  - Config: `modern.corruption` (default true), `modern.audit` (0.2 a year), `modern.whistle` (0.02 per talk),
    `modern.public_after` (5 knowers make it public), `modern.graft_share` (0.01 of the pool, at most 10 × mayor
    salary)
- Rules (assumed, declared; sensitivity in plan 3):
  - daily per custodian (own stream, tag `0x1F2`): need = money below `living_reserve` ? 1 : 0; temptation =
    `(1 − honesty) × (0.5 + 0.5 need) × (1 − audit)`; chance = `0.2 × temptation²`; amount =
    `min(pool, graft_share × pool, 10 × mayor_salary)`; pool → custodian's money; open a `Graft`.
  - detection per open case per day: `audit`; witness: in a face-to-face conversation the custodian's listener learns
    one open case with `whistle` → `known_by++`, listener's trust in the custodian −0.2; `known_by ≥ public_after` →
    detected.
  - detected: recover `min(amount, money)` to the pool, fine `min(remaining money, amount)` to the treasury; a mayor is
    removed (`mayor = kNoAgent`, `election_day` = next day + campaign) with event "removed from office for diverting
    R$X"; `removals++`.
- [ ] **Step 1: Failing tests:**
  - `Corruption.AnHonestMayorNeverDiverts`: mayor with A = C = Empathy = 1 → 200 days of `corruption_daily` → 0 cases.
  - `Corruption.DivertedMoneyLeavesTheTreasuryForTheMayorAndIsConserved`: mayor A = C = Empathy = 0, audit 0, force
    chance via a test config → treasury down by X, mayor up by X, `modern_money_total` unchanged.
  - `Corruption.NeverTakesMoreThanThePoolHolds`: treasury 5 → amount ≤ 5, treasury ≥ 0.
  - `Corruption.AnAuditCatchesItReturnsTheMoneyAndRemovesTheMayor`: open case, audit 1.0 → treasury recovered,
    mayor removed, event text.
  - `Corruption.WitnessesWhoKnowTrustTheCorruptLess`: whistle 1.0, one conversation → listener trust toward mayor
    lower by 0.2, `known_by` 1.
  - `Corruption.NoCorruptionWhereNobodyHoldsPublicMoney`: no mayor → no case; non-modern scenario → no state.
- [ ] **Step 2–4:** run (FAIL) → implement → filtered and full suite (PASS).
- [ ] **Step 5: Docs:** ODD row "Corruption (modern)"; `modern_json` "economy.corruption" (cases, detected,
  diverted, recovered, removals, open); macro sample gains `diverted` (observation only).

### Task 5: Check on today's town, docs and hand-off

**Files:**
- Modify: `docs/ODD.md` (rows from tasks 1–4 reviewed together), `CIVILIZATION_MODEL.md` (Economy row),
  `tools/summarize_macro.py` (`METRICS` += `productivity_mean`, `diverted`), `CLAUDE.md` (one line on the new
  `modern.*` keys under the modern village command), `PENDENCIAS.md` (anything found), memory file of the project
- Create: `docs/reports/world-economy.md`

- [ ] **Step 1:** 20 century futures on the current start point with every W on:
  `SNAP=runs/pend093/p30-now/society.snap bash <scratchpad>/pend093.sh build/socialism/apps/ase/ase.exe runs/world-economy/on`
  compared with `runs/pend093/fix3-default` (same start point, engine before W1–W4). Gates: conservation 20/20,
  `money_ok` 20/20, hunger deaths ≤ control + 2 sd.
- [ ] **Step 2:** 10 000-person pilot, 20 years, 1 seed, `--no-log`, timing and sanity (prices, informal share,
  productivity mean, corruption cases), compared with `runs/macro17v2` year 20 where comparable.
- [ ] **Step 3:** write `docs/reports/world-economy.md` (what each mechanism did on today's town, magnitudes, limits,
  assumed constants), ODD/CIVILIZATION_MODEL/CLAUDE.md/summarize_macro, message 2f, then plan 2.
