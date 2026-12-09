# A village that grows into a town: buildings, establishments and the materials behind them

Status: draft for the owner's approval · 2026-12-05 · scenario `modern_village`

## Intent

The owner wants the 21st-century village to stop being a fixed stage of 10 people and 5 houses. As the society grows
it should need, and get, better homes, shops, production and public services, and every new building should cost
real resources that come from somewhere. He chose:

- **A town that grows** (over "visual only" or "resources only first"): inhabitants and the town hall decide to
  build when a home is crowded or a service is missing; materials have an origin; the 3D map shows every new
  building.
- **Inhabitants and the town hall decide**: a family builds or commissions its home with its own money; public works
  are paid from the treasury by the mayor's decision or a voted law. Nothing is scripted.
- **All four families of buildings**: housing, commerce, production, public services.
- **Scale: a few hundred people** (10 → ~300), a small town with streets and a centre where every building and
  person can still be followed.
- **Approach: a building table in the engine** (over a JSON catalogue or zoning, see Approaches).
- **Growth by births and arrivals**: families from outside come when the village has free jobs and free homes,
  as they observe them; nobody arrives on a schedule.
- **Theft and fire are modelled in this work**, so a police station and a fire station do something.
- **Public works are voted**: the mayor proposes, everyone votes, like tax and benefit today.
- **Materials first**: the phases start with the table and materials.

Success, in the owner's terms: start the default world, let it run, and watch the village become a small town whose
houses, shops, workshops and services appeared because people needed them, each one traceable to who decided it,
who paid, which materials and where they came from.

## Goals

1. Every building kind is one row in a table: materials and labour to build, jobs, how many people it houses or
   serves, what it produces and from what, which 3D archetype draws it.
2. Construction in the modern village spends materials that exist in the world (produced in the village or bought
   from outside at a price), never free.
3. People and the town hall start buildings from what they observe (crowding, a missing or overloaded service, a
   material shortage, money to spend), through the existing `Build` action and site/labour mechanics.
4. New jobs come with new buildings; who works there, what they earn and what the building sells use the existing
   economy (wages, taxes, market prices, ledger).
5. Growth stays within a few hundred people at the current tick budget; the 3D map and viewer panels show it.
6. Each phase is measured with seeds and a control, as every experiment in this project.

## Non-goals

- Zoning, a city planner, or any rule of the form "at N people a district appears".
- Traffic simulation, land prices, mortgages, rent markets, firms with shares.
- Crime beyond theft, and disasters beyond a building fire (floods, epidemics, storms).
- More than a few hundred people for this work; the million-agent path stays for the established village.

## Anti-goals (would be a failure even if it runs)

- Buildings that appear on schedule or because a counter crossed a line nobody observed.
- A building on screen that does nothing in the engine (a police station with no crime to answer is decoration).
- Materials that materialise: conservation must hold (`conservation_ok`), imports and exports go through the ledger.
- Numbers on screen the engine did not produce.
- Breaking reproducibility: same config and seed must give the same `state_hash`.

## Constraints

- Project rules: emergence not script; the world validates every decision; new hot state goes into `Population`
  or `World`, the snapshot (bump `kSnapshotVersion`) and `state_hash()` together; features that cost per agent are
  off outside the scenario that uses them; every claim cites a run, a benchmark or a test; ODD and
  `CIVILIZATION_MODEL.md` follow each rule change; owner decisions go into `docs/DECISIONS.md`.
- Front ends use only `include/ase/host.hpp` and `world_view.hpp` (ADR 0008).
- Several sessions edit the tree: `src/modern/*` is currently owned by session 6a (PEND-080); work there is agreed
  by message before editing, and each session builds in its own `build/<name>`.
- The established village (`config/established-village.json`) and its experiments must not change behaviour:
  every new rule is gated on `modern_village`, with its `state_hash` unchanged (checked by the existing determinism
  tests).
- Tick cost: at 300 people a simulated day must not get more than ~25 % slower than today's 10-person modern village
  per person (measured with `ase bench-scale` on the modern config before and after each phase).

## Approaches considered

| Approach | Trade-off | Verdict |
|---|---|---|
| **Building table in the engine** | One `constexpr` table extends `BuildingKind` and `spec_of`; fits the enum, snapshot, `state_hash`, tests and determinism already in place; a new kind is a row, its rules and a 3D archetype. Needs a recompile to add a kind. | **Chosen by the owner** |
| Catalogue in a JSON file | New kinds without recompiling, but needs schema validation, file versioning and care so a changed file never silently changes a saved world or its hash. Little gain at a few hundred people. | Rejected |
| Zoned lots that level up | Fast, good-looking growth, but the zone plans the town instead of the people, against "emergence, not script". | Rejected |

