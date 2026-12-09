# Ten thousand people, ten millionaires (experiments 17a / 17b)

Question (owner, 2026-12-05): a town of 10,000 where everyone starts with R$ 10,000 and only 10 people start with
R$ 1,000,000 — what happens, seen from above rather than person by person?

## Setup

| | 17a-macro-equal (control) | 17b-macro-rich |
|---|---|---|
| people | 10,000 founders, modern town in 40 neighbourhoods, map 600 × 600 | same |
| money on day 0 | everyone 10,000 (children included) | same, except 10 adults drawn by seed with 1,000,000 |
| cognition | instincts only (`baseline`), no LLM | same |
| length | 50 years (`days_per_year` 1), 5 seeds (1–5), paired by seed | same |
| outside world | `departure` 0, `partner_arrival` 0 (closed town) | same |

- Executable: `build/macro17/ase.exe`, frozen 2026-12-06 00:09 from the tree with neighbourhoods, the daily
  restock target that follows the residents (PEND-085 part 1) and first-year infant deaths. It predates emigration,
  arrivals by default and "wanted children" (6a), so the town is closed and fertility is not capped by a wanted
  number. To reproduce these numbers run the configs with that executable. Today's engine keeps the town closed (the
  configs pin `departure` and `partner_arrival` to 0) but changes other rules (wanted children, phase-2 housing), so
  it is a new experiment, not a rerun.
- Runs: `runs/macro17/<experiment>/seed-<n>/summary.json` (`--no-log`: no `history.db`), ~30 min and 120–260 MB of
  RAM per run, 1.4 GB on disk for the ten.
- Every run: `conservation_ok` true and `money_ok` true (money ledger closes).
- Summary and chart: `python -I tools/summarize_macro.py --runs runs/macro17 --a 17a-macro-equal --b 17b-macro-rich
  --years 0,1,5,10,25,40,49 --svg docs/reports/img/macro17.svg`. Wealth measures are over living adults' money.

![macro series](img/macro17.svg)

## Results (mean ± sd over 5 seeds; diff = B − A per seed)

| year | Gini A | Gini B | diff | top 1 % A | top 1 % B | median A | median B | share of the 10 (B) | of the 10 alive |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0.000 | 0.110 | 0.110 ± 0.000 | 0.010 | 0.119 | 10,000 | 10,000 | 0.091 | 10.0 |
| 5 | 0.125 | 0.222 | 0.098 ± 0.001 | 0.032 | 0.140 | 9,730 | 9,731 | 0.097 ± 0.006 | 9.6 |
| 10 | 0.174 | 0.262 | 0.088 ± 0.005 | 0.048 | 0.148 | 9,152 | 9,171 | 0.098 ± 0.014 | 9.2 |
| 25 | 0.493 | 0.536 | 0.043 ± 0.006 | 0.119 | 0.195 | 6,308 | 6,316 | 0.089 ± 0.014 | 8.0 |
| 40 | 0.623 | 0.650 | 0.027 ± 0.003 | 0.142 | 0.205 | 5,345 | 5,364 | 0.070 ± 0.008 | 6.8 |
| 49 | 0.649 | 0.671 | 0.022 ± 0.002 | 0.143 | 0.202 | 4,818 | 4,895 | 0.046 ± 0.020 | 4.4 |

Everything else is the same in both towns within noise (diff of the same order as its sd): people alive
(10,000 → 11,900 at year 10 → 8,480 / 8,430 at year 49), births (4,929 / 4,877), deaths (6,445 / 6,443),
adults employed (0.76 at year 49), food price (12–13).

The full tables (every metric, every year listed) come out of the command above.

## What happened

1. **Inequality appears in the equal town by itself.** From a Gini of 0, the town reaches 0.17 in ten years and
   0.65 by year 49 with no millionaire at all. Pay differs by job and education, the retired live on a pension, the remote
   workers' pay comes from outside, and the first generation born in the town comes of age (16) from year 17 with
   little money: adults rise by ~300 a year from then on (17a seed 1: 8,159 adults at year 17, 9,837 at year 23)
   and the median drops from ~8,700 to ~6,500 while the Gini jumps 0.23 → 0.45. That break is demographic, and it
   is the same in both towns.
