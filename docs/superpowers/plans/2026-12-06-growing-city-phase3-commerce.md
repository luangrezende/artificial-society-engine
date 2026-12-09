# Growing city, phase 3: commerce — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the modern village, people with savings open a bakery, a restaurant or a shop when they observe the service
missing or overloaded. They own it, hire, price from cost, and close it when it keeps losing money. People buy bread,
meals, clothes and household goods. The experiment measures who opens what, how long businesses survive, and the
effect on money concentration against a control without commerce.

**Architecture:**
- **Businesses are establishments.** A commerce building opens the same `Establishment` record as phase 1 production
  (owner, till, workers, losing days, closing). What only commerce needs (shelf stock, prices, service counters) lives
  in a new modern-only module `src/modern/commerce.*`, in a vector parallel to `ModernSystem::establishments` (the
  pattern of `EconomyState::establishments`). The `Establishment` struct does not change.
- **Goods are not `Resource`s.** `Resource` and `ActionType` feed every agent's network input, so growing either would
  re-baseline the established village. Goods live in a modern-only per-person store; buying uses the existing `Buy`
  action with `Decision::item` carrying a good code; eating bread uses the existing `Eat` action.
- **Unchanged outside modern:** every rule is gated on `s.modern.active()`; the established `state_hash` does not move.

**Tech Stack:** C++23, MSVC/Ninja, GoogleTest, the viewer (OpenGL 3.3 + Dear ImGui).

**Spec:** `docs/superpowers/specs/2026-12-05-growing-city-design.md` (sections 1, 3 "Commerce", 5, 6 phase 3, 7; calls
2, 3, 4, 5). Owner decision 2026-12-06 in `docs/DECISIONS.md`: what the shop sells is bought with spare money.
Phases 1–2 outcome: `CIVILIZATION_MODEL.md`, `docs/ODD.md`, PEND-088 to PEND-125.

## Global Constraints

- The established village (`config/established-village.json`) must not change behaviour: `state_hash` stays
  `7077a6cb97cda5ca` (seed 1, 3 days, `--mode baseline`). No new `Resource`, `ActionType` or trait.
- New hot state goes into the modern state, the modern blob and `modern_hash` together. The commerce block is appended
  at the blob's end after session 90's economy block, read under `if (!r.done())`, hashed only when non-empty.
  Session 90 is told before the blob or `kSnapshotVersion` changes and agrees the order (they bump to 21 if needed).
- Conservation must hold in every run: `conservation_ok`, `modern_money_ok`, `modern_materials_ok`, and a new
  `modern_goods_ok`. Imports go through the ledger as outflow; food turned into bread or meals counts as consumed food.
- The world validates every decision: opening, buying and eating are refused with a reason when there is no money, no
  lot, no stock or no seller.
- Time scale: `life.days_per_year = 1`; one simulated day is one year of life.
- Tick cost: at 300 people, at most +25 % per person per simulated day against the phase 2 build (`ase bench-scale
  --out <file>`; never without `--out`, PEND-126).
- Every run uses `--mode baseline`. Build only in `build/people` (`scratchpad\build-people.ps1`).
- Shared files: `src/modern/modern.cpp` regions of session 90 (Buy/Sell branches when `d.target` is set, the Farmer
  case, `modern_daily` calls before `update_prices`, `modern_conversation`, `informal_observe` in `modern_observe`, the
  "economy" block of `modern_json`, the blob tail after `housing_days`, the end of `modern_hash`) are not edited.
  Commerce adds new `case`s and calls only. Re-read each region right before editing.
- Prices are set directly by commerce; session 90 later adds `regulated_price(const WorldState&, Good, int proposed)`
  (pass-through by default) and commerce will call it then. `enum class Good` lives in `src/modern/commerce.hpp`.
- Comments are minimal, only the timeless non-obvious why. Code and technical docs in English; UI text in pt-BR
  through `apps/common/texts_pt.hpp`. Front ends use only `include/ase/*` (ADR 0008).
- Every claim cites `runs/*/summary.json`, a benchmark JSON or a test. Negative results are reported as they are.
- Control switch: `modern.commerce` (bool, default true). When false, no commerce building can be opened; everything
  else is the same build.

## Starting values (tuned by measurement, never by wish)

