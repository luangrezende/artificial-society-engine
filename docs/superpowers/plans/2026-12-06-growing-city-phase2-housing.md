# Growing city, phase 2: housing — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the modern village, homes come in four sizes (small house, house, townhouse, apartment block). The sites
go on lots beside streets, and streets get longer when the lots run out. Families pay for their homes. Apartment flats
are rented from whoever built the block. Crowding is measured against a control without the new kinds.

**Architecture:**
- **Capacity:** it becomes a property of the home, from the building table, instead of one global `life.household_cap`.
  An apartment holds several households, one per flat. A person's home is `(building, flat)`.
- **Leases and lots:** leases and the street-lot logic live in a new modern-only module `src/modern/housing.*`.
- **Unchanged outside modern:** the established village keeps `household_cap`, flat 0 and today's placement, so its
  `state_hash` does not move.

**Tech Stack:** C++23, MSVC/Ninja, GoogleTest, the viewer (OpenGL 3.3 + Dear ImGui).

**Spec:** `docs/superpowers/specs/2026-12-05-growing-city-design.md` (sections 1, 3 "Homes", 4, 5, 6 phase 2, 7).
Phase 1 plan and outcome: `docs/superpowers/plans/2026-12-05-growing-city-phase1-materials.md`, PEND-088 to PEND-095.

## Global Constraints

- The established village (`config/established-village.json`) must not change behaviour. Every new rule is gated on
  `s.modern.active()`, and its `state_hash` stays `7077a6cb97cda5ca` (seed 1, 3 days, `--mode baseline`).
- New hot state goes into `Population`/`World`/modern state, the snapshot (bump `kSnapshotVersion`, today 18) and
  `state_hash()` together. Derived caches are never saved and are reset at the start of each step
  (`simulation.cpp` step start, as `spot_cache` is).
- Conservation must hold in every run: `conservation_ok`, `modern_money_ok`, `modern_materials_ok`. Rent, labour and
  bricks are transfers or ledger flows, never created or destroyed.
- The world validates every decision. A Build is refused, with a reason, when there is no money, no lot or no material.
- Time scale: `life.days_per_year = 1`, so one simulated day is one year of life. "60 days" means 60 years.
- Tick cost: at 300 people, at most +25 % per person per simulated day against the phase 1 build (`ase bench-scale`).
- Every run uses `--mode baseline`. Other modes load an LLM on a shared GPU, which is forbidden.
- Build only in `build/<own folder>`. Other Claude sessions edit `src/`: agree by message before editing their files.
- Comments are minimal, only the timeless non-obvious why. Code and technical docs are in English. UI text is in
  pt-BR through `apps/common/texts_pt.hpp`.
- Front ends use only `include/ase/*` (ADR 0008).
- Every claim cites `runs/*/summary.json`, a benchmark JSON or a test. Negative results are reported as they are.
- Starting values from the spec: `house_small` 3 residents, `house` 6, `townhouse` 8, `apartment` 24 on a lot beside a
  road, with brick.
- Control switch: `modern.housing` (bool, default true). When false, only `house` can be built and there are no
  apartments or leases. Street lots and street extension stay on in both arms, so the experiment isolates the kinds.

## Review Focus

1. A household bigger than any kind's capacity, or one that cannot afford any kind: it is refused with a reason, it
   never loops, and it never builds a home it cannot fill. Task 4 pins it.
2. A landlord dies or moves away while tenants live in the block. Leases continue, rent goes to the heir or to the
   treasury, and no money is lost. Task 5 pins it.
3. A tenant who cannot pay is evicted after `modern.evict_after_days`. The household becomes homeless (not deleted),
   then settles or leaves through the existing rules, and conservation holds. Task 5 pins it.
4. No free lot beside a street within reach, and the street end runs into water or the map edge. The house Build is
   refused, the extension stops at the obstacle, and the Builder does not spin on the same tile every shift. Task 3
   pins it.
5. A snapshot taken mid-run with an apartment site holding partly delivered brick, an active lease with unpaid days,
   and a person living in flat 3: same hash after resume as an uninterrupted run. Task 5 pins it.

---

### Task 1: Home capacity from the table and flats

