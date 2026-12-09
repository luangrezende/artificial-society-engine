# PEND-079 — Modern village: local LLM vs instincts only

Question: in the 21st-century village (`modern_village`, 10 people), which institutions do people use, and does
handing part of the decisions to the local LLM change that compared with instincts only?

## Setup
- Scenario: `modern_village`, 10 people, map 64, 12 days at 1 day = 1 year of life (12 years).
- Control: `experiments/16a-modern-baseline.json` (instincts only, `cognition.mode = baseline`).
- Treatment: `experiments/16b-modern-hybrid.json`, the same world with the `config/default.json` cognition block:
  hybrid, Ollama `gemma4:e4b`, 2 slots, `slow_time`, 96 output tokens, context 2048.
- Seeds 1–5 in both arms (n = 5, paired by seed). Both arms start from the same state: tick-0 hashes in
  `runs/pend079/start/start-s1..5/summary.json` (seed 1 `2a784e863d818662`).
- Executable: `build/modern/apps/ase/ase.exe`, built before three later changes to the modern village (houses one
  tile from the street, paved ring around the plaza, contagious illness and named religions, PEND-080/081). Those
  change the initial state and the model; these runs measure the model before them.
- Command: `powershell -Command "& scripts\run_experiments.ps1 -Seeds 1,2,3,4,5 -Filter '16[ab]*' -RunsDir runs\pend079 -Exe build\modern\apps\ase\ase.exe"`.
- Summary: `python -I tools/summarize_modern.py --runs runs/pend079 --control 16a-modern-baseline --treatment 16b-modern-hybrid --start runs/pend079/start --json runs/pend079/summary.json`.
  Paired difference = treatment − control per seed, 95% CI with Student t (4 df). "Established" = the CI excludes 0.

## Integrity
- Conservation and the money ledger hold in all 10 runs (`conservation_ok`, `modern.money_ok`).
- Treatment: 517 ± 46 LLM decisions per run (about 18% of all decisions; the rest stay with instincts while the
  model is busy), valid rate 99.2%. Wall time per hybrid run 234–535 s.
- No mock backend: every treatment decision tagged `llm` came from `gemma4:e4b` through Ollama (`history.db`).

## Results (mean ± sd over 5 seeds)

| Metric | Instincts only | Hybrid (LLM) | Paired diff [95% CI] |
|---|---|---|---|
| Alive at day 12 | 14.2 ± 4.1 | 11.0 ± 2.3 | **−3.2 [−5.9, −0.5]** |
| Births | 6.0 ± 3.8 | 2.8 ± 2.0 | **−3.2 [−5.9, −0.5]** |
| Deaths (all old age) | 1.8 ± 0.4 | 1.8 ± 0.4 | 0 |
| Conversations | 147 ± 5 | 178 ± 16 | **+31 [+14, +48]** |
| Mean happiness | 0.769 ± 0.017 | 0.754 ± 0.014 | −0.015 [−0.033, +0.003] |
| Market purchases | 210 ± 25 | 183 ± 29 | **−28 [−38, −18]** |
| Market sales | 144 ± 8 | 110 ± 20 | **−34 [−54, −14]** |
| Goods bought (phone, computer, car) | 1.2 ± 1.6 | 1.6 ± 1.5 | +0.4 [−0.3, +1.1] |
| Paid work shifts | 165 ± 5 | 165 ± 5 | +0.4 [−0.7, +1.5] |
| Phone calls | 7.8 ± 4.8 | 4.4 ± 4.2 | −3.4 [−11.1, +4.3] |
| Ballots for mayor | 20.2 ± 3.5 | 18.6 ± 6.5 | −1.6 [−6.0, +2.8] |
| Ballots on laws | 24.4 ± 10.7 | 21.2 ± 11.9 | −3.2 [−16.8, +10.4] |
| Laws proposed · passed | 3.0 · 1.0 | 2.6 · 2.0 | −0.4 · +1.0 (not established) |
| Mayor changes (3 elections) | 2.4 ± 0.5 | 1.8 ± 1.1 | −0.6 [−1.3, +0.1] |
| Church visits | 11.6 ± 6.9 | 7.8 ± 6.3 | **−3.8 [−5.8, −1.8]** |
| School hours | 123 ± 6 | 107 ± 21 | −16 [−40, +7] |
| Leisure | 297 ± 57 | 181 ± 58 | **−116 [−127, −104]** |
| Clinic visits | 0 | 0 | 0 |
| Wealth Gini (adults) | 0.408 ± 0.031 | 0.419 ± 0.062 | +0.011 [−0.034, +0.055] |
| Town treasury (R$) | 24 526 ± 8 662 | 20 702 ± 9 220 | −3 824 [−11 097, +3 448] |
| Cultural spread change since day 0 | −0.091 ± 0.025 | −0.103 ± 0.018 | −0.012 [−0.026, +0.002] |

Actions the LLM chose, all seeds together: eat 522, move 518, talk 483, drink 446, sleep 343, work 115, gather 56,
buy 41, vote on a law 17, vote for mayor 14, idle 14, rest 5, explore 4, accept trade 4, run for office 2, deposit 1,
call 1. It never chose leisure, church, school, sell or the clinic.

## What it says
- Institutions people use, both arms: work (about 165 paid shifts per run in both arms), the market (food and water
  daily), elections (all three held, the mayor changed in most of them), law votes, school, church and leisure.
  Nobody went to the clinic in any run.
- Clinic at zero is a model gap, not a choice: health falls only with hunger or thirst ≥ 95
  (`src/actions/actions.cpp`, needs tick), and the clinic option appears only below 95 health
  (`modern_options`). With a market nobody starves, so health stays at 100. Contagious illness was added after these
  runs (PEND-080); the clinic needs a new run on the current build.
- The village converges culturally in both arms: the spread of the four values drops about 0.09–0.10 in 12 years;
  no split into camps. The LLM arm is not different (CI includes 0).
- With the LLM deciding about 18% of the time, the village talks more and goes less to leisure, church and the market.
  The model's own choices explain the direction: it talks and covers basic needs, and never picks leisure, church,
  school or selling. These are therefore effects of the hybrid policy, not evidence that the model "prefers" a
  culture.
- Fewer births in the LLM arm (2.8 vs 6.0) is established at n = 5 but not explained. Conception is a seeded daily
  draw gated by both partners being fed, food stored at home and room in the house (`src/simulation/demography.cpp`,
  `may_conceive`); any shift in eating and storing changes which days qualify. A causal test (log of `may_conceive`
  per day, or the same run with storage forced) is needed before reading anything into it. Measured in PEND-082
  (`docs/reports/pend082-births.md`; the check is now `conception_gate`).
- Not established: inequality, treasury, laws passed, mayor turnover, school hours, calls, purchase of goods.

## Limits
- n = 5, 12 days, one model (`gemma4:e4b`) at 2 slots; the LLM share depends on GPU speed (`slow_time`).
- Runs predate the layout changes and PEND-080/081; the current default village has a different state hash.
- Goods purchases are rare in both arms (≈1.4 per run): the money on hand rarely covers a phone, computer or car.