| Kind | Cost (wood, stone, brick, labour) | Jobs | Serves / day | Recipe per shift | Archetype |
|---|---|---|---|---|---|
| `bakery` | 10, 6, 20, 40 | Baker × 2 | 60 | imports 20 food, buys 2 wood → 30 bread | `@bakery` |
| `restaurant` | 12, 6, 24, 48 | Cook × 2 | 40 | imports 10 food + 5 water, buys 1 wood → 10 meals | `@restaurant` |
| `shop` | 8, 4, 16, 30 | ShopAssistant × 1 | 40 | imports 6 clothes + 4 household goods at import price | `@shop` |

- Base wages: Baker 65, Cook 65, ShopAssistant 60 (`production_wage` formula: base × (1 + 0.5 × education)).
- Goods: `Good { Bread, Meal, Clothes, Household, Count }`. Bread eaten with `Eat`: −35 hunger, like food. A meal is
  eaten where it is bought: −60 hunger, −40 thirst. Clothes and household goods each restore a person's condition to
  100; condition wears 50 per day (clothes) and 34 per day (household goods).
- Import prices: clothes 60, household goods 90 (`modern.clothes_price`, `modern.household_price`).
- Shelf price = ceil(unit cost × (1 + margin)); margin = 0.10 + 0.30 × ambition, capped at `modern.markup_pct` / 100.
  Unit cost = (inputs of the last shift + one shift's wage at the owner's current workers) / units of that shift; for the
  shop, the import price plus one shift's wage spread over its units.
- Shelf target per good: two days of the people within `kServiceReach` = 25 tiles at one unit per person per day
  (bread, meals) or their wear rate (clothes, household goods); a shift makes only up to the target.

## Review Focus

1. An owner dies or moves away with goods on the shelf and cash in the till: the till follows `close_establishments_of`
   as today, the shelf goods are written off through the goods ledger, `modern_goods_ok` and `modern_money_ok` hold.
   Task 3 pins it.
2. A buyer whose payer cannot pay, or a shelf that empties between the decision and arrival: the Buy is refused with a
   reason at completion, nothing is charged, nothing loops. Task 4 pins it.
3. Two people decide to open the same kind on the same day: the world lets only the first through (the phase 1 herd
   rule, per kind) and the second gets a reason. Task 2 pins it.
4. A business whose till cannot pay one shift: no vacancy is offered (the PEND-097 rule through `free_slot`), the idle
   day counts as a losing day, and it closes after `kCloseAfterLosingDays`. Task 3 pins it.
5. A snapshot taken with a bakery holding bread on its shelf, a person carrying bread and worn clothes at 40: same hash
   after resume as an uninterrupted run. Task 1 pins it.

---

### Task 1: Table rows, trades, goods and the commerce state

**Files:**
- Modify: `src/core/types.hpp` (append `Bakery, Restaurant, Shop` after `Apartment`), `src/world/buildings.hpp/.cpp`
  (rows above, `family = Commerce`, `serves` filled, `needs_road = true`), `src/modern/vocab.hpp` (append `Baker, Cook,
  ShopAssistant` before `Count`, names `"baker"`, `"cook"`, `"shop_assistant"`), `src/modern/establishments.cpp`
  (`base_wage_of` for the three trades), `src/core/config.hpp/.cpp` (`modern.commerce` default true,
  `modern.clothes_price` 60, `modern.household_price` 90), `src/modern/modern.cpp` (blob append, hash, conservation,
  `modern_json` "commerce" block), `src/CMakeLists.txt`.
- Create: `src/modern/commerce.hpp/.cpp`.
- Test: `tests/simulation/test_commerce.cpp` (new, add to `tests/CMakeLists.txt`), `tests/unit/test_buildings.cpp`.

