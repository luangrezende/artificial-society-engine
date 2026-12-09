# Modern socialism over 200 years

Spec: `docs/superpowers/specs/2026-12-06-modern-socialism-design.md`; plans:
`docs/superpowers/plans/2026-12-06-world-economy-mechanisms.md` (world mechanisms, `docs/reports/world-economy.md`) and
`docs/superpowers/plans/2026-12-06-modern-socialism-regime.md` (the regime). The rules of each switch are in `docs/ODD.md`
(rows "Regime switches" and S1–S8).

## Arms

`experiments/18*.json`, the 17a town (10 000 people, everyone starting with 10 000) with arrivals and departures on,
instincts only:

| Arm | Regime |
|---|---|
| 18a-control | market |
| 18b-socialism | every switch on, laws free to change |
| 18c-socialism-locked | every switch on, regime laws locked |
| 18d–18k | one switch alone: public markets, cooperatives, job guarantee, pay band 3, tax brackets, inheritance cap 50 000, public fund, social housing |

## Smoke check (not a result)

Every arm, 300 people, 10 days, seed 1 (`runs/socialism-smoke/<arm>`): money ledger and conservation true in all 11; deaths
from need 1 in every arm, the same as the control. The run is there to show each switch works in a whole town, not to
compare them: one seed and 10 days establish nothing.

| Arm | Establishments opened | Cooperatives | Guarantee shifts | Town blocks laid / flats let | Fund |
|---|---|---|---|---|---|
| 18a-control | 8 | 0 | 0 | 0 / 0 | 0 |
| 18b-socialism | 40 | 40 | 2 219 | 2 / 8 | 29 717 |
| 18c-socialism-locked | 39 | 39 | 2 358 | 2 / 12 | 28 157 |
| 18d-public-markets | 5 | 0 | 0 | 0 / 0 | 0 |
| 18e-cooperatives | 8 | 8 | 0 | 0 / 0 | 0 |
| 18f-job-guarantee | 43 | 0 | 2 486 | 0 / 0 | 0 |
| 18j-public-fund | 8 | 0 | 0 | 0 / 0 | 18 345 |
| 18k-social-housing | 7 | 0 | 0 | 1 / 0 | 0 |

## Timing (current exe)

`build/soc-frozen/ase.exe`, 10 000 people, seed 1, 3 years, two runs side by side on a CPU already loaded by a local
model (`runs/socialism200/timing`): control 123 s, socialism 134 s (+9 %), start-up included; money ledger and
conservation true in both. At that pace 200 years take roughly 2.2–2.5 h per run.

## The 50-year experiment

The town grows by itself, and the tick with it, so 200 years turned out far longer than planned: after 2 h 44 the
control was in year 73–84 (32 000–40 000 people, tick ~0.9 s) and both socialist arms in year 48–52 (~25 000 people,
tick ~1.35 s), which projects to about a day for 18a/b/c and 2.5 days with the single-switch arms. `ase run` writes
nothing until the end, so those runs were stopped without a result and, by the owner's choice, 18a, 18b and 18c rerun
for 50 years, seeds 1–5, on the same exe (`runs/socialism200/y50`). Minutes later the owner stopped that too and asked
for the analysis of what exists. No long run has a `summary.json`; the 200-year horizon and 18d–18k wait for a partial
summary in `ase run` (PEND-146).

## What the stopped runs show (partial)

The only output of a run before its end is the progress line in `run.log` (alive and tick time every 6 hours). From the
logs of the 200-year runs, 5 seeds per arm, paired by seed, alive at the start of each year (mean, and the paired
difference to the control with a 95 % interval; `*` = interval excludes 0):

