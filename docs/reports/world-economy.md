# World economy mechanisms (W1–W4)

Plan: `docs/superpowers/plans/2026-12-06-world-economy-mechanisms.md`; spec:
`docs/superpowers/specs/2026-12-06-modern-socialism-design.md`. The four mechanisms are part of every modern village
from now on (owner decision 2026-12-06). They are the world the socialism experiment runs in: whatever regime the
town picks, prices, street trade, productivity and corruption keep working.

## What each mechanism does

| | Rule (code) | Assumed constants |
|---|---|---|
| W2 prices | `src/modern/prices.cpp`. Market rule: retail = outside wholesale cost × (1 + `markup_pct`) × the day's scarcity swing (0.8–1.6). Administered rule (`price_rule` "administered"): every `plan_review_years` the plan price = average restock cost × (1 + `plan_margin_pct`), whatever the shelf holds. Restocking pays the outside cost; selling to the market and farm output are valued at it too. Shortage = `stockout_days` (a district at 0 food or water at the daily update) and `short_units` (restocked onto an empty shelf). | wholesale 60 % of the base price (food 7.2, water 1.8), markup 67 % (gives back 12 and 3), plan review 1 year, margin 0 |
| W1 street sale | `src/modern/informal.cpp`. A hungry or thirsty person (≥ 40) sees the nearest 4 people with food or water to spare (more than 2 kept); a person with spare sees the nearest 4 in visible distress. Buy or Sell with a target; the seller asks retail × (1 + 0.5 if the market is out of reach + 0.3 × ambition), never below retail × (1 + own need); the buyer pays up to retail × (1 + 2 × urgency), × 1.5 when the market is out of reach (closed, empty or farther than 30). When illegal, a caught sale is seized into the market and the seller fined. | `informal_legal` true, detection 0.1, fine 5 days of retail, 1–5 units per sale |
| W3 productivity | `src/modern/productivity.cpp`. Output per shift = base × level, with a fractional carry so small gains are not lost. Learning by doing: level rises to (1 + cumulative/100)^b with b = −log2(`learning_ratio`) (Wright's law) up to the frontier. An owner with cash above a reserve may invest (chance `invest_rate` × openness/curiosity); success raises level × 1.05 and the frontier to 1.1 × level. Diffusion pulls each place toward the best of its kind by `diffusion` per year. | learning ratio 0.85, invest rate 0.3, share 10 %, success up to 50 %, step 5 %, diffusion 2 %, frontier 1.5 at start |
| W4 corruption | `src/modern/corruption.cpp`. Whoever holds public money (the mayor; plan 2 adds the fund and public shops) may divert `graft_share` of it (capped at 10 × the mayor's salary) with a yearly chance `graft_rate` × temptation², temptation = (1 − honesty) × (0.5 + 0.5 × own need) × (1 − audit). Honesty = 0.4 agreeableness + 0.4 conscientiousness + 0.2 empathy. Each open case is audited at `audit` per year; in a conversation the culprit can leak it (`whistle`), and after `public_after` leaks it is public. Exposed: money back up to what they hold, an equal fine, removal from office and an early election. Older than 5 years undetected = never found. | graft rate 0.2/year, share 1 %, audit 0.2/year, whistle 0.02, public after 5 |

All four draw from their own random streams (tags 0x1F0–0x1F2), so a mechanism that is off draws nothing and does not
move the others. Snapshot 20 appends the economy to the modern tail; snapshot 19 still loads.

## Tests

`tests/simulation/test_economy.cpp`: Prices (6), Economy (4: snapshot round trips, v19 loads and v21 is refused, the
daily series), Informal (7), Productivity (6), Corruption (6). Each mechanism's tests were checked against a broken
copy (buyer limit removed, observation off, no learning curve, no diffusion, honesty ignored): the matching tests
failed. Suite: 484 passed, 1 skipped (Native, needs a model file).

## Today's town with the world economy on (20 century futures)

From `runs/pend093/p30-now` (year 30 of the calibrated village), 100 more years, seeds 1–20, frozen exe
`build/we-frozen/ase.exe`, against the same futures without the mechanisms (`runs/pend093/fix3-default`). Reproduce:
`SNAP=runs/pend093/p30-now/society.snap bash runs/world-economy/futures.sh build/we-frozen/ase.exe runs/world-economy/on`,
then `python -I runs/world-economy/paired.py runs/pend093/fix3-default runs/world-economy/on` and
`python -I runs/world-economy/deaths.py runs/pend093/fix3-default runs/world-economy/on`.

Gates: conservation 20/20 and money ledger 20/20 in both arms; hunger and thirst deaths 0 and 0.

| Paired difference at year 130 (on − off, n = 20, 95 % CI) | |
|---|---|
| alive | +5.1 ± 8.5, not established |
| wealth Gini | +0.012 ± 0.016, not established |
| median money | −193 ± 143, established |
| employed share of adults | −0.034 ± 0.029, established |
| treasury | −1 867 ± 13 400, not established |

| With the mechanisms on (mean ± sd over 20) | |
|---|---|
| street sales over the century | 2 119 ± 650 |
| street price over the market (food) | +24.5 % ± 0.8 |
| farm productivity | 1.50 (all reached the frontier) |
| corruption cases | 0.6 ± 1.0; diverted R$136 ± 239 |
| days with a district out of food or water | 0.15 ± 0.36 |

In plain words: a village of ~130 people trades a little on the street at about a quarter above the shop price, farms
learn up to the frontier, and the mayor rarely steals. People end the century with less money in the middle and a
slightly smaller share employed: street sales pay the seller what used to go through the shop (and its keeper's job),
and the anchored price no longer rises with the town's own retail. Nobody went hungry because of it.

## 10 000 people, 20 years (pilot)

One seed (1), the 17a town (10 000 people, everyone starting with 10 000), 20 years, frozen exe `build/we-frozen/ase.exe`
(`runs/world-economy/pilot-17a-s1`, 1 228 s) against the same town without the mechanisms
(`runs/world-economy/pilot-17a-s1-control`, the PEND-093 exe, 1 192 s). Money ledger and conservation hold in both.

| Year 19 | With the mechanisms | Control |
|---|---|---|
| alive | 9 494 | 9 478 |
| employed | 4 830 (56.6 %) | 5 105 (59.6 %) |
| wealth Gini | 0.244 | 0.246 |
| median money | 9 433 | 9 543 |
| cognition time per tick | 381 ms | 357 ms (+7 %) |

With the mechanisms: 205 744 street sales over the 20 years at +31.5 % over the shop for food and +41.6 % for water; 4
days with a district out of stock (167 910 units restocked onto an empty shelf); productivity 1.48 at the one open
brickworks, 1.06 on average at the two quarries, 1.50 on the farms, no investment; no corruption case.

One seed, so nothing here is established. The employment gap (−3 points) has the same sign as in the century futures.
The 17a runs in `runs/macro17` (macro17v2) are not a valid control: they come from an older engine (8 159 employed at
day 19). The pilot exe predates the per-tick cache of open markets, so the cognition cost above is an upper bound. At
this pace a 200-year run takes about 3.4 h on a loaded CPU.

## Limits

- Street trade covers food and water only; materials and the new commerce goods (2f's phase 3) are not traded informally.
- The LLM cannot haggle: the decision schema has no price field, so a street sale is at the seller's ask (or the
  utility policy's explicit ask).
- Productivity reaches establishments only where they exist; the century village has no quarry, sawmill or brickworks,
  so W3 shows only on farms there. There is no obsolescence: the frontier only rises.
- Corruption has one custodian today (the mayor and the treasury). Public shops, the fund and cooperative managers
  join in plan 2. `known_by` counts leaks, not distinct people.
- The outside wholesale price is constant for 200 years (no inflation, no world price shocks).
- Every constant in the tables above is assumed (declared in `docs/ODD.md`), not calibrated; sensitivity arms come with
  the socialism experiment.