**Interfaces:**
- Produces:
  - `enum class Good : std::uint8_t { Bread, Meal, Clothes, Household, Count };`
    `inline constexpr std::uint8_t kGoodItemBase = 16; std::uint8_t good_item(Good); std::optional<Good> good_of_item(std::uint8_t);`
  - `struct Shelf { std::array<std::uint16_t, 4> stock{}; std::array<std::int32_t, 4> price{}; std::uint16_t served_today = 0, served_yesterday = 0; std::uint32_t sold = 0; };`
  - `struct PersonGoods { std::uint16_t bread = 0; std::uint8_t clothes = 100, household = 100; };`
  - `struct GoodsLedger { std::array<std::int64_t, 4> made{}, imported{}, sold{}, consumed{}, written_off{};  // sold: a counter, not in the balance };`
  - `struct CommerceState { std::vector<Shelf> shelves; /* parallel to establishments, grown on demand */ std::vector<PersonGoods> people; GoodsLedger ledger; std::uint32_t opened[3]{}, closed[3]{}; };` in `ModernSystem` as `commerce`.
  - `bool is_commerce_kind(BuildingKind)`, `bool is_commerce_job(Occupation)`, `Shelf& shelf_of(WorldState&, std::size_t establishment)`, `PersonGoods& goods_of(WorldState&, AgentId)`, `bool modern_goods_ok(const WorldState&)`.
- [ ] **Step 1: Failing tests:** `Buildings.CommerceRowsAreComplete` (three rows, Commerce family, jobs and serves as
  the table, `needs_road`); `Commerce.TradesHaveWages` (65, 65, 60); `Commerce.GoodsStoreIsEmptyOutsideModern`
  (established village: `commerce.people` empty, hash `7077a6cb97cda5ca`); `Commerce.SnapshotWithShelfAndWornClothesSameHash`
  (Review Focus 5: a hand-set shelf with 12 bread, a person with 3 bread and clothes 40; save, load, run 3 days both
  ways, same `state_hash`); `Commerce.GoodsLedgerBalances` (hand-made flows: 30 bread made, 12 sold, 5 eaten, 3 written off → 15 on the shelf + 7 carried; `modern_goods_ok` true, and false after one unit is removed by hand).
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement. `modern_goods_ok`: for each good, `made + imported == consumed + written_off + on shelves +
  carried` (bread is consumed when eaten, a meal when bought and eaten, clothes and household goods when bought). Ask session 90
  before the blob change; append after their block.
- [ ] **Step 4:** Run the full suite and the established hash. Expected: PASS and `7077a6cb97cda5ca`.

### Task 2: Opening a business

**Files:**
- Modify: `src/modern/commerce.*` (opening checks, spot, observation), `src/modern/establishments.*` (generalise the
  three hard-wired production arrays to all establishment kinds: `kProductionKinds`, `ProductionSpotCache`, the
  `can_open/open_bill/sites_started/open_count` arrays become indexed by an "enterprise kind" list of 6), `src/modern/modern.hpp`
  (`ModernView`: per good `service_distance` (−1 none), `service_load` (served_yesterday / serves, 0 when none)),
  `src/actions/actions.cpp` (Build validate/complete route commerce kinds like production), `src/cognition/utility_policy.cpp`,
  `src/cognition/observation.cpp` (affordance, hint, schema kinds).
- Test: `tests/simulation/test_commerce.cpp`.