**Files:**
- Modify:
  - `src/core/types.hpp`: `BuildingKind` appends `HouseSmall, Townhouse, Apartment` after `Brickworks`. Append, never
    reorder: the established hash folds `kind`.
  - `src/world/buildings.hpp/.cpp`: `BuildingRow` gains `std::uint8_t flats`; 1 for every row except `apartment`.
    New rows:
    - `{HouseSmall, "house_small", Housing, {7,3,22,0}, 3, {}, 0, kNoRecipe, false, "@house_small", flats 1}`
    - House stays `{12,6,36,0}`, residents 6, archetype `""` (kit model).
    - `{Townhouse, "townhouse", Housing, {18,10,54,0}, 8, …, "@townhouse", 1}`
    - `{Apartment, "apartment", Housing, {20,8,120,60}, 24, …, needs_road true, "@apartment", flats 6}`
  - `src/simulation/population.hpp/.cpp`: new hot field `std::vector<std::uint8_t> flat`, 0 for everyone outside an
    apartment.
  - `src/persistence/snapshot.*`: save, load and hash `flat`, and bump the version.
  - `src/actions/actions.hpp/.cpp`: `residents(s, home)` becomes `residents(s, home, flat = 0)`, counting
    `home == home && flat == flat`.
  - Replace the cap reads with `home_capacity(...)`: `demography.cpp` ~73 and ~127, `migration.cpp` ~23, `actions.cpp`
    ~1268, `observation.cpp` ~342/504, `utility_policy.cpp` ~31/238.
  - `move_household` and `PairUp` carry the flat with the home.
  - `apps/common/texts_pt.hpp`: pt-BR names "Casa pequena", "Sobrado", "Prédio de apartamentos".
- Test: `tests/unit/test_buildings.cpp`, `tests/simulation/test_housing.cpp` (new; add to `tests/CMakeLists.txt`)

**Interfaces:**
- Produces:
  - `int home_capacity(const WorldState& s, BuildingId home)`. In modern this is `row.residents / row.flats` of the
    building's kind; otherwise it is `cfg.life.household_cap`.
  - `int residents(const WorldState&, BuildingId home, std::uint8_t flat = 0)`.
  - `Population::flat`.
  - `BuildingRow::flats`.

- [ ] **Step 1: Failing tests:**
  - `Buildings.HousingRowsFollowTheSpec`: the residents are 3/6/8/24, the apartment has `flats == 6`, the apartment
    has `cost.brick > 0` and `needs_road`, and `brick_has_a_use()` is true. Flip
    `tests/simulation/test_materials.cpp` ~220 to true.
  - `Housing.CapacityComesFromTheHomeInTheModernVillage`: a modern world with a `house_small`, where
    `home_capacity == 3` and the conception gate says `HouseFull` at 3 residents.
  - `Housing.EstablishedVillageKeepsTheGlobalCap`: `home_capacity == life.household_cap` with modern off.
  - `Housing.TwoHouseholdsInOneBlockAreCountedPerFlat`: an apartment with flats 0 and 3 occupied gives
    `residents(s, b, 0)` and `residents(s, b, 3)` separately.
- [ ] **Step 2:** Run the four tests. Expected: FAIL.
- [ ] **Step 3:** Implement. The O(population) `residents()` stays as it is (it was linear already). The batch in
  `observation_batch` keys its count by `(home, flat)`.
- [ ] **Step 4:** Run `ase_tests` in full. Expected: PASS. Then check the established hash: `7077a6cb97cda5ca`.
- [ ] **Step 5:** Snapshot round-trip test `Housing.FlatSurvivesASnapshot`.

---

### Task 2: Brick on building sites

**Files:**
- Modify:
  - `src/modern/materials.hpp/.cpp`: a modern-only site brick store. Use
    `std::vector<std::pair<BuildingId, std::uint16_t>> site_brick` in the modern state, saved and hashed, so that
    `Building` stays the same POD.
  - `supply_site` buys `Material::Brick` through `buy_material` up to `cost.brick`.
  - `site_progresses` and the labour gate count brick like wood and stone.
  - On completion the store is cleared and `MaterialLedger.brick_used += cost.brick`.
  - `modern_brick_total` counts `site_brick`.
- Test: `tests/simulation/test_materials.cpp`

**Interfaces:**
- Consumes: `buy_material(...)`, `supply_site(s, site)`, `site_progresses(s, site)` from phase 1.
- Produces: `std::uint16_t site_brick_delivered(const WorldState&, BuildingId)`.

