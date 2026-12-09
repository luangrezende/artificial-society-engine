# Growing city, phase 1: building table and materials — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every building kind becomes one row of a table, and the modern village gains clay, brick, a sawmill, a
quarry and a brickworks. The market trades materials. Modern sites get their materials delivered and paid for. People
with savings open production when they see a material is expensive.

**Architecture:**
- **Engine-wide (no behaviour change outside `modern_village`):** the table lives in `src/world/buildings.*`, and
  `spec_of` becomes a lookup into it.
- **Modern-only state:** material stocks, prices, the material ledger and establishments live in the new files
  `src/modern/materials.*` and `src/modern/establishments.*`. They travel in the modern blob and in `modern_hash`, so
  the established village's state and hash do not move.
- **Hooks in `src/modern/modern.cpp`:** one line each, agreed with session 6a first.
- **No new `ActionType`:** opening a business is the existing `Build` action with a production kind, so the brain's
  input size does not change.

**Tech Stack:** C++23 (MSVC, CMake + Ninja), GoogleTest, nlohmann::json; viewer OpenGL 3.3 + Dear ImGui.

**Spec:** `docs/superpowers/specs/2026-12-05-growing-city-design.md` (approved 2026-12-05). This plan is phase 1 of 5.
Phases 2–5 (housing and arrivals, commerce, public services, theft and fire) each get their own plan once this one
lands, because each builds on the interfaces fixed here.

## Global Constraints

- **Gated on `modern_village`:** every new rule is gated on it. With `config/established-village.json` and a fixed
  seed, the `state_hash` after N days is identical before and after every task.
- **New hot state:** it goes into `ModernSystem`, the modern blob, `modern_hash()` and the snapshot together, and each
  layout change bumps `kSnapshotVersion` (`src/persistence/snapshot.hpp`, today 12).
- **Conservation holds:** `conservation_ok`, the money ledger and the new material ledger. Imports and exports go
  through the ledgers.
- **Front ends** use only `include/ase/host.hpp` and `world_view.hpp` (ADR 0008).
- **Several sessions share the tree:**
  - `src/modern/*` belongs to session 6a (PEND-080). Before the first edit there, message 6a and wait for release;
    re-read right before editing.
  - Build only in your own `build/<name>` folder (this session uses `build/people`), never in `msvc-release` or
    `build/modern`.
- **Tick cost:** at 300 people, a simulated day may get at most ~25 % slower per person than today's modern village
  (`ase bench-scale --config config/default.json --sizes 10,300`).
- **Comments:** only timeless "why" comments, no dates or history. Code and docs in English; screen text in pt-BR
  through `apps/common/texts_pt.hpp`.
- **The owner commits:** there is no commit step in any task.
- **Claims:** every claim cites a test, a `runs/*/summary.json` or a benchmark JSON.

## Review Focus

1. **The owner of an open establishment or unfinished site dies.** The establishment closes, and its cash follows the
   owner's savings to the heirs or the town. The site stays as a communal site. Nothing dangles on a dead `AgentId`.
   Pinned in Task 5.
2. **Nobody runs the market (no shopkeeper)** while producers have stock. Producers keep their stock up to a cap.
   Builders cannot buy, so the site waits. No crash, no money created. Pinned in Tasks 3 and 5.
3. **The sawmill's forest or the quarry's rock nearby runs out.** The shift yields 0 and says so. Losing days count,
   and the business closes. Pinned in Task 5.
4. **A snapshot taken mid-construction** (with an open establishment and material stock) restores to the same
   `state_hash`, and the run continues identically. Pinned in Tasks 2 and 5.
5. **Stock counters near the `uint16_t` limit** (market brick, establishment stock) clamp and never wrap. A sale
   that would overflow sells only what fits. Pinned in Task 3.

## Baseline before Task 1

- [ ] **Record the established-village and modern hashes from the current tree**