## Design

### 1. The building table

`BuildingKind` gains the new kinds and `spec_of` becomes a lookup into one table (`src/world/buildings.hpp`), each
row:

| Field | Meaning |
|---|---|
| `kind`, `name` | enum value, engine name (`"bakery"`), pt-BR names in `apps/common/texts_pt.hpp` |
| `family` | Housing, Commerce, Production, Public, Civic (existing market, town hall…), Infrastructure (well, plaza, storehouse) |
| `cost` | wood, stone, brick, labour (agent-ticks) |
| `residents` | people it houses (housing only) |
| `jobs` | `{occupation, count}` it employs |
| `serves` | people served per day (commerce, public) |
| `recipe` | inputs → outputs per work session (production, bakery) |
| `needs_road` | must be built on a tile beside a road |
| `archetype` | 3D model id in the viewer |

First rows (numbers are starting values, tuned by measurement, never by wish):

| Family | Kinds |
|---|---|
| Housing | `house_small` (3 residents), `house` (existing, 6), `townhouse` / sobrado (8), `apartment` (24, on a lot beside a road, brick) |
| Commerce | `bakery` (bread from food + fuel), `restaurant` (meals), `shop` (sells clothes and household goods bought from outside) |
| Production | `sawmill` (wood from forest tiles nearby), `quarry` (stone from rock tiles), `brickworks` (brick from clay + wood) |
| Public | `hospital` (extends what the clinic does, more people served), `daycare` (lets parents of small children work full shifts) |
| Existing | market, town hall, clinic, school, church, storehouse, well, plaza keep their rows |

### 2. Materials and where they come from

- New resources **clay** (dug on grass tiles beside water) and **brick** (made at a brickworks from clay and wood).
  `kResourceCount` grows by two; the ledger, inventory, snapshot and `state_hash` follow.
- Wood and stone keep coming from forest and rock tiles (gathering already exists); a sawmill or quarry turns a
  worker's session into more of it than gathering by hand.
- The market sells materials too. Its stock comes from local producers who sell to it, or from outside at a higher
  price (imports are already in the ledger). That is how the first buildings get material before any production
  exists, and why local production pays.
- A building site in the modern village no longer receives labour without its materials: the builder (or the owner)
  buys and delivers them as `delivered`, as sites already require in the established village.

### 3. Who decides to build, and what

All decisions go through the existing `Build` action, observation and instincts (and the LLM prompt in hybrid
mode); the world validates them.

- **Homes.** A household that is crowded (`household ≥ household_cap − 2` with grown children, already observed) or a
  young couple without its own home decides to build. They choose the kind they can afford (small, house, townhouse)
  and pay materials and the builder's labour from family money. Where there is no free lot within reach of the
  streets, an **apartment** becomes the option, and whoever builds it (a person with savings) rents flats to others,
  paid through the economy.
- **Commerce.** A person with savings and the right temperament (ambition, openness; the trait weights are the
  builder's call) opens a business when the observed service is missing or overloaded: queue or distance at the
  market, no prepared food within reach. They own it, hire, set prices from cost, and can close if it loses money.
- **Production.** Opened the same way when the material is scarce or expensive at the market (price above its base
  by a margin, observed).
- **Public works.** The mayor proposes a public work (a new law kind `public_work`, voted like the other laws),
  paid from the treasury, built by builders the town pays. What triggers
  the proposal: an observed overload of a public service (patients waiting at the clinic, children without school
  places, parents who cannot work for lack of daycare).

- **Arrivals.** Each day the village is seen from outside through what it offers: open job slots and free homes
  (or flats to rent). When both exist, a family from outside may come, with a probability that grows with what is
  free and falls with the price of food and rent; the draw uses the world's seeded RNG. Newcomers bring the money
  and goods they own (counted as inflow in the ledger, so conservation holds), get genomes and personalities drawn
  like founders, and take a job and a home through the same actions as everyone. With nothing free nobody comes.

The engine publishes the observations these decisions need (load per service, lots free beside roads, material
prices); no threshold is hidden in the viewer.

### 4. Land, streets and lots

- New buildings go on a free tile beside a road (the existing `world.street_plots` rule, turned on for the modern
  village), front turned to the street (`facing_road`, already in the 3D map).
- When the lots beside the streets run out, people extend streets with `BuildRoad` from the street's end (paving
  rules already exist), which opens new lots. No street is drawn by a plan.

### 5. The 3D map and viewer

- Each archetype gets a procedural model in `scene3d.cpp` like the service buildings: a body (walls the people
  inside stand behind), a roof or flat top, signs and props that tell the kind apart, a floor and the click-to-open
  cut. House sizes read at a glance (one storey, two storeys, a 3–4 storey block for apartments).
