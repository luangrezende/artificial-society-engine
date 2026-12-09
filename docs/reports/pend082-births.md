# PEND-082 — Why the LLM arm of the modern village has fewer births

Question: in PEND-079 the hybrid arm had fewer births than instincts only (2.8 vs 6.0, paired −3.2 [−5.9, −0.5],
n = 5). Which condition of conception does the LLM change?

## Instrument
- Conception is decided once a day per woman by `conception_gate` (`src/simulation/demography.cpp`), which returns
  the first condition that blocks: `not_fertile` (male, or outside ages 16–45), `pregnant`, `no_partner`,
  `lives_apart`, `hungry` (she or her partner has hunger or thirst ≥ 60), `no_food_at_home` (fewer than 2 food stored),
  `house_full`, or `ok`. Only an `ok` day draws the seeded conception chance.
- `tick_demography_daily` counts woman-days per condition (all except `not_fertile`) and the run writes them to
  `metrics.conception_gate` in `summary.json`. The count is observation only: not in `WorldState`, the snapshot or
  `state_hash()`. Test: `ConceptionGateNamesTheConditionThatBlocksAndCountsFertileDays` (`tests/simulation/test_demography.cpp`).

## Setup
- Scenario `modern_village`, 10 people, 12 days at 1 day = 1 year. Control `16a-modern-baseline` (instincts only),
  treatment `16b-modern-hybrid` (Ollama `gemma4:e4b`, 2 slots, `slow_time`). Seeds 1–5, paired.
- Executable `build/fertility2/apps/ase/ase.exe` (sha256 prefix `3bae53ba`), with the gate counter and the
  cultural-drift change (PEND-084). Tick-0 states in `runs/pend082/start/`.
- Command: `powershell -Command "& scripts\run_experiments.ps1 -Seeds 1,2,3,4,5 -Filter '16[ab]*' -RunsDir runs\pend082 -Exe build\fertility2\apps\ase\ase.exe"`.
- Summary: `python -I tools/summarize_modern.py --runs runs/pend082 --control 16a-modern-baseline --treatment 16b-modern-hybrid --start runs/pend082/start --json runs/pend082/summary.json`
  (the `gate_*` rows are the woman-days per condition). Paired diff = treatment − control, 95% CI with t (4 df).
- Integrity: conservation and money ledger hold in all 10 runs; 522 ± 39 LLM decisions per hybrid run, valid rate
  99.2%. A first hybrid arm ran on an exe built in the middle of PEND-084; it was discarded
  (`runs/pend082-partial-2210`) and both arms ran again on the finished build.

## Results

| Per run (mean ± sd) | Instincts only | Hybrid (LLM) | Paired diff [95% CI] |
|---|---|---|---|
| Births | 5.0 ± 1.9 | 3.2 ± 1.8 | **−1.8 [−2.8, −0.8]** |
| Woman-days `ok` | 16.4 ± 8.6 | 11.8 ± 9.3 | **−4.6 [−8.5, −0.7]** |
| Woman-days `no_partner` | 17.6 ± 9.2 | 20.0 ± 7.9 | +2.4 [−2.0, +6.8] |
| Woman-days `hungry` | 0.6 ± 0.9 | 2.8 ± 2.6 | +2.2 [−0.0, +4.4] |
| Woman-days `no_food_at_home` | 0.2 ± 0.4 | 0.2 ± 0.4 | 0 |
| `lives_apart`, `house_full`, `pregnant` | 0 | 0 | 0 |

Per seed (control → hybrid), from each run's `metrics.conception_gate`:

| Seed | Fertile woman-days | `ok` | `no_partner` | `hungry` | Births |
|---|---|---|---|---|---|
| 1 | 41 → 41 | 26 → 22 | 14 → 14 | 1 → 5 | 7 → 5 |
| 2 | 44 → 44 | 14 → 7 | 28 → 31 | 2 → 6 | 5 → 2 |
| 3 | 13 → 13 | 9 → 1 | 4 → 11 | 0 → 1 | 2 → 1 |
| 4 | 32 → 32 | 8 → 8 | 23 → 21 | 0 → 2 | 5 → 3 |
| 5 | 44 → 44 | 25 → 21 | 19 → 23 | 0 → 0 | 6 → 5 |

## What it says
- The births gap reappears on this build and is established (−1.8 [−2.8, −0.8]).
- The number of fertile woman-days is identical in both arms in every seed (same women, same ages), so the LLM does
  not change who could conceive; it changes how many of those days pass the gate. `ok` days fall by 4.6 per run
  (established), and the conception chance per `ok` day is about the same in both arms (25 births / 82 `ok` days =
  0.30 with instincts, 16 / 59 = 0.27 with the LLM). Fewer `ok` days explain about 7 of the 9 births lost across
  the five seeds.
- The lost `ok` days move into two conditions in roughly equal parts: 23 days lost in total, `no_partner` +12 and
  `hungry` +11. Neither alone is established at n = 5 (`hungry` is at the edge, CI [−0.0, +4.4]).
  - `hungry`: on the daily check, she or her partner has hunger or thirst ≥ 60 more often with the LLM. Hypothesis, not
    measured: the LLM decides about 18% of turns (PEND-079) and its answers arrive late under `slow_time`, so eating
    and drinking happen later in the day; it would fit the PEND-079 finding that the LLM arm buys and sells less at the market.
  - `no_partner`: not fewer couples: the hybrid arm made 11 `pair_up` decisions against 7 with instincts (all chosen
    by instincts; the LLM never picked `pair_up`), so the extra days without a partner point to couples forming
    later in the run; the day each couple formed was not measured.
- Food stored at home, room in the house and living apart never block (≈0 days). `pregnant` is always 0 because at
  1 day = 1 year a pregnancy lasts less than a day.
- For calibration (fertility per woman): the binding condition in both arms is having a partner (17–20 woman-days
  out of ~35 per run); food and housing do not limit births in this village.

## Limits
- n = 5, 12 days, ~35 fertile woman-days per run; the split between `no_partner` and `hungry` is not established.
- The gate is checked once per day, so `hungry` measures hunger at that moment, not across the day.
- The timing of eating under the LLM is inferred from the gate and the market counters, not measured per meal.