Run, from the session's own build:
```
build\people\apps\ase\ase.exe run --config config\established-village.json --seed 1 --days 3
build\people\apps\ase\ase.exe run --config config\default.json --seed 1 --days 3
```
Write both printed `state_hash` values into `.claude/session/checkpoint.md`. Through Task 8, every check of
"established hash unchanged" compares against the first value. The modern hash is expected to change from Task 3 on.

- [ ] **Record tick cost**

Run `ase bench-scale --config config\default.json --sizes 10,300 --out <scratchpad>\bench-before`. Keep the JSON for
Task 8.

---

### Task 1: The building table

**Files:**
- Create: `src/world/buildings.hpp`, `src/world/buildings.cpp`
- Modify:
  - `src/core/types.hpp:40`: `BuildingKind` gains `Sawmill, Quarry, Brickworks`, appended after `Church`.
  - `src/world/world.hpp:32-36`: `BuildingSpec` moves to `buildings.hpp` and gains `brick`.
  - `src/world/world.cpp`: `spec_of` and `to_string(BuildingKind)` read the table.
  - `src/actions/actions.cpp:353`: `parse_building_kind` reads the table.
  - `src/modern/vocab.hpp` (6a): `Occupation` gains `Sawyer, Quarrier, Brickmaker`, appended after `Student`, plus
    their `kOccupationNames`.
  - `apps/common/texts_pt.hpp`: pt-BR names for the 3 kinds (serraria, pedreira, olaria) and the 3 jobs (serrador,
    pedreiro, oleiro).
  - `src/CMakeLists.txt`, `tests/CMakeLists.txt`.
- Test: `tests/unit/test_buildings.cpp`

**Interfaces:**
- Produces:
  ```cpp
  enum class Material : std::uint8_t { Wood, Stone, Brick, Clay, Count };  // Wood/Stone are Resource stock; Brick/Clay modern-only
  inline constexpr std::size_t kMaterialCount = 4, kTradedMaterials = 3;   // clay never reaches the market
  enum class Family : std::uint8_t { Housing, Commerce, Production, Public, Civic, Infrastructure };
  struct BuildingSpec { std::uint16_t wood = 0, stone = 0, labour = 0, brick = 0; };
  struct JobSlots { Occupation occupation = Occupation::None; std::uint8_t count = 0; };
  struct Recipe {                       // per work session
      Resource gathers = Resource::Count; // tile resource harvested nearby (sawmill: Wood, quarry: Stone)
      Material in = Material::Count; std::uint8_t in_n = 0;   // consumed from the establishment's stock
      Material in2 = Material::Count; std::uint8_t in2_n = 0;
      Material out = Material::Count; std::uint8_t out_n = 0;
  };
  struct BuildingRow { BuildingKind kind; std::string_view name; Family family; BuildingSpec cost;
                       std::uint8_t residents; JobSlots jobs; std::uint16_t serves; Recipe recipe;
                       bool needs_road; std::string_view archetype; };
  std::span<const BuildingRow> building_table();
  const BuildingRow& row_of(BuildingKind k);
  BuildingSpec spec_of(BuildingKind k);   // = row_of(k).cost, signature unchanged
  ```
- Rows:
  - **Existing kinds** keep their exact `{wood, stone, labour}` from `world.cpp:306-318`, with `brick = 0`.
  - **Families:** house is Housing, with residents 6. Storehouse, well and plaza are Infrastructure. Market, town hall,
    clinic, school and church are Civic. The jobs are Market → Shopkeeper 1, Clinic → Doctor 1 and School → Teacher 1.
  - **Sawmill:** Production, cost `{10, 8, 90, 0}`, jobs Sawyer 2, recipe `gathers=Wood, out=Wood, out_n=8`,
    needs_road true, archetype `@sawmill`.
  - **Quarry:** Production, cost `{14, 0, 80, 0}`, jobs Quarrier 2, recipe `gathers=Stone, out=Stone, out_n=6`,
    needs_road true, archetype `@quarry`.
  - **Brickworks:** Production, cost `{16, 12, 110, 0}`, jobs Brickmaker 2, recipe
    `in=Clay 4, in2=Wood 1, out=Brick 20`, needs_road true, archetype `@brickworks`.

