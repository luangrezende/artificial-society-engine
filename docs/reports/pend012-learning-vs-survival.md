# Individual learning vs survival (PEND-012)

Date: 2026-12-04 · Baseline cognition (no LLM) · CPU only · tool: `tools/brain_sweep.py`.

## Question
Does each agent's own trainable network (ADR 0012) change how well people survive, against the same networks frozen
at birth and against instincts alone? Acceptance: the effect estimated with a confidence interval, with its cause.

## Method
- Paired seeds: every variant of a sweep runs seeds 1–60 with the same config apart from the listed overrides, so a
  seed gives the same map and founders in every variant. Each table reports mean ± 95% CI half-width over seeds, and
  the paired difference against the reference (`frozen`) per seed.
- Metrics from `summary.json`: `alive` at the end (includes births), `need_deaths` (deaths minus old-age deaths),
  `founder_days` (mean days lived by the 10 founders, capped by the horizon), `person_days` (all people), weight
  drift, and the share of each begun action (`metrics.mind.actions_begun`).
- Specs in `experiments/sweeps/pend012-*.json`; results and `report.md` per sweep in `runs/sweeps/<spec>/`.
  Conservation held in every run (the tool refuses a summary without it).
- Code changed between sweeps; each sweep is self-consistent (one binary). Two sweeps that ran on a stale binary
  because another session's file did not compile were moved to `runs/_superseded/` and are not used.

## Result with the shipped defaults (`pend012-final`, GENESIS, 40 days)
| Variant | Alive | Need deaths | Founder days | Person-days | Drift |
|---|---|---|---|---|---|
| frozen | 7.20 ± 1.71 | 6.25 ± 0.73 | 17.54 ± 2.51 | 261.3 ± 46.2 | 0 |
| learning | 3.68 ± 0.87 | 7.67 ± 0.66 | 15.35 ± 2.24 | 196.5 ± 32.6 | 2.46 ± 0.38 |
| instincts only | 2.98 ± 0.84 | 7.60 ± 0.56 | 14.62 ± 2.24 | 179.0 ± 32.0 | — |

**Effect of learning (learning − frozen, paired, n = 60): alive −3.52 ± 1.41, need deaths +1.42 ± 0.70, founder
days −2.19 ± 1.82, person-days −64.8 ± 33.9.** The effect is negative and established for alive, need deaths and
person-days; for founder days the interval does not exclude zero.

The same direction holds in the control scenario and over generations:
| Sweep | Δ alive | Δ need deaths | Δ person-days |
|---|---|---|---|
| Established village, 40 days (`pend012-village`, same settings) | −12.68 ± 2.10 | +8.07 ± 1.03 | −198.6 ± 40.9 |
| GENESIS, 120 days (`pend012-generations`) | −5.00 ± 2.32 | +2.45 ± 1.15 | −410.9 ± 155.0 |

## What was wrong, and what was fixed
The first measurement (`pend012-baseline`, the original ADR 0012 learner) gave Δ alive −3.22 ± 1.18 and Δ need
deaths +1.97 ± 0.64. Learning agents almost stopped exploring (explore share 0.142 → 0.050) and drank, gathered and
traded more. Each hypothesis below was tested on 60 paired seeds; the ones that were real defects are fixed and unit
tested (`tests/unit/test_brain.cpp`, `tests/simulation/test_mind.cpp`).

| Hypothesis | Test | Finding | Change |
|---|---|---|---|
| Horizon too short: γ = 0.7 per decision, ~17 decisions a day, so a few hours; starving takes days | `pend012-horizon` (half-life 3–72 h) | A longer horizon alone made things worse (Δ alive −4.8 to −5.4): values grew to several units and swamped the instincts | Discount by simulated time, `brain.half_life_hours` (kept) |
| Values inflated by `max Q` over ~12 noisy options (overestimation) | `pend012-target` | Expected-SARSA target under the agent's own policy: alive 1.02 → 1.78 at the same settings | `Σ π·Q` target; `brain.max_target` keeps the old one for comparison |
| Rewards are almost always positive, so whatever is chosen often gains value | `pend012-centered` | Centring on the agent's own reward rate helped a little at short horizons; not enough alone | Average-reward centring, `brain.average_reward` |
| Old-age deaths were taught as consequences of the last choice | unit test | A choice cannot avoid old age | The open transition is dropped |
| Death should cost the reward rate it forfeits | `pend012-lifevalue` | **Identical outcomes on all 60 seeds**: the network that learns from a death belongs to the person who died and is never used again | Removed (no effect) |
| The state cannot show what exploring produces | `pend012-places` | Known food and water places now in the state; explore share still collapses | 5 state features (kept) |
| The network learns personal utility, not survival | `pend012-reward` (diagnostic `brain.survival_reward_only`) | Learning only the survival part halves the excess need deaths (+1.68 → +0.78) but is still worse than frozen | Diagnostic only: agents keep their own values |
| The learned value is too strong against instincts | influence 0.25 vs 0.5 in every sweep | Monotone: less influence, less harm | Default influence 0.5 → 0.25, half-life 72 h |

## Causes of the remaining negative effect
1. **What is learned is personal utility.** Survival is one of eight drives; sleeping, talking and trading pay
   sooner and more reliably than exploring. About half of the excess need deaths disappear when the network learns
   only survival rewards (`pend012-reward`).
2. **A life cannot learn from its own death.** The decisive lesson about starving arrives when the learner is gone
   (`pend012-lifevalue`: no outcome changed). Within one lifetime only hunger and thirst signals can teach.
3. **Context-free action biases from little data.** In 40 days a network sees ~1,000–2,500 transitions. It learns
   that drinking pays (drink share 0.153 → 0.195–0.265) faster than it learns when it pays, and a hand-built instinct
   that already knew when gets a bias that does not depend on the situation. Exploration, whose payoff is delayed and
   spread over later actions, keeps losing (0.141 → 0.054).

## Side finding
Frozen networks beat instincts only in every scenario (GENESIS Δ alive +4.22 ± 1.57 for frozen vs instincts). With
frozen networks the choice is a softmax over instincts at the genome's temperature; instincts only uses the
deterministic best score plus strategy statistics and noise. Not learning, then. PEND-016 measured the parts: the
strategy statistic hurts the instinct-only policy most, and softmax sampling helps on its own
(`docs/reports/pend016-instinct-choice.md`); the instinct policy now samples without the statistic.

## Limits
Ten founders, one map size, Baseline cognition only. Instincts are hand-written and already tuned for survival, so
any learned deviation is measured against a strong prior. Nothing here is a statement about people.

## Reproduce
Summaries already on disk are reused; after an engine change use a new spec name or `"out"` folder.
```
python -I tools/brain_sweep.py experiments/sweeps/pend012-final.json --jobs 6
```