2. **The ten millionaires barely touch the rest of the town.** Median money, employment, prices, births and deaths
   do not differ between A and B. With today's channels a rich person can only spend on food, water, devices
   (phone 800, computer 2,500, car 15,000) and leisure; there is no investment, firm, credit or rent where money
   would work for or against others. The ten keep about 9–10 % of all money in people's hands for 25 years.
3. **The fortune thins out through death and inheritance, not through spending.** The drawn rich were 37.7 ± 15.9
   years old on day 0 (50 people over 5 seeds); by year 49, 4.4 of 10 are alive on average (median year of death
   39) and their share falls to 4.6 %. Inheritance goes to the partner, else the children (29 of the 50 had
   children), else the town treasury. Their heirs stay at the top: the top 0.1 % share is still 0.076 in B against
   0.030 in A at year 49.
4. **The gap in Gini shrinks (0.110 → 0.022) mostly because the whole town becomes unequal**, not because the rich
   lost their money: in B the town still holds 7.75 ± 1.71 million more in people's hands at year 49, and the top
   1 % share stays 0.06 above A.
5. **The town hall ends up the largest holder.** Voters cut the tax 15 % → 0 % by year 16 and rejected every
   benefit proposal (17b seed 1: tax 15→10→5→0 passed, five benefit bills rejected), yet the treasury ends at
   47.0 ± 2.3 million in A and 49.2 ± 1.1 million in B, about half of the money in people's hands, fed by the
   estates of people with no heir. The ~2.2 million extra in B is the part of the millionaires' money that ended
   there (9.9 extra at the start ≈ 7.75 still in people's hands + ~2.2 in the treasury).

## Limits

- n = 5 pairs. Differences smaller than about two sds (alive, births, deaths, employment, median) are not
  established.
- Instincts only (`baseline`); no LLM decided anything here. The rich do not "know" they are rich beyond what the
  utility policy reads (money enables purchases).
- Closed town: nobody leaves or arrives. With emigration (`modern.departure`, now 0.5 by default) poor households
  without money for food would leave, and a rich person who leaves takes the fortune out (the series now counts
  `departures` and `rich_left`, PEND-087).
- The economic channels are the current ones (consumption, wages, taxes, inheritance, imports and exports). A
  millionaire who could invest, lend, rent or hire would be a different experiment.
- On day 0 only ~3 % of adults have a job (jobs are dealt per neighbourhood from the short village list); the rest
  take vacancies by working, reaching 66 % at year 1 and 89 % at year 25. Same in both towns.
- The year-17 break comes from births concentrated in the first years (no partner is the main block on conception
  afterwards: `metrics.conception_gate.no_partner` ~96,000 woman-days against ~14,000 with nothing
  blocking in 17a seed 1); the "wanted children" rule added later would change the size of that wave.

## Rerun on the engine of 2026-12-06 10:37

Same configs (closed town: `departure` 0, `partner_arrival` 0), same seeds, executable `build/macro17v2/ase.exe`
built from the tree at 10:37 (suite 407 passed, 1 skipped). What changed in the engine since the first run: each
person wants 0–4 children (mean 2.1) and the couple stops there; phase 1 of local materials (sawmill, quarry and
brickworks owned by people, with jobs); phase 2 housing so far (lots by the street, street extension, the builder
finishing houses paid by the family, up to 6 per house). Runs: `runs/macro17v2/<experiment>/seed-<n>/summary.json`,
all with `conservation_ok` and `money_ok` true, ~34 min each with ten in parallel.

![new engine](img/macro17v2.svg)

![17b old vs new](img/macro17-old-vs-new.svg)

### The millionaires on the new engine (A vs B, mean ± sd over 5 seeds)

| year | Gini A | Gini B | diff | top 1 % A | top 1 % B | median A | median B | share of the 10 | of the 10 alive |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0.000 | 0.110 | 0.110 ± 0.000 | 0.010 | 0.119 | 10,000 | 10,000 | 0.091 | 10.0 |
| 17 | 0.220 | 0.295 | 0.075 ± 0.010 | 0.073 | 0.161 | 8,819 | 8,834 | 0.094 ± 0.011 | 8.4 |
| 25 | 0.394 | 0.443 | 0.050 ± 0.014 | 0.103 | 0.182 | 7,731 | 7,756 | 0.087 ± 0.014 | 8.0 |
| 49 | 0.503 | 0.534 | 0.031 ± 0.027 | 0.112 | 0.170 | 12,621 | 13,323 | 0.045 ± 0.020 | 4.4 |

The answer to the question does not change: the ten keep ~9 % of the money for 25 years, lose it to death and
inheritance afterwards, and leave no difference in the rest of the town (alive, median, employment, births and deaths
differ by less than their sd). The share held by the ten is the same on both engines to the third decimal (17b old
vs new at year 49: 0.046 vs 0.045), so nothing that changed reaches them.

### Old engine vs new engine (same arm, same seeds)

| at year 49 | 17a old | 17a new | 17b old | 17b new |
|---|---:|---:|---:|---:|
| people alive | 8,483 ± 128 | 5,519 ± 254 | 8,434 ± 189 | 5,408 ± 486 |
| births so far | 4,929 ± 100 | 1,897 ± 64 | 4,877 ± 123 | 1,872 ± 76 |
| Gini | 0.649 ± 0.004 | 0.503 ± 0.013 | 0.671 ± 0.005 | 0.534 ± 0.019 |
| top 1 % share | 0.143 ± 0.005 | 0.112 ± 0.008 | 0.202 ± 0.011 | 0.170 ± 0.014 |
| median adult money | 4,818 ± 95 | 12,621 ± 1,186 | 4,895 ± 156 | 13,323 ± 2,735 |
| money per living person | 10,603 | 16,598 | 11,588 | 18,492 |
| adults employed | 0.762 ± 0.005 | 0.642 ± 0.016 | 0.761 ± 0.005 | 0.632 ± 0.043 |
| treasury at the end (million) | 47.0 ± 2.3 | 43.2 ± 1.2 | 49.2 ± 1.1 | 45.1 ± 1.6 |
| deaths other than old age and first year (per run, 50 years) | 342 ± 84 | 291 ± 207 | 334 ± 99 | 355 ± 431 |

1. **Fewer children, a smaller town.** With the wanted-children rule births fall by ~3,000 per run (−61 %); the
   town shrinks from 10,000 to ~5,500 instead of ~8,500.
2. **Less inequality, because fewer people start from nothing.** The year-17 jump in the Gini is smaller (0.22 →
   0.39 at year 25 instead of 0.49): fewer young adults come of age with little money. The same money is spread over
   fewer people (16,600–18,500 per person against 10,600–11,600), so the median rises after year 35.
3. **Less employment late in the run** (0.64 against 0.76 at year 49), and in some seeds a wave of young adults
   dying of hunger: the first generation born in the town finishes school, takes the only vacancy, the brickworks,
   is not paid ("left: unpaid") and starves at 18–21 in a closed town (17b seed 2, replayed with the log to year 23:
   459 deaths by starvation or dehydration, 423 of them born in the town, 900 "became a brickmaker" and 897 "left:
   unpaid" among them; the log was deleted to free disk and comes back with `build/macro17v2/ase.exe run --config
   experiments/17b-macro-rich.json --seed 2 --days 24 --out runs/macro17v2-cause/17b-seed-2`). The mean over five seeds is close to the old
   engine's, whose cause was not logged, but the new engine has bursts (1,122 and 642 in two seeds). PEND-097.

Limits of the rerun: the engine kept changing after 10:37 (apartments and rent, the brickworks fix), so this is a
snapshot of the engine at that time; n = 5 pairs; instincts only; closed town.