- [ ] **Step 1: Write the failing tests** in `tests/unit/test_buildings.cpp`:
  - `Buildings.EveryKindHasExactlyOneRow`: `building_table().size()` equals the number of kinds, and `row_of(k).kind == k`
    for each.
  - `Buildings.ExistingCostsDidNotChange`: `spec_of(House)` is `{12,6,36,0}`, `Storehouse` is `{24,12,96,0}`,
    `Well` is `{0,16,72,0}`, `Plaza` is `{}`, `Market` is `{30,20,120,0}`, `TownHall` is `{20,40,160,0}`, `Clinic` is
    `{20,30,140,0}`, `School` is `{30,30,140,0}` and `Church` is `{20,40,160,0}`.
  - `Buildings.ProductionRowsAreConsistent`: every Production row has `jobs.count > 0`, `recipe.out != Count`,
    `out_n > 0` and `needs_road`. No phase-1 row has `brick > 0`.
  - `Buildings.NamesRoundTrip`: `parse_building_kind(row.name) == row.kind` for every row, and `to_string(k) == row.name`.
- [ ] **Step 2:** Build `build/people` and run `ase_tests --gtest_filter=Buildings.*`. Expected: compile failure
  (missing header).
- [ ] **Step 3:** Implement the table. `spec_of`, `to_string` and `parse_building_kind` delegate to it. The table is a
  `constexpr std::array` in kind order. A `static_assert` checks that its size equals the last kind + 1.
- [ ] **Step 4:** Run `ase_tests --gtest_filter=Buildings.*`. Expected: PASS.
- [ ] **Step 5:** Run full `ctest` in `build/people`. Expected: all pass (the one real-model test is skipped). Run the
  established village for 3 days at seed 1. Expected: the hash equals the baseline.

---

### Task 2: Modern-only material state, ledger and snapshot

**Files:**
- Create: `src/modern/materials.hpp`, `src/modern/materials.cpp`
- Modify (6a, hooks only):
  - `src/modern/modern.hpp`: `Citizen` gains `std::array<std::uint16_t, 2> held{}` (brick, clay).
    `Market` gains `std::array<std::int32_t, kTradedMaterials> material_price{}, cost_basis{}` and
    `std::uint16_t brick_stock = 0`. `ModernSystem` gains `MaterialLedger materials`.
  - `src/modern/modern.cpp`: `modern_to_blob`, `modern_from_blob` and `modern_hash` call the material serializers.
  - `src/persistence/snapshot.hpp`: `kSnapshotVersion` becomes 13.
  - `src/simulation/simulation.cpp:666`: the conservation check also requires `modern_materials_ok(s)`.
- Test: `tests/simulation/test_materials.cpp` (new; add to `tests/CMakeLists.txt`)

**Interfaces:**
- Produces (in `materials.hpp`):
  ```cpp
  struct MaterialLedger {  // brick and clay only; wood and stone stay in the ResourceLedger
      std::int64_t clay_dug = 0, clay_used = 0, brick_made = 0, brick_imported = 0, brick_used = 0;
  };
  std::int64_t modern_brick_total(const WorldState& s);  // people + market + establishments + sites
  std::int64_t modern_clay_total(const WorldState& s);
  bool modern_materials_ok(const WorldState& s);         // totals == ledger; true when modern is off
  void materials_to_blob(BlobWriter& w, const ModernSystem& m);
  void materials_from_blob(BlobReader& r, ModernSystem& m);
  void materials_hash(Hasher& h, const ModernSystem& m);
  ```
  Use whatever writer, reader and hasher types `modern_to_blob` and `modern_hash` use today, and keep the same names
  at the call sites.