- [ ] **Step 1: Failing tests:**
  - `Materials.ABrickSiteNeedsItsBricksBeforeLabour`: an apartment site with no brick gets no labour past the
    material share.
  - `Materials.BricksBoughtForASiteAreUsedAtCompletion`: `brick_used == 60` after completion, and
    `modern_materials_ok` and `modern_money_ok` hold all along.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement. The import of brick resumes by itself, because `brick_has_a_use()` is now true.
- [ ] **Step 4:** Run the Materials, Establishments and full suites. Expected: PASS.
  `Establishments.*Brickworks*` may now open; update tests that asserted the refusal.

---

### Task 3: Lots beside streets and street extension

**Files:**
- Create: `src/modern/housing.hpp/.cpp`.
  - Move `free_grass`, `road_beside` and the roadside candidate scan out of `establishments.cpp`'s anonymous
    namespace into `housing.hpp` as `free_lot(s, p)` and `lot_beside_road(s, p)`.
  - Production keeps using them through the same cache.
- Modify:
  - `src/actions/actions.cpp`: a modern housing Build puts its site at `housing_lot(s, from)`, the nearest free tile
    beside a road within `kLotReach = 12`. With none, the world refuses with "no free lot beside a street within
    reach" and `++m.lot_refusals_today`. The established path is unchanged.
  - `src/modern/modern.cpp`, Builder shift: with no site to progress and `m.lot_refusals_recent > 0`, the Builder
    extends a street before it paves tracks.
    - It finds the paved tile with exactly one paved neighbour, nearest the town hall. That is a street end.
    - It paves the next grass tile straight ahead, paid by the treasury with imported stone, as paving is today.
    - It stops at water, buildings or the map edge, and tries the next street end.
  - `lot_refusals_recent` is a 5-day rolling sum, saved and hashed.
- Test: `tests/simulation/test_housing.cpp`

**Interfaces:**
- Produces:
  - `std::optional<Pos> housing_lot(const WorldState&, Pos from)`.
  - `bool extend_street(WorldState&)`: true if it paved a tile.
  - `ModernSystem::lot_refusals_recent`.

- [ ] **Step 1: Failing tests:**
  - `Housing.AHouseSiteGoesOnALotBesideAStreet`: the site is next to a road tile.
  - `Housing.NoLotMeansARefusalAndARecordedNeed`: the refusal text is as above, and `lot_refusals_recent == 1`.
  - `Housing.TheBuilderExtendsAStreetWhenLotsRanOut`: one new paved tile continues the street. The treasury pays,
    and conservation holds.
  - `Housing.AStreetEndAtTheWaterIsSkipped`: no paving on water, and the next end is used. When no end is usable,
    `extend_street` returns false and the Builder paves tracks as before (Review Focus 4).
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement. Nothing is serialized beyond `lot_refusals_recent` and its 5 daily slots.
- [ ] **Step 4:** Run the full suite and the established hash. Expected: PASS and `7077a6cb97cda5ca`.

---

### Task 4: Families build the home they can afford and pay for it

**Files:**
- Modify:
  - `src/modern/housing.cpp`:
    - `home_bill(s, kind)` = materials at current retail (wood, stone, brick) + `cost.labour × labour_price(s)`.
    - `labour_price` = the Builder's base wage divided by the labour one Builder shift adds (read from the shift
      code; state the number in the report).
  - `src/modern/modern.cpp`, Builder shift:
    - It now completes House-family sites too (drop `site->kind != House`).
    - For a private site, each labour unit moves `labour_price` from the owner to the treasury, because the town pays
      the Builder's wage.
    - A private housing site whose owner is gone is unpayable and stays unfinished, like production sites in phase 1.
  - `src/actions/actions.cpp`: the "who moves in" block (~1250-1274) moves to `assign_new_home(s, site)` in
    `housing.cpp`. It is called from `finish_site` for every House-family kind except Apartment.
  - `src/cognition/observation.cpp` and `ModernView`: add `home_bill[4]` and `can_build_home[4]` for the four housing
    kinds.
    - `can_build_home` requires money ≥ bill + the phase 1 living reserve, a free lot, and `modern.housing` (except for
      `house`).
  - `src/cognition/utility_policy.cpp`: when homeless or crowded, `lay_out` the chosen kind.
- Test: `tests/simulation/test_housing.cpp`

