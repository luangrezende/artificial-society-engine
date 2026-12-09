# Genesis — long-run observation (Phase 10.6, PEND-151)

Date: 2026-12-06. Lab: `src/genesis/` (ADR 0016). Config: `config/genesis-first-ten.json` (10 people, 40×40 m).
Runs: `runs/genesis/longrun/<arm>/seed-<n>/summary.json`, analysis `runs/genesis/longrun/longrun.json`, figure
`docs/reports/img/genesis-longrun.svg`. One build (`build/genesis`, Release, MSVC) for every run.

## Question and design

What changes in the First Ten after the first month: do shelter, beliefs and the gap between arms hold, fade or grow?

- Arms: `learning` (default), `frozen` (no belief, model or network learning; control), `nosocial` (learning without
  telling, teaching or demonstrating). Seeds 1–5 per arm, 360 days each, n = 5 per arm. The `recipe` arm of the
  Discovery Experiment was left out.
- Every run writes a `daily` row: what stands at the end of the day (homes, beliefs, trust, people alive), the
  people's cumulative counters, daily mean and minimum air temperature, food left on bushes, and every death of the
  day with what was wearing the body down when it died (`genesis::harm_of`, the same function the body uses).
  Windows are taken from counters by difference.
- Windows: days 1–30 (the Discovery Experiment's span), 31–90, 91–180, 181–360. Mean ± sd over seeds;
  "established" means the paired 95 % CI (t, df = 4) excludes zero; anything else is not established.
- The lab's year is `season_days` = 30 days ("days from one spring to the next", `core/config.hpp`), so 360 days are
  12 lab years. The figure's bottom-right panel shows the 30-day temperature cycle; the coldest third of each year
  averages about 2.7 °C.
- Recording the daily rows does not change the simulation: `frozen` seed 1, 30 days, gives the same state hash as the
  Discovery Experiment run (16051428253852993967), and seed 7, 120 days, gives the hash of §6 of
  `genesis-first-ten.md` (11377829854142760084).

![Daily series, mean of 5 seeds per arm](img/genesis-longrun.svg)

## Results

### End state by window (mean ± sd, n = 5)

| Metric | Window | learning | frozen | nosocial |
|---|---|---|---|---|
| People alive (of 10) | end of 1–30 | 10.0 ± 0.0 | 9.6 ± 0.9 | 9.4 ± 1.3 |
| | end of 181–360 | 5.4 ± 2.1 | 5.4 ± 2.4 | 5.0 ± 1.9 |
| Sleeping under a built roof (share) | end of 1–30 | 0.44 ± 0.39 | 0.02 ± 0.04 | 0.80 ± 0.19 |
| | end of 181–360 | 0.56 ± 0.29 | 0.00 ± 0.00 | 0.52 ± 0.33 |
| Rain kept off at the sleeping spot | end of 1–30 | 0.70 ± 0.19 | 0.24 ± 0.11 | 0.86 ± 0.08 |
| | end of 181–360 | 0.70 ± 0.18 | 0.28 ± 0.09 | 0.69 ± 0.26 |
| Rain hours spent sheltered | 1–30 | 0.80 ± 0.07 | 0.38 ± 0.17 | 0.81 ± 0.06 |
| | 181–360 | 0.83 ± 0.08 | 0.54 ± 0.18 | 0.81 ± 0.04 |
| Mean \|belief − truth\| | end of 1–30 | 0.109 ± 0.006 | 0.284 ± 0.000 | 0.127 ± 0.009 |
| | end of 181–360 | 0.082 ± 0.010 | 0.284 ± 0.000 | 0.108 ± 0.010 |
| Mean trust in others | end of 1–30 | 0.783 ± 0.009 | 0.500 ± 0.000 | 0.000 ± 0.000 |
| | end of 181–360 | 0.761 ± 0.029 | 0.500 ± 0.000 | 0.000 ± 0.000 |
| Pieces standing | end of 1–30 | 38.4 ± 7.6 | 15.4 ± 4.0 | 47.8 ± 15.8 |
| | end of 181–360 | 18.0 ± 2.8 | 10.6 ± 7.1 | 20.6 ± 7.0 |
| Tests per day (whole lab) | 1–30 | 4.7 ± 0.7 | 86.2 ± 16.2 | 8.1 ± 0.6 |
| | 181–360 | 0.02 ± 0.03 | 52.2 ± 27.0 | 0.06 ± 0.04 |
| New verified discoveries | 1–30 | 338 ± 24 | 4.6 ± 1.8 | 222 ± 6 |
| | 181–360 | 6.4 ± 8.4 | 3.4 ± 2.8 | 5.8 ± 3.3 |

"End of" rows are the state on the window's last day; the others count what happened during the window. With half the people dead, a share such as "under a built roof" is over fewer people
late in the run.
Trust is the mean of each person's trust records. It stays at 0.50 in every `frozen` run (records are never
revised) and reads 0 in `nosocial` because nobody is ever told anything, so no record exists; in `learning` it eases from 0.78 to 0.76 (−0.023 [−0.057, +0.011], not established).