- [ ] **Step 1: Failing tests:**
  - `Materials.LedgerBalancesAtStart`: modern village at seed 42 gives `modern_materials_ok` true and both totals 0.
  - `Materials.SnapshotRoundTripKeepsMaterialState`: set `held`, `brick_stock`, `material_price` and the ledger to
    non-zero balanced values, save and load. Expected: equal fields and an equal `state_hash`.
  - `Materials.EstablishedVillageHasNoModernMaterials`: established config. Expected: `modern.active()` false and
    `modern_materials_ok` true.
- [ ] **Step 2:** Run the tests. Expected: compile failure.
- [ ] **Step 3:** Message session 6a with the exact hook lines for `modern.hpp`, `modern.cpp`, `snapshot.hpp` and
  `simulation.cpp`, and wait for release. Then implement.
- [ ] **Step 4:** Run `ase_tests --gtest_filter=Materials.*:Persistence.*:Modern.*`. Expected: PASS.
- [ ] **Step 5:** Run full `ctest`. Expected: the established hash equals the baseline. The modern hash may change
  here, since the new fields are now hashed; that is expected and noted in the checkpoint.

---

### Task 3: Materials at the market (prices, imports, sales)

**Files:**
- Modify:
  - `src/modern/materials.cpp`.
  - `src/core/config.hpp:160-184` and `src/core/config.cpp`: add the `ModernConfig` fields `wood_price = 8`,
    `stone_price = 10`, `brick_price = 3`, `material_import_pct = 140`, `material_markup_pct = 20` and
    `production = true`, parsed and written like `food_price`.
  - `src/modern/modern.cpp` (6a hooks): `update_prices` calls `update_material_prices`, and the Shopkeeper shift
    calls `restock_materials` after food and water.
- Test: `tests/simulation/test_materials.cpp`

**Interfaces:**
- Produces:
  ```cpp
  inline constexpr std::array<int, kTradedMaterials> kMaterialTarget = {60, 40, 200};  // wood, stone, brick
  int market_stock(const WorldState& s, Material m);              // wood/stone: market storage; brick: brick_stock
  int material_price(const WorldState& s, Material m);            // retail, per unit
  int material_import_cost(const WorldState& s, Material m);      // base * material_import_pct / 100
  void update_material_prices(WorldState& s);
  std::int64_t restock_materials(WorldState& s, AgentId shop);    // imports toward target with the shopkeeper's money; returns cost
  // Buyer pays retail to the shopkeeper and n units leave the market stock; the caller places them. Returns units bought.
  int buy_material(WorldState& s, Material m, int n, std::int64_t& payer_money);
  // Producer sells to the market at wholesale; shopkeeper pays. Returns units sold (clamped to stock room).
  int sell_material(WorldState& s, Material m, int n, std::int64_t& seller_money);
  ```
- Price rule:
  - `retail = max(scarcity, ceil(cost_basis * (100 + material_markup_pct) / 100))`.
  - `scarcity` is today's food formula with the material's base and target.
  - `cost_basis` is the stock-weighted average unit cost. It updates on every add as
    `(basis * stock + unit * n) / (stock + n)`, in integers, and is unchanged by sales.
  - Imports cost `material_import_cost`. Local producers are paid `wholesale(s, retail)`.
  - The result: with imports only the price sits near 1.4 × base × 1.2; with local stock it falls toward the scarcity
    price.
- Ledger:
  - Imported wood and stone go to `s.ledger.imported` and the money to `m.ledger.outflow` and `counters.imports`,
    as food does.
  - Imported brick goes to `materials.brick_imported`.
- Capacity: market stock never exceeds `2 * target` per material, and every `uint16_t` add clamps.

- [ ] **Step 1: Failing tests:**
  - `Materials.ImportOnlyPriceSitsAboveBase`: modern village with `production=false`, 10 days at seed 1. Expected:
    `material_price(Wood) >= 8 * 140 / 100`, `material_price(Stone) >= 14`, and money and material ledgers ok.
  - `Materials.LocalStockLowersPrice`:
    - Setup: put 2 × target wood in the market at the wholesale cost basis.
    - Expected: `material_price(Wood) < material_import_cost(Wood)`.
  - `Materials.NoShopkeeperNoTrade`: remove the shopkeeper's job. Expected: `sell_material` and `buy_material` return
    0, and money and stock are unchanged.
  - `Materials.StockClampsNearLimit`: set `brick_stock = 65530` and sell 20. Expected: sold ≤ 5, no wrap, ledger ok.
