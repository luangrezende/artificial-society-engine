# PEND-083 — Modern village with illness and named religions: clinic use and faith

Question: now that the modern village has a contagious illness and named religions (PEND-080/081), do people use the
clinic when they fall ill, does the faith of the village split, and does the local LLM change either compared with
instincts only?

## Setup
- Scenario: `modern_village`, 10 people, map 64, 12 days at 1 day = 1 year of life.
- Control `experiments/16a-modern-baseline.json` (instincts only); treatment `experiments/16b-modern-hybrid.json`
  (hybrid, Ollama `gemma4:e4b`, 2 slots, `slow_time`), as in PEND-079.
- Seeds 1–5 in both arms, paired by seed. Tick-0 states in `runs/pend083/start/start-s1..5/summary.json`
  (seed 1 `ff9171b2df16f831`; different from PEND-079 because the layout and the new domains change the start).
- Executable: `build/modern/apps/ase/ase.exe` (sha256 prefix `10c530ec6d912bac`), with the street layout, contagious
  illness and named religions (PEND-080/081); before the cultural-drift change (PEND-084).
- Command: `powershell -Command "& scripts\run_experiments.ps1 -Seeds 1,2,3,4,5 -Filter '16[ab]*' -RunsDir runs\pend083 -Exe build\modern\apps\ase\ase.exe"`
  (the hybrid arm ran alongside other GPU use, by the owner's request).
- Summary: `python -I tools/summarize_modern.py --runs runs/pend083 --control 16a-modern-baseline --treatment 16b-modern-hybrid --start runs/pend083/start --json runs/pend083/summary.json`.
  Paired difference = treatment − control per seed, 95% CI with Student t (4 df).

## Integrity
- Conservation and the money ledger hold in all 10 runs.
- Treatment: 523 ± 49 LLM decisions per run, valid rate 99.3%; wall time per hybrid run 177–456 s. No mock backend.

## Illness and the clinic

| Per run (mean ± sd) | Instincts only | Hybrid (LLM) | Paired diff [95% CI] |
|---|---|---|---|
| Illness cases | 0.4 ± 0.5 | 0.4 ± 0.5 | 0 |
| Treated at the clinic | 0.4 ± 0.5 | 0.4 ± 0.5 | 0 |
| Clinic visits | 0.4 ± 0.5 | 0.8 ± 1.1 | +0.4 [−0.3, +1.1] |
| Deaths from illness | 0 | 0 | 0 |

- Every case was treated: seeds 2 and 5 had one case each in both arms, all others none. The clinic works when
  someone is ill, and with the LLM the sick person sometimes goes twice (the model chose `see_doctor` once).
- Illness is rare at this time scale, not by choice: it enters the village only through `disease_arrival` (4% per
  day, `src/core/config.hpp`), so 12 days give about 0.5 expected cases per run, and no case spread at home or by
  talk in any run. An epidemic cannot be studied in 12 days with the default rate; it needs a longer run or a higher
  arrival rate as a stated experiment.

## Faith

| Per run (mean ± sd) | Instincts only | Hybrid (LLM) | Paired diff [95% CI] |
|---|---|---|---|
| Religions with believers at day 12 | 2.6 ± 0.5 | 2.6 ± 0.5 | 0 |
| Share of the largest religion | 0.575 ± 0.163 | 0.549 ± 0.176 | −0.026 [−0.111, +0.059] |
| People with no religion | 0.8 ± 0.8 | 1.2 ± 1.1 | +0.4 [−1.0, +1.8] |
| Conversions | 0.8 ± 0.8 | 1.4 ± 1.5 | +0.6 [−1.7, +2.9] |
| Faith lost | 0 | 0 | 0 |
| Church visits | 11.8 ± 5.3 | 9.2 ± 9.7 | −2.6 [−10.7, +5.5] |

Believers per seed, day 0 → day 12 (control | hybrid), from `start-s<seed>` and each run's `modern.faith`:

| Seed | Day 0 | Instincts only, day 12 | Hybrid, day 12 |
|---|---|---|---|
| 1 | catholic 4, afro 2, spiritist 1, none 3 | catholic 11, spiritist 3, none 1 | catholic 7, spiritist 1, none 3 |
| 2 | catholic 6, evangelical 2, afro 1, none 1 | catholic 10, afro 2, none 1 | catholic 9, afro 1, none 1 |
| 3 | evangelical 4, catholic 3, afro 2, spiritist 1 | catholic 5, evangelical 4, spiritist 1 | catholic 4, evangelical 4, spiritist 2 |
| 4 | catholic 4, evangelical 4, none 2 | evangelical 8, catholic 7, spiritist 1, none 2 | catholic 6, evangelical 5, spiritist 1, none 1 |
| 5 | catholic 6, evangelical 2, afro 1, none 1 | catholic 6, evangelical 6, afro 2 | catholic 6, evangelical 5, afro 2, none 1 |

- The village does not converge to one faith in 12 years: 2–4 religions keep believers in every run, and the largest
  holds about 55–58% of the village. Where Catholics start as the clear majority (seeds 1, 2) they grow (births plus
  at most two conversions per run); where Catholic and Evangelical start even (seeds 3, 4, 5) they stay even.
- Conversions are rare (about one per run) and nobody lost their faith. The LLM arm is not different on any faith
  measure (every CI includes 0).

## Everything else (same direction as PEND-079)
- Established with the LLM: more conversations (+31 [+16, +46]), fewer market purchases (−25 [−34, −16]) and sales
  (−33 [−48, −19]), less leisure (−111 [−147, −74]).
- Births fall again with the LLM (5.8 → 3.6) but this time the CI includes 0 (−2.2 [−5.0, +0.6]); the cause is
  measured in PEND-082 (`docs/reports/pend082-births.md`).
- Church visits drop with the LLM in PEND-079 (established there) but not here (CI includes 0).
- Not established: happiness, inequality, treasury, taxes, laws, mayor turnover, school, calls, goods bought,
  cultural spread.

LLM choices, all seeds: eat 522, move 521, talk 507, drink 481, sleep 305, work 110, gather 52, buy 46, vote on a
law 30, vote for mayor 13, idle 10, rest 8, explore 4, take 3, accept trade 2, see the doctor 1, study 1.

## Limits
- n = 5, 12 days, one model at 2 slots; with about 0.4 cases per run the clinic result rests on 4 cases in total.
- The build predates PEND-084 (cultural drift); the default village today has a different state hash.