| Year | 18a-control | 18b − 18a | 18c − 18a |
|---|---|---|---|
| 5 | 11 560 | −168 ± 23 (−1.5 %) * | −138 ± 47 (−1.2 %) * |
| 10 | 13 028 | +46 ± 664 (+0.4 %) | +54 ± 677 (+0.4 %) |
| 20 | 16 041 | +50 ± 572 (+0.3 %) | +60 ± 600 (+0.4 %) |
| 30 | 18 706 | +319 ± 1 005 (+1.7 %) | +324 ± 1 041 (+1.7 %) |
| 40 | 21 933 | +653 ± 1 548 (+3.0 %) | +662 ± 1 772 (+3.0 %) |
| 48 | 24 364 | +832 ± 1 722 (+3.4 %) | +789 ± 2 001 (+3.2 %) |

- The regime costs a little population in the first years (−1.5 % in year 5, the one established difference) and the
  gap closes by year 10; from there both socialist arms drift ahead of the control by up to 3 %, not established.
- Locked or free laws make no visible difference to population in 50 years (18b and 18c within 50 people of each other).
- The control keeps growing past year 48: 28 441 in year 60, 34 648 in year 73 (mean of 5).
- Cost, not a social result: in year 48 a tick takes 583 ms in the control and 1 282 ms (18b) / 1 182 ms (18c) under
  the regime at about the same population, 2.2× more CPU.

Wealth, jobs, prices and the regime's own state exist only in the short runs, n = 1, so nothing there is established:

| Run | Arm | Employed share | Median money | Wealth Gini | Top 1 % | Food price | Births | Deaths |
|---|---|---|---|---|---|---|---|---|
| 10 000 people, 3 years (`timing`) | 18a | 0.221 | 9 940 | 0.078 | 0.023 | 12 | 295 | 99 |
| | 18b | 0.793 | 10 068 | 0.064 | 0.020 | 8 | 117 | 113 |
| 300 people, 10 days (`socialism-smoke`) | 18a | 0.372 | 9 392 | 0.240 | 0.043 | 12 | 75 | 25 |
| | 18b | 0.866 | 9 510 | 0.212 | 0.023 | 8 | 84 | 25 |

In the smoke run the job guarantee alone (18f) takes employment from 0.37 to 0.87 and public markets alone (18d) take
food from 12 to 8; the other switches alone barely move these measures in 10 days. Money ledger and conservation hold
in every run.

## The 200-year experiment (stopped)

Ran from 2026-12-06 17:52 (`runs/socialism200/full/<arm>/seed-N`; `runs/socialism200/run.cmd -Jobs 15
-SwitchSeeds 1,2,3 -Exe build\soc200d\ase.exe -ControlExe build\soc200d\ase.exe` shows the live table and resumes the
queue). Every arm runs on one frozen exe, `build/soc200d/ase.exe`. Seeds: 1–5 for 18a, 18b and 18c, and 1–3 for each
switch alone (18d–18k), 34 runs in all. The single-switch arms get wider intervals; that was the owner's choice, to finish
sooner.

The exe is the regime tree plus a cache for what every observer of a tick looks up (`src/modern/observe_cache.hpp`): the
first holder of a job, who is mid-shift, unfinished sites, workers per workplace, the household and the free roadside
lot near a point. It changes no result. State hashes are equal before and after on all 11 arms (300 people, 10 days), at
10 000 people over 2 years (18a `3f378b6d7b87d712`, 18b `8668ccc6cf71d267`), and on the established village, the default
town, the town without commerce and 16g. `Regime.TheObserveCacheAnswersAsTheScansDo` checks each cached answer against
the scan. At 10 000 people a year takes 2.2–2.8× less CPU. A first start at 16:19 on the older exes was stopped in year
~25 and restarted on this one, because restarting was faster than finishing.

The commerce rules are the ones before PEND-136/137, which change how a competitor decides to open (overload) and the
wage of a shift that stocked nothing. Every arm has the same rules, so the paired comparison holds; the absolute levels
of commerce may move once those fixes land.

Analysis: `python -I tools\socialism200.py --runs runs\socialism200\full --svg-dir docs\reports\img\socialism200`. It
prints the gates, each arm minus the control, seed by seed, with a 95 % interval in years 25/50/100/150/199, and the
regime at the end. Next: those results here, the decomposition by switch, and sensitivity arms for the assumed constants.