- [ ] **Step 2:** Run them. Expected: FAIL.
- [ ] **Step 3:** Implement. Send the 2 hook lines to 6a and wait for release.
- [ ] **Step 4:** Run `ase_tests --gtest_filter=Materials.*:Modern.*`. Expected: PASS. Full `ctest` passes. The
  established hash is unchanged.

---

### Task 4: Modern sites get their materials delivered and paid for

**Files:**
- Modify (6a hook): `src/modern/modern.cpp:981-983` and `:1072-1088` (Builder). The builder heads for the nearest
  incomplete site of any kind (not only houses). The session first calls `supply_site`, then works as today
  (`labour_allowed` already caps labour by delivered materials).
- Modify: `src/modern/materials.cpp`.
- Test: `tests/simulation/test_materials.cpp`

**Interfaces:**
- Produces:
  ```cpp
  // Buys what the site still needs (wood, stone; brick from phase 2) from the market and builds it in.
  // Payer: the site's owner, else the town treasury. Returns units delivered.
  int supply_site(WorldState& s, Building& site);
  ```
- Delivery:
  - Market storage goes to `site.delivered` and `s.ledger.transformed[r] += n`, exactly as `actions.cpp:1197-1202`
    does for carried material.
  - The payer pays retail to the shopkeeper (same path as a food sale, `modern.cpp:1134-1144`). A payer who cannot
    afford one unit pays nothing.

- [ ] **Step 1: Failing tests:**
  - `Materials.BuilderSuppliesAndFinishesAPaidSite`:
    - Setup: a sawmill site owned by an adult with 5000, market stocked to target.
    - Run until done, at most 20 days.
    - Expected: `site.complete`, owner money reduced by exactly the material bill, `conservation_ok`.
  - `Materials.UnpaidSiteWaits`:
    - Setup: the same site with an owner holding 0.
    - Run 5 days.
    - Expected: `delivered` all 0, labour 0, site incomplete.
  - `Materials.CommunalSitePaidByTreasury`: a site with no owner. Expected: the treasury falls by the bill.
- [ ] **Step 2:** Run them. Expected: FAIL.
- [ ] **Step 3:** Implement, after 6a releases the Builder lines.
- [ ] **Step 4:** Run the tests. Expected: PASS. Full `ctest` passes; the established hash is unchanged.

---

### Task 5: Establishments: open, hire, produce, pay, close

**Files:**
- Create: `src/modern/establishments.hpp`, `src/modern/establishments.cpp`
- Modify (6a hooks):
  - `src/modern/modern.hpp`: `Citizen` gains `BuildingId workplace = kNoBuilding`, and `ModernSystem` gains
    `std::vector<Establishment> establishments`.
  - `src/modern/modern.cpp`:
    - `vacancy_for` asks `free_slot` before Remote and Farmer.
    - The Work shift calls `production_shift` for the 3 new jobs.
    - `modern_daily` calls `establishments_daily`.
    - `modern_on_death` calls `close_establishments_of`.
    - `modern_money_total` adds establishment cash.
    - Blob and hash include the new fields.
  - `src/actions/actions.cpp` (Build completion, after `site->complete = true`): call `modern_on_built(s, site->id)`
    when modern is active.
  - `src/persistence/snapshot.hpp`: `kSnapshotVersion` becomes 14.
- Test: `tests/simulation/test_establishments.cpp` (new)