**Interfaces:**
- Consumes: `home_capacity`, `housing_lot`, the phase 1 living reserve, `site_purse`/`supply_site`.
- Produces:
  - `std::int64_t home_bill(const WorldState&, BuildingKind)`.
  - `BuildingKind choose_home_kind(const WorldState&, AgentId)`.
  - `void assign_new_home(WorldState&, Building& site)`.

The chosen kind:
1. Let `need` be the number of people who would move (the person, a partner and minor children) plus 1.
2. Among House, HouseSmall and Townhouse, keep the kinds that are buildable (`modern.housing` gates all but House) and
   affordable.
3. Pick the smallest kind whose capacity ≥ `need`.
4. If none fits, pick the largest affordable kind.
5. If none is affordable, there is no Build: `can_build_home` is all false.

- [ ] **Step 1: Failing tests:**
  - `Housing.AFamilyBuildsTheSmallestHomeThatFitsThem`: a couple with one child (need 4) and money for all kinds
    chooses `house`.
  - `Housing.APoorFamilyBuildsWhatItCanAfford`: only `house_small` is affordable, so they choose it.
  - `Housing.NobodyBuildsWhatTheyCannotPay`: the Build is refused and `can_build_home` is all false (Review Focus 1).
  - `Housing.TheOwnerPaysTheBuildersLabour`: the owner's money falls by `labour × labour_price`, the treasury rises
    by the same, and conservation holds.
  - `Housing.TheBuilderFinishesAHomeAndTheFamilyMovesIn`.
  - `Housing.ControlBuildsOnlyHouses`: with `modern.housing = false`, the choice is always `house`.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run the full suite and the established hash. Expected: PASS and `7077a6cb97cda5ca`.

---

### Task 5: Apartments and leases

**Files:**
- Modify:
  - `src/modern/housing.hpp/.cpp`: add the lease table.
    ```cpp
    struct Lease { BuildingId building; std::uint8_t flat; AgentId tenant; std::int64_t rent;
                   std::int32_t since_day; std::int32_t unpaid_days; bool live; };
    ```
    - It lives in the modern state, saved and hashed, with a snapshot bump.
    - `rent = ceil(home_bill(Apartment) at completion / (flats × modern.rent_payback_days))`, with
      `rent_payback_days` default 20. With `days_per_year = 1` that is 20 years.
  - `housing_daily(s)`:
    - Each live lease pays `rent` from the tenant's money to the landlord (the building owner), or to the treasury
      when the building has no owner.
    - When the tenant cannot pay, `++unpaid_days`. At `modern.evict_after_days` (default 3) the household loses the
      flat: home becomes `kNoBuilding`, the flat becomes 0 and the lease is closed.
  - `settle_households` (`src/simulation/demography.cpp`, gated on modern): when no empty house exists, a mover takes
    a free flat if they have money ≥ 3 × rent, and signs a lease.
  - Apartment decision: `observe_housing` adds a town-wide `home_seekers` count (homeless adults plus adults who would
    settle out of a crowded home).
    - The policy lays out an Apartment for an adult whose money is at least the bill plus the reserve, when
      `home_seekers ≥ 4`. The score is `0.3 + 0.4 × ambition`.
    - The world refuses while an unfinished apartment site exists anywhere (the phase 1 herd rule).
  - Landlord death or departure: `modern_on_death` already passes the building to the heir, and leases follow the
    building owner. Departure clears the owner, so rent goes to the treasury.
  - `src/core/config.hpp/.cpp`: `modern.housing`, `modern.rent_payback_days`, `modern.evict_after_days`.
- Test: `tests/simulation/test_housing.cpp`

**Interfaces:**
- Consumes: Tasks 1–4.
- Produces:
  - `const std::vector<Lease>& leases(const WorldState&)`.
  - `void housing_daily(WorldState&)`.
  - `int home_seekers(const WorldState&)`.

- [ ] **Step 1: Failing tests:**
  - `Housing.AnInvestorBuildsAnApartmentWhenPeopleNeedHomes`.
  - `Housing.AFamilyRentsAFlatAndPaysTheLandlord`: money moves daily, and conservation holds.
  - `Housing.ATenantWhoCannotPayIsEvictedButStaysInTown` (Review Focus 3).
  - `Housing.RentGoesToTheHeirWhenTheLandlordDies` and `RentGoesToTheTreasuryWhenTheLandlordLeaves`
    (Review Focus 2).
  - `Housing.SnapshotMidLeaseSameHash`: the save holds an apartment site with partial brick, a live lease with
    `unpaid_days > 0`, and a person in flat 3. Compare against an uninterrupted run (Review Focus 5).
  - `Housing.ControlHasNoApartments`.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement. Rent is a transfer between people, so it is not ledger inflow or outflow.