**Interfaces:**
- Produces: `Validation commerce_open_check(const WorldState&, AgentId, BuildingKind)`;
  `std::optional<Vec2i> commerce_spot(const WorldState&, BuildingKind, Vec2i from)` (free lot beside a road nearest the
  person's district market, within `kLotReach` of it; ties smaller y, then x); `void observe_commerce(const WorldState&, AgentId, ModernView&)`.
- Rules:
  - Refused unless: modern active and `modern.commerce`; adult; money ≥ `opening_bill(kind)` + `living_reserve`; no
    unfinished own site and no live establishment (same as production); nobody else building that kind (herd rule);
    a spot; and the service is **missing or overloaded** where the person lives: no open seller of the kind's good within
    `kServiceReach` of the person's home, or the nearest one's `service_load ≥ 1.0`.
  - Score in the utility policy (Build): `(0.10 + 0.35·ambition + 0.20·extraversion + 0.30·unmet) / (1 + open_count)`,
    where `unmet` = 1 when missing, else `min(1, service_load − 1 + 0.5)`.
- [ ] **Step 1: Failing tests:** `Commerce.ABakeryIsOpenedWhereNoneIsWithinReach`; `Commerce.NoSecondBakeryBesideOneWithRoom`
  (load 0.5 → refused, reason names the service); `Commerce.AnOverloadedBakeryLetsASecondOpen` (load 1.2 → allowed);
  `Commerce.TwoOpenersSameDayOnlyFirst` (Review Focus 3); `Commerce.ControlOpensNothing` (`modern.commerce=false`);
  `Commerce.PolicyOffersTheBuild` (through `instinct_options`, not only `validate`).
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement; the site is built by the town Builder and funded like a production site
  (`begin_production_site`, `modern_on_built`).
- [ ] **Step 4:** Full suite, established hash.

### Task 3: Work, prices and closing

**Files:**
- Modify: `src/modern/commerce.*` (`commerce_shift`), `src/modern/establishments.cpp` (`free_slot`, `shift_input_cost`,
  `establishments_daily`, `close` write off shelves), `src/modern/modern.cpp` (Work complete calls `commerce_shift` for
  commerce jobs, next to the `production_shift` call).
- Test: `tests/simulation/test_commerce.cpp`.

**Interfaces:**
- Produces: `std::string commerce_shift(WorldState&, AgentId worker)`; `std::int32_t shelf_price(const WorldState&, std::size_t establishment, Good)`.
- Rules: a shift imports its inputs at `outside_cost` (food, water) or the import price (clothes, household goods) and
  buys wood with `buy_material`, all from the till (`day_costs`, ledger outflow); makes up to the shelf target; sets
  the price (formula above); pays the wage with `production_wage` from the till, or releases the worker unpaid as
  production does. `free_slot` offers a commerce vacancy only when the till covers that worker's wage plus the shift's
  input cost. A closing (`Closure::*`) writes the shelf off (`written_off`).
- [ ] **Step 1: Failing tests:** `Commerce.ABakerTurnsFoodAndWoodIntoBread` (20 food imported, 2 wood bought, 30 bread
  on the shelf, food counted consumed, `conservation_ok`); `Commerce.PriceIsCostPlusTheOwnersMargin` (ambition 0 →
  margin 0.10; ambition 1 → 0.40, capped by `markup_pct`); `Commerce.NoVacancyWhenTheTillCannotPayAShift` and
  `Commerce.ALosingBakeryClosesAfterTenDays` (Review Focus 4); `Commerce.OwnerDeathWritesOffTheShelf` (Review Focus 1:
  money to the heir or treasury, shelf written off, `modern_goods_ok`, `modern_money_ok`).
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Full suite, established hash, modern 10 d hash (record old → new).

### Task 4: Buying, eating and spending the surplus

**Files:**
- Modify: `src/modern/commerce.*` (buy validate/complete, wear), `src/modern/modern.cpp` (Buy with `good_of_item(d.item)`:
  new branch in validate, destination and complete, separate from the device purchase and from session 90's target
  branch; `modern_daily` calls `commerce_daily` for wear and `served` roll-over), `src/actions/actions.cpp` (Eat in
  modern: bread carried is eaten first, −35 hunger, `consumed[Bread]`), `src/cognition/observation.cpp/.hpp`,
  `src/cognition/utility_policy.cpp`, `src/modern/modern.hpp` (`ModernView`: per good `price`, `seller_distance`;
  person's `bread`, `clothes`, `household`, `spare_money` = money − living reserve).
- Test: `tests/simulation/test_commerce.cpp`.

**Interfaces:**
- Produces: `Validation commerce_buy_check(const WorldState&, AgentId buyer, Good)`; `void commerce_daily(WorldState&)`.
- Rules:
  - Destination: the nearest open establishment selling the good with stock; the payer is `payer_for` (family); money
    goes to the till (`day_revenue`); `served_today` +1 per buyer.
  - Bread: buys up to 3, carried. Meal: eaten at once (−60 hunger, −40 thirst). Clothes / household goods: condition
    back to 100.
  - Utility: bread when hungry and `price(Bread) ≤ food retail` (else buy food at the market as today); a meal when
    hungry and thirsty and `price(Meal) ≤ 1.7 × food retail + water retail`; clothes or household goods (owner decision):
    `score = propensity × min(1, spare_money / (4 × price)) × (1 − condition / 100)` with
    `propensity = 0.2 + 0.4·extraversion + 0.2·(1 − conscientiousness)`, never when `spare_money < price`. A purchase
    of clothes or household goods rewards satisfaction through the existing reward path.
- [ ] **Step 1: Failing tests:** `Commerce.BreadIsBoughtCarriedAndEaten`; `Commerce.AMealIsEatenWhereItIsBought`;
  `Commerce.SpareMoneyBuysClothesWhenWorn` and `Commerce.NoSpareMoneyNoClothes`; `Commerce.EmptyShelfOrBrokePayerIsRefused`
  (Review Focus 2: refused at completion, nothing charged); `Commerce.MoneyAndGoodsAreConservedOverTenDays` (a bakery,
  a restaurant and a shop open by hand, 10 days, all conservation checks true).
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Full suite, established hash, modern hashes.

### Task 5: Host feed and viewer

**Files:**
- Modify: `include/ase/world_view.hpp` (`EstablishmentInfo` gains `prices[4]`, `shelf[4]`, `served_yesterday`, `sales`
  (`day_revenue` of the last full day)), `src/modern/modern.cpp` (`modern_town`), `apps/viewer/scene3d.cpp` (`@bakery`
  with chimney and awning, `@restaurant` with tables outside, `@shop` with display window; `kCivic` pattern, walls behind
  people inside, floor, click-to-open cut, front to the road), `apps/viewer/diorama.cpp`, `apps/viewer/viewer.cpp`
  (tooltip: kind, owner, workers, price, "N atendidos ontem de M"), `apps/viewer/society.cpp` (Economia
  "Estabelecimentos" gains Preço and Atendidos; a "Comércio" line with open/closed per kind), `apps/common/texts_pt.hpp`
  (padaria, restaurante, loja; padeiro, cozinheiro, vendedor; pão, refeição, roupa, utilidades).
- Test: `tests/simulation/test_host.cpp` (`Host.TownInfoListsShopsWithPricesAndService`).
- [ ] **Step 1–2:** failing test, run.
- [ ] **Step 3:** Implement feed then viewer.
- [ ] **Step 4:** `ase_tests`, build `ase-viewer`.
- [ ] **Step 5: Visual check** at 1440×900, light and dark, isolated `ASE_VIEWER_PREFS`, PrintWindow without synthetic
  clicks, a run where all three kinds are open: the three buildings read apart at a glance and face the street; the
  Economia numbers are engine numbers in pt-BR.

### Task 6: Experiment, cost and documentation

**Files:**
- Create: `experiments/16g-commerce.json` (120 people, map 96, `modern_village`, baseline, 60 days, defaults otherwise,
  `modern.commerce` true) and `experiments/16h-commerce-control.json` (same, `modern.commerce` false).
- Modify: `src/modern/commerce.cpp` (`commerce_json` in `modern_json`: per kind opened, closed, days open of each
  closed business, opener traits (ambition, extraversion), sales; daily `gini` already sampled), `docs/ODD.md`,
  `CIVILIZATION_MODEL.md`, `CLAUDE.md` (Comandos: `-Filter '16[gh]*' -Days 60 -Mode baseline`), `PENDENCIAS.md`.
- [ ] **Step 1:** Write the question and the criterion in the ODD before running: *Does commerce change money
  concentration?* `gini_mean_10_59` (mean of the daily Gini of living adults' money over days 10–59) higher in 16g than
  16h in each of 5 seeds → "commerce concentrates money"; lower in each → "commerce spreads money"; otherwise "not
  established". Also reported, without a criterion: businesses opened per kind, survival (days open), openers' traits
  against all adults, top 10 % share.
- [ ] **Step 2:** Freeze `build/people` `ase.exe`; check `nvidia-smi` and `ollama ps`; run 5 seeds × 2 arms with
  `scripts\run_experiments.ps1 -Filter '16[gh]*' -Days 60 -Mode baseline -Exe <frozen>`; summarize mean ± sd, n = 5,
  into `docs/reports/data/growing-city-phase3/experiment-16g-16h.json`. All runs `conservation_ok`, `money_ok`,
  `goods_ok`.
- [ ] **Step 3:** `ase bench-scale --config config/default.json --sizes 10,300 --out <file>`, two interleaved pairs
  against the frozen phase 2 build; JSONs in `docs/reports/data/growing-city-phase3/`.
- [ ] **Step 4:** ODD (every rule of this plan as the engine does it, the result as it came out), `CIVILIZATION_MODEL.md`
  (Economy domain: commerce), PENDENCIAS (anything deferred), established hash, full suite.