**Interfaces:**
- Produces:
  ```cpp
  struct Establishment {
      BuildingId building = kNoBuilding; AgentId owner = kNoAgent;
      std::int64_t cash = 0, day_revenue = 0, day_costs = 0;
      std::int32_t opened_day = 0, closed_day = -1; std::uint8_t losing_days = 0;
      std::array<std::uint16_t, kMaterialCount> stock{};
      bool open() const { return closed_day < 0; }
  };
  inline constexpr std::int64_t kStartCash = 1500;      // moved from the owner when the building completes
  inline constexpr std::uint8_t kCloseAfterLosingDays = 10;
  inline constexpr int kGatherReach = 4, kClayReach = 4;
  std::int64_t base_wage_of(Occupation o);              // Sawyer 70, Quarrier 70, Brickmaker 75
  void modern_on_built(WorldState& s, BuildingId id);   // production kind → opens an establishment
  Establishment* establishment_at(WorldState& s, BuildingId id);
  std::optional<std::pair<Occupation, BuildingId>> free_slot(const WorldState& s, AgentId a);  // nearest open slot
  std::string production_shift(WorldState& s, AgentId worker);  // returns the outcome text
  void establishments_daily(WorldState& s);
  void close_establishments_of(WorldState& s, AgentId owner);   // on death: cash joins the owner's estate first
  ```
- A shift:
  - **Gathering:** for `recipe.gathers`, harvest up to `out_n` from tiles with that resource within `kGatherReach`
    of the building (the tile `amount` falls, as `Gather` does).
  - **Brickworks:** digs `in_n` clay when a grass tile beside water lies within `kClayReach` (`clay_dug`). It then
    uses the clay and 1 wood from its stock, or buys the wood, and adds `out_n` brick (`clay_used`, `brick_made`).
  - **Then it sells** to the market with `sell_material` and pays the wage from `cash`: `base_wage_of × skill pay`,
    taxed as today's wages.
  - **When the cash cannot cover a shift:** the shift is unpaid (`counters.shifts_unpaid`), and the worker's `job`
    and `workplace` reset, with a `JobChanged` event "left: unpaid".
- Daily: a day with `day_revenue < day_costs` increments `losing_days`, and any other day resets it. At
  `kCloseAfterLosingDays`, or when cash is below one day's wages with no stock to sell, the establishment closes:
  - workers are released;
  - cash goes to the owner;
  - the building stays and is still owned;
  - an event `EstablishmentClosed` is emitted.
- **Events:** add `EstablishmentOpened` and `EstablishmentClosed` to `EventKind`, with pt-BR text in `texts_pt.hpp`.

- [ ] **Step 1: Failing tests:**
  - `Establishments.OpensWhenSawmillCompletes`: complete a sawmill site owned by A with 5000. Expected: one open
    establishment, cash 1500, A has 3500, money ledger ok.
  - `Establishments.UnemployedTakesProductionSlot`: an unemployed adult at work hours with a free sawmill slot.
    Expected: after Work, job Sawyer and workplace the sawmill.
  - `Establishments.SawmillShiftHarvestsAndSells`: forest within 4 tiles. Expected:
    - one shift lowers the forest amount by the wood produced;
    - the market's wood rises by the amount sold;
    - the worker is paid and cash moves by `revenue − wage`;
    - the resource and money ledgers are ok.
  - `Establishments.BrickworksMakesBrickFromClayAndWood`: grass beside water within 4. Expected: one shift gives
    `brick_made == 20`, `clay_dug == clay_used == 4`, and `modern_materials_ok`.
  - `Establishments.NoForestLeftYieldsNothingAndCloses`: clear every forest within reach. Expected: after
    `kCloseAfterLosingDays` days with workers on shift, the establishment is closed and its workers are unemployed.
  - `Establishments.UnpaidWorkerLeaves`: cash 0 and no stock. Expected: after one shift, the worker's `job` is
    `None`.
  - `Establishments.OwnerDeathClosesAndCashGoesToHeirs`: owner with a partner dies. Expected: establishment closed,
    the partner gets the cash plus savings, the building's owner is `kNoAgent`, money ledger ok.
  - `Establishments.NoShopkeeperStockStaysWithProducer`: stock grows up to `2 × out_n × jobs`, then the shift says
    "storage full".
  - `Establishments.SnapshotMidRunSameHash`: 3 days with an open sawmill, snapshot, restore, 2 more days. Expected:
    equal `state_hash` against an uninterrupted run.