- [ ] **Step 4:** Run the full suite and the established hash. Expected: PASS and `7077a6cb97cda5ca`.

---

### Task 6: Host feed and viewer

**Files:**
- Modify:
  - `include/ase/world_view.hpp`:
    - `struct HomeInfo { std::int64_t building; std::string kind, owner; int capacity, residents, flats, flats_let; std::int64_t rent; }`
    - `std::vector<HomeInfo> homes` and `int home_seekers` in `TownInfo`.
  - `src/modern/modern.cpp` (`modern_town`): fill them.
  - `apps/viewer/scene3d.cpp`: three procedural archetypes in the `kCivic` pattern (walls behind people inside, a
    floor, the click-to-open cut):
    - `@house_small`: one storey, narrow, pitched roof;
    - `@townhouse`: two storeys, balcony;
    - `@apartment`: a 4-storey brick block with windows per flat and an entrance on the street side, facing the road
      (`facing_road`).
  - `apps/viewer/diorama.cpp`: box per kind, with the height growing with storeys.
  - `apps/viewer/viewer.cpp`: the tooltip shows the kind, owner, "N de M lugares", and for apartments the flats let
    and the rent.
  - `apps/viewer/society.cpp`: the Economia view gets a "Moradia" section: homes by kind, people per home, people
    above capacity, homeless, home seekers, flats let and the mean rent, all engine numbers.
  - `apps/viewer/panorama.cpp`: lists each new apartment block and each eviction.
- Test: `tests/simulation/test_host.cpp`

- [ ] **Step 1: Failing test:** `Host.TownInfoListsHomesWithCapacityAndRent`: an apartment with 2 flats let gives
  `flats_let == 2`, `rent > 0`, and `capacity == 24`.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement the feed, then the viewer.
- [ ] **Step 4:** Run `ase_tests`, then build `ase-viewer`.
- [ ] **Step 5: Visual check.** Capture with PrintWindow, without synthetic clicks, using an isolated
  `ASE_VIEWER_PREFS`, at 1440×900, in light and dark. Use a run that has every housing kind. Check that the sizes read
  at a glance, that the apartment faces the street, and that the Moradia section shows only engine numbers in pt-BR.

---

### Task 7: Experiment, cost and docs

**Files:**
- Create:
  - `experiments/16e-housing-kinds.json`: modern village, baseline, 60 days, `modern.housing: true`, defaults for
    arrivals and departures.
  - `experiments/16f-housing-control.json`: the same with `modern.housing: false`.
- Modify:
  - `src/modern/modern.cpp`, `modern_json`: a `housing` block with yearly samples (one per day). Each sample has
    homes by kind, total capacity, residents, people above their home's capacity, homeless, home seekers, flats let
    and mean rent. Add the means over days 10–59.
  - `docs/ODD.md`, `CIVILIZATION_MODEL.md`, `CLAUDE.md` (Comandos: `-Filter '16[ef]*'`), `PENDENCIAS.md`.

- [ ] **Step 1: State success before running.** The treatment beats the control when people above capacity plus
  homeless (mean over days 10–59) is lower in each of 5 seeds. Report mean ± sd with n = 5. Anything less is
  "not established", reported as it is.
- [ ] **Step 2: Run:**
  `powershell -Command "& scripts\run_experiments.ps1 -Seeds 1,2,3,4,5 -Filter '16[ef]*' -Days 60 -Exe <frozen copy>"`
  Expected: 10 runs, each with `conservation_ok` and `money_ok` true.
- [ ] **Step 3: Tick cost.** Run `ase bench-scale --config config\default.json --sizes 10,300` against the phase 1
  build. Interleave on/off pairs (`--set modern.housing=false`), as in PEND-091. Expected: at most +25 % at 300.
- [ ] **Step 4:** Check the established hash at seed 1, 3 days: `7077a6cb97cda5ca`.
- [ ] **Step 5:** Update the docs. The ODD result paragraph cites `runs/.../summary.json`. In PENDENCIAS, add what is
  left: the arrivals of families when homes and jobs are free (spec section 3) stay for a later phase unless the
  owner asks.