### Paired differences, learning − arm (95 % CI)

| Metric | Window | learning − frozen | learning − nosocial |
|---|---|---|---|
| Rain kept off at the sleeping spot | 1–30 | +0.46 [+0.27, +0.66] | −0.16 [−0.37, +0.05] |
| | 181–360 | +0.42 [+0.22, +0.62] | +0.01 [−0.41, +0.43] |
| Sleeping under a built roof | 1–30 | +0.42 [−0.06, +0.90] | −0.36 [−0.81, +0.09] |
| | 181–360 | +0.56 [+0.20, +0.92] | +0.04 [−0.48, +0.56] |
| Rain hours spent sheltered | 1–30 | +0.42 [+0.17, +0.67] | −0.02 [−0.05, +0.02] |
| | 181–360 | +0.29 [+0.04, +0.54] | +0.02 [−0.04, +0.08] |
| Mean \|belief − truth\| | 1–30 | −0.176 [−0.183, −0.169] | −0.018 [−0.025, −0.011] |
| | 181–360 | −0.203 [−0.214, −0.191] | −0.026 [−0.030, −0.022] |
| People alive | end of 181–360 | +0.0 [−2.3, +2.3] | +0.4 [−3.0, +3.8] |

### Deaths

| | learning | frozen | nosocial |
|---|---|---|---|
| Deaths in 360 days (of 50 people) | 23 | 23 | 25 |
| Per seed | 8, 3, 5, 3, 4 | 6, 2, 8, 3, 4 | 4, 3, 8, 5, 5 |
| Hunger at death, alone | 13 | 6 | 11 |
| Hunger and cold at death | 10 | 9 | 13 |
| Cold at death, alone | 0 | 8 | 1 |
| Deaths per lab year 1–12 | 0 7 6 3 0 1 2 3 1 0 0 0 | 2 10 0 4 0 1 1 3 0 2 0 0 | 3 8 0 4 2 1 1 4 2 0 0 0 |

- All 71 deaths fall between day 20 of a lab year and day 2 of the next: the cold third and the two days after it.
- Food never runs out: on the day of each death the bushes still held 608–843 pieces (about 930 at the end of day 1;
  the mean stock dips to about 660 each winter and refills). Before the first two deaths in `learning` seed 1 (day 58)
  eating fell from 39 to 29–31 pieces a day and failed acts rose from 24 to 92 a day as the daily mean air fell to
  about 1 °C. People starve next to food that is there.
- After day 271 nobody dies in any run: the populations settle at 5.0–5.4 on average.

### Deaths after the stripped-bush fix (PEND-154)

Cause, from a tick-by-tick trace of the two people who died on day 58 of `learning` seed 1: a person only checked a
bush's stock while it was in sight (6 cells). Out of sight, the nearest remembered bush counted as a source even if
they had just found it bare. In the cold, regrowth stops below 0 °C, so the bush next to home stays bare; the person
walked to it, failed "food not here", walked home to lie down out of the snow, and from home the bare bush was again
the nearest source: about fifteen round trips in a day while the stock elsewhere was 632 pieces. Now each person keeps
what they last saw of every cell (`Individual::stripped`, set by perception, saved in `lab.json` v2) and does not seek
a plant they last saw bare until they see it again. Nothing tells anyone to eat or to look further; the person only
remembers what they saw. Test: `GenesisLab.APlantSeenStrippedIsNotSoughtAgainOnceOutOfSight` (fails without the fix:
47 of 60 decisions go to the bare bush).