- [ ] **Step 2:** Run them. Expected: FAIL.
- [ ] **Step 3:** Implement, after 6a releases the hooks.
- [ ] **Step 4:** Run `ase_tests --gtest_filter=Establishments.*:Materials.*:Modern.*:Persistence.*`. Expected: PASS.
  Full `ctest` passes; the established hash is unchanged.

---

### Task 6: People decide to open production

**Files:**
- Modify:
  - `src/modern/modern.hpp` (6a): `ModernView` gains `std::array<int, kTradedMaterials> material_price{}, material_base{}`
    and `std::array<bool, 3> can_open{}` (sawmill, quarry, brickworks: money and site both possible).
  - `src/modern/establishments.cpp`: `modern_open_check` and the observation fill, called from `modern_observe`.
  - `src/actions/actions.cpp:591-614` (Build validation): when modern is active and the kind's family is Production,
    return `modern_open_check(s, a, d.build_kind)`. This replaces "needs wood or stone to start". On start, the site's
    owner is `a`, and the spot comes from `production_spot`.
  - `src/cognition/utility_policy.cpp:215-241`: inside the Build case, when `o.modern.on`, call `lay_out(kind, score)`
    for each `can_open` kind whose price exceeds base by 15 %. Score:
    `0.15 + 0.35 * ambition + 0.2 * openness + 0.3 * (price / base − 1.15)`.
  - `src/cognition/observation.cpp:443-450, 676-683`: in modern, the Build hint and the JSON `kind` enum include the
    kinds in `can_open`, with their cost and the observed price.
- Test: `tests/simulation/test_establishments.cpp`, `tests/unit/test_observation.cpp`

**Interfaces:**
- Produces:
  ```cpp
  // Estimated bill = materials at current retail + kStartCash; money must cover it.
  std::int64_t opening_bill(const WorldState& s, BuildingKind k);
  // Free tile beside a road, with the recipe's source within reach; nearest to `from`.
  std::optional<Vec2i> production_spot(const WorldState& s, BuildingKind k, Vec2i from);
  Validation modern_open_check(const WorldState& s, AgentId a, BuildingKind k);  // adult, money, spot, one project per owner
  ```

- [ ] **Step 1: Failing tests:**
  - `Establishments.WorldRefusesOpeningWithoutMoney`: an adult with 100 asks to Build a sawmill. Expected: refused, and
    the reason mentions the bill.
  - `Establishments.WorldRefusesSawmillWithoutForest`: no forest within reach of any road tile. Expected: refused,
    "no forest near a street".
  - `Establishments.OneProjectPerOwner`: an owner with an unfinished site asks for another. Expected: refused.
  - `Establishments.PolicyOpensSawmillWhenWoodIsDear`:
    - Setup: wood price 1.4 × base, the agent has 20000 and ambition 0.9.
    - Expected: the utility options include Build sawmill with score > 0.5.
    - With the price at base: expected no such option.
  - `Observation.ModernBuildSchemaListsOpenableKinds`: modern and `can_open` sawmill. Expected: the schema `kind` enum
    contains `"sawmill"`. In the established village it is unchanged (`house, storehouse, well`).
- [ ] **Step 2:** Run them. Expected: FAIL.
- [ ] **Step 3:** Implement. The `actions.cpp`, `utility_policy.cpp` and `observation.cpp` lines are not 6a's: re-read
  right before editing and touch only these blocks.
- [ ] **Step 4:** Run the tests. Expected: PASS. Full `ctest` passes; the established hash is unchanged.

---

### Task 7: Host feed and viewer