- The tile tooltip names the building, its owner, workers and how full it is; the Economia and Instituições views
  list establishments, their owners, sales and jobs; the Panorama records each opening and closing.

### 6. Phases (each one closes with engine, tests, ODD, CIVILIZATION_MODEL, 3D, viewer and a seeded experiment)

1. **Table and materials**: the building table replaces `spec_of`; clay, brick, sawmill, quarry, brickworks; the
   market trades materials; modern sites need delivered materials. Experiment: same 10 people, does local production
   appear and lower material prices against a control without production buildings?
2. **Housing**: house sizes, apartments, street lots, street extension. Experiment: 60 simulated days with births;
   crowding over time with and without new housing kinds.
3. **Commerce**: bakery, restaurant, shop; owners, hiring, prices, closing. Experiment: who opens what, survival of
   businesses, effect on money concentration (already in the Panorama).
4. **Public services**: hospital, daycare, voted public works. Experiment: treasury spending and service load with
   and without the public-work rule.
5. **Theft and fire**: theft is an action a person can choose when needy and low on conscientiousness (trait weights
   the builder's call), refused by the world without opportunity; victims and witnesses remember it, trust falls,
   a police officer on duty nearby can stop or catch it, and the caught pay back. Fire starts with a small seeded
   chance per building and day, higher for wood and for buildings with an open hearth (bakery, restaurant), spreads
   to neighbours, and a fire station's crew puts it out by reaching it; a burnt building is lost with its goods
   (written off in the ledger). Police station and fire station are public buildings, proposed and voted like the
   rest when theft or fire is observed. Experiment: theft and fire losses with and without the stations.

### 7. Tests

Per phase, in `tests/simulation/`: the table is complete and consistent; a site never completes without its
materials; conservation holds with production, trade and imports; same seed → same `state_hash`; the established
village's hash is unchanged; each new decision is refused by the world when invalid (no money, no lot, no material);
snapshot round-trip with the new state.

## Owner decisions (2026-12-05)

1. **Growth**: births and arrivals (over births only, or a larger starting village).
2. **Police and fire station**: theft and fire are modelled in this work (phase 5), over leaving both out.
3. **Public works**: voted as a new law kind, over the mayor alone.
4. **Phase order**: materials first, over housing first.

## Calls made for the builder (designer's calls, the owner can overturn)

1. **Materials live outside `Resource`.** `Resource` feeds every agent's network input (`kActionFeatures`), the
   inventory, the snapshot and `state_hash` in every scenario, so growing it would re-baseline the established
   village. Clay and brick go into a modern-only material store (per person, per site, in the market), allocated
   only in `modern_village`; wood and stone stay in `Resource` as today. The established village's hash and network
   shape do not move.
2. **Jobs extend `Occupation`** with the new trades (baker, cook, shop assistant, sawyer, quarrier, brickmaker,
   nurse, carer). Today's singleton helpers (`holder`, `vacancy_for`) become per-building: a job is a slot of one
   establishment, not of the village.
3. **An establishment is its own record**, in a modern-only table: building, owner, cash, workers, stock, prices,
   opened/closed day. Wages come from the establishment's cash; when it cannot pay a day's wages, workers are told
   and leave, and after a run of losing days the owner closes it. A closed building stays standing and owned, empty,
   and can be reopened or sold. Apartment flats are leases on the same record (tenant, rent, day due).
4. **Prices follow the existing market rule**: retail price moves with stock against a target
   (`update_prices`), producers are paid the wholesale price (`wholesale`). Materials get the same pair. A business
   sets its price as its unit cost plus a margin from its owner's traits, bounded so it cannot exceed the import
   price by more than the import markup.
5. **Experiments and cost.** Each phase's control is the same build with the new kinds switched off by config
   (`modern.buildings.<family>: false`), same seeds. Phase 1 success is stated before the run: local material
   price below the import price for most of the run in the treatment, never in the control (mean ± sd over seeds,
   n stated). The 25 % tick-cost bar is per person per simulated day, measured with `ase bench-scale` at 10 and at
   300 people against today's modern village at the same sizes.
6. **Session 6a.** The table, materials, world and action work go first; anything in `src/modern/*` waits for 6a to
   release it, by message. Phase 1 starts with what does not touch `src/modern/*`.

## Left to the builder

Exact costs, capacities, recipes and trait weights (start from the table, tune by measurement); the observation
fields and prompt wording; the archetype geometry; how a business sets its price from its costs; the experiment
configs and seeds; how phases split across sessions with session 6a, which owns `src/modern/*` today.
