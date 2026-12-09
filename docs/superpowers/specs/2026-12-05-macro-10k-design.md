# Ten thousand people and ten millionaires: the modern village at macro scale

## Intent
The owner wants to give 10 000 people R$10 000 each and 10 of them R$1 000 000, and watch what happens to the whole
society, not to individuals (`docs/DECISIONS.md` 2026-12-05). Today the modern village is built for about 10 people:
at 10 000, 61% die of thirst or hunger in two days because the single market runs out (16 451 failed purchases,
measured on the build of 2026-12-05). The work makes the village hold 10 000 people, lets the config set the starting
money, records a daily macro series and runs the paired experiment.

## Goals
1. `modern_village` at any size gets one neighbourhood per ~250 people: a market, a clinic, a school and a church
   with houses around them, one town hall for the whole town. Each person uses the services of their own
   neighbourhood; jobs (shopkeeper, doctor, teacher) are one per neighbourhood building.
2. Starting money from the config: `modern.start_money` (everyone, when set) and `modern.rich {count, money}`
   (seeded choice of adults), counted in the money ledger's `initial`.
3. A daily macro series: Gini, top 1% and 0.1% shares, median, the wealth of the rich group, prices, employment,
   births and deaths per day; written to `summary.json` and plotted by a script.
4. A paired experiment: equal start vs ten millionaires, 10 000 people, instincts only, 5 seeds.

## Non-goals
- New economic channels (rent, lending, dividends, commerce): the experiment runs with what exists and is repeated
  when the growing-city commerce phase lands (owner's choice).
- The LLM at 10 000 people.
- Growth of the town by building (the growing-city work, session 9e).

## Anti-goals
- A different 10-person village: with one neighbourhood today's modern configs must give the same run (same events
  and counters per seed); the established village's state hash must not change.
- Neighbourhoods that appear by schedule during a run: they are the initial layout for the founding population only.
- Numbers the engine did not produce; a collapse reported as an economic result.

## Constraints
- Shared files: `src/modern/modern.cpp` (6a: migration and culture; 9e: materials and establishments),
  `src/core/config.*` (6a). Each edit is agreed by message, re-read right before, and touches only the lines named.
- 9e's materials code assumes one market (`market(s)`, `holder(s, Shopkeeper)`): replaced by
  `market_of(s, a)` / per-building holders in the same step, with 9e.
- Tick cost: 10 000 people must stay near today's ~40 s per simulated day; per-action scans over the population
  (`holder`, `on_duty`) become per-building lookups.
- New state in `ModernSystem` goes into the blob, `modern_hash` and the snapshot version together.

## Approaches
| Approach | Trade-off | Verdict |
|---|---|---|
| **Neighbourhoods on the map** | Same rules, same map and 3D view; each district is a copy of today's centre. Needs the single-building fields to become per district. | **Chosen by the owner** |
| Map-less macro mode | Faster and simpler, but a second economy the map and 9e's buildings never see. | Rejected |

## Design
- `ModernSystem::districts`: vector of `{market, clinic, school, church, centre}` building ids plus each market's own
  `Market` state (stock targets and prices); `Citizen::district` set from the home. District 0 is today's centre and
  keeps the current field order so a one-district world serialises and hashes as today.
- `market_of(s, a)`, `clinic_of`, `school_of`, `church_of` replace `m.market_id` etc.; `holder_at(s, job, building)`
  replaces `holder(s, job)` for the per-building jobs, from a per-day index of who works where (`Citizen::workplace`).
- Generation: `modern_generate` lays districts on a grid of streets, houses along each district's streets; the
  `slot > 400` cap goes away (it stacks houses on one tile beyond ~400 homes).
- The O(houses × people) utility loop and the disease household loop become one pass by home.
- Starting money and the rich group in `modern_init`, after the age-based draw.
- `DaySample` grows: `top1_share`, `top01_share`, `median_money`, `rich_money`, `water_price`, `births`, `deaths`.

## Increments and acceptance
1. Districts + generation: 10 000 people over 3 days with starvation/dehydration deaths at the 10-person rate
   (≈0) in 3 seeds; conservation and money ledger hold; same seed → same hash; the 10-person `16a` run gives the
   same counters as before for seeds 1–3; the established village keeps its hash (determinism tests); timing per day
   reported.
2. Start money: a test that the money total at day 0 equals 9 990 × 10 000 + 10 × 1 000 000 (plus the town treasury)
   and the ledger balances.
3. Macro series: a test of the new `DaySample` fields on a small world; a plot script.
4. Experiment `experiments/17a-macro-equal.json` vs `17b-macro-rich.json`, 5 seeds, report in `docs/reports/`.