**Files:**
- Modify:
  - `include/ase/world_view.hpp`: add
    `struct EstablishmentInfo { std::int64_t building; std::string kind, owner; std::int64_t cash; int workers, stock; bool open; }`,
    plus `std::vector<EstablishmentInfo> establishments` and
    `std::array<int, 3> material_price, material_import` in `TownInfo`.
  - `src/host/host.cpp`: fill them.
  - `apps/viewer/scene3d.cpp`: three archetypes in the `kCivic` table pattern, each with walls behind the people
    inside, a floor and the click-to-open cut:
    - `@sawmill`: open-sided shed, log pile, saw table;
    - `@quarry`: low office, stone blocks, crane arm;
    - `@brickworks`: kiln with a chimney, brick stacks.
  - `apps/viewer/diorama.cpp`: box colours.
  - `apps/viewer/viewer.cpp`: the tile tooltip shows owner, workers and stock for an establishment. The Economia view
    gets two sections:
    - "Materiais": price against import cost for wood, stone and brick;
    - "Estabelecimentos": kind, owner, workers, cash, open or closed.
    The Panorama lists each opening and closing from the `EstablishmentOpened` and `EstablishmentClosed` events.
- Test: `tests/simulation/test_host.cpp`

- [ ] **Step 1: Failing test:** `Host.TownInfoListsEstablishmentsAndMaterialPrices`. Modern village with one open
  sawmill. Expected: `establishments.size() == 1`, kind `"sawmill"`, owner name non-empty, and
  `material_price[0] > 0`.
- [ ] **Step 2:** Run it. Expected: FAIL.
- [ ] **Step 3:** Implement the feed, then the viewer.
- [ ] **Step 4:** Run `ctest`. Expected: PASS. Build `ase-viewer`.
- [ ] **Step 5: Visual check:** capture the real viewer (PrintWindow, no synthetic clicks) with an isolated
  `ASE_VIEWER_PREFS`, at 1440×900, in light and dark, on a run that has one of each production building. Check:
  - each model reads at a glance;
  - a click opens it;
  - the Economia view shows only engine numbers in pt-BR form.

---

### Task 8: Experiment, cost and docs

**Files:**
- Create:
  - `experiments/16c-materials-local.json`: modern village, baseline cognition, 60 days, `modern.production: true`;
  - `experiments/16d-materials-control.json`: the same with `modern.production: false`.
- Modify:
  - `src/modern/modern.cpp` (6a hook): `modern_json` writes `materials` with the mean retail price per material over
    days 10–60, the import cost, establishments opened and closed, brick made, and the share of wood and stone sold by
    local producers.
  - `docs/ODD.md`: materials, prices, establishments, opening rule.
  - `CIVILIZATION_MODEL.md`: the economy domain gains production and materials.
  - `CLAUDE.md` (Comandos): `-Filter '16[cd]*'`.
  - `PENDENCIAS.md`: anything left over.

- [ ] **Step 1: State success before running.** Treatment beats control when the mean wood or stone price is below
  the control's mean in each of 5 seeds, and the treatment's mean is below `material_import_cost`. Report
  mean ± sd with n = 5. Anything less is "not established", and that is reported as is.
- [ ] **Step 2: Run:**
  `powershell -Command "& scripts\run_experiments.ps1 -Seeds 1,2,3,4,5 -Filter '16[cd]*' -Days 60 -Exe build\people\apps\ase\ase.exe"`
  Expected: 10 runs, each `summary.json` with `conservation_ok` true and `money_ok` true.
- [ ] **Step 3: Tick cost:** `ase bench-scale --config config\default.json --sizes 10,300 --out <scratchpad>\bench-after`.
  Compare `agent_us` with the baseline. Expected: at most +25 % at 300. If it is above that, profile
  `subsystem_ms` and fix it before closing.
- [ ] **Step 4:** Check the established village at seed 1 for 3 days. Expected: the hash equals the baseline.
- [ ] **Step 5:** Update ODD, CIVILIZATION_MODEL, CLAUDE.md and PENDENCIAS. The result paragraph in ODD cites
  `runs/.../summary.json`.