Same seeds, same days (`runs/genesis/longrun-pend154/longrun.json`; the previous exe reproduces the run above with
the same `state_hash` for `learning` seed 1):

| | learning | frozen | nosocial |
|---|---|---|---|
| Deaths in 360 days (of 50 people), before → after | 23 → 0 | 23 → 7 | 25 → 0 |
| Per seed after | 0, 0, 0, 0, 0 | 3, 0, 1, 3, 0 | 0, 0, 0, 0, 0 |
| Paired change per seed (95 % CI, n = 5) | −4.6 ± 2.6 | −3.2 ± 3.2 | −5.0 ± 2.3 |
| Hunger at death (alone or with cold) | 0 | 0 | 0 |

All three arms pooled: −4.27 deaths per seed and arm, 95 % CI [−5.48, −3.06], n = 15. The seven deaths left are all
cold alone, in `frozen`, whose shelter model never learns. Late window (days 181–360) after the fix: built roof at home
learning 1.00 ± 0.00, nosocial 0.90 ± 0.14, frozen 0.02 ± 0.04; rain kept off while lying down 0.85, 0.84 and 0.52.
The sections below describe the run before the fix.

## What changes after 30 days

1. **The learning advantage in shelter holds for twelve lab years.** Rain kept off at the sleeping spot: learning −
   frozen +0.46 in the first month, +0.42 in days 181–360; built roofs are established only late (+0.56), because
   frozen people stop sleeping under any built roof and learning people keep about half of them under one.
2. **Without talk the same shelter is reached, a little later.** `nosocial` builds more and covers more in the first
   month (not established) and ends level with `learning`. Its beliefs stay worse: +0.026 mean error late,
   established, with about 4 fewer known (matter, property) pairs per person.
3. **Beliefs keep improving slowly, then stop.** Learning error falls from 0.109 to 0.082 (−0.027 [−0.036, −0.017]
   from the first month to the last window); nearly flat after day 90 (0.083 at day 180, 0.082 at day 360).
4. **Exploration ends.** Tests fall from 4.7 a day to 0.02, telling from 43 a day to 0.4, teaching from 8.7 to 0; new
   discoveries per window from 338 to 6. By day 90 the learning lab has found about 480 of its final 505 ± 37
   discoveries (nosocial 249 ± 7, frozen 15 ± 3). Frozen people keep testing (52 a day late) because nothing they observe changes what they
   believe.
5. **Structures thin out.** Pieces standing in `learning` fall from 38 to 18 (−20 [−30, −11]), partly with fewer
   people; after the first month nearly every placement later collapses (collapses per placement 0.86 → 1.00), so
   what stands is a turnover, not an accumulation.
6. **Learning does not keep people alive.** Half of each arm dies, mostly of hunger in the cold third of the year,
   with the same count in `learning` and `frozen`. Shelter learned through beliefs does not reach eating.

## Limitations

- n = 5 seeds per arm; differences in survival and in built roofs vary a lot between seeds.
- A year of 30 days compresses seasons: a winter is 10 days, so hunger and cold come back every month.
- Cause at death is the body's state at the tick it died (hunger above 0.95, warmth below 0.2, thirst above 0.95);
  what led there (wrong choice, blocked access, staying put to keep warm) is not measured yet.
- Food on bushes counts the whole map; it does not say whether food was within reach of the person who starved.
- Python lint (`ruff`) was not run: ruff is not installed on this machine.

## Reproduce

```
python -I tools/genesis_longrun.py --exe build/genesis/apps/ase/ase.exe --out runs/genesis/longrun \
    --seeds 1,2,3,4,5 --days 360 --arms learning,frozen,nosocial --jobs 5 --svg docs/reports/img/genesis-longrun.svg
```

About 2.5 minutes on 5 processes; one 360-day run takes 58 ± 9 s (learning), 41 ± 6 s (frozen), 48 ± 11 s (nosocial). State hashes per run are in `longrun.json` (`final`).
