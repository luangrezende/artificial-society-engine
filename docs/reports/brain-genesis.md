# Individual brains in GENESIS — first measurement

Superseded by [pend012-learning-vs-survival.md](pend012-learning-vs-survival.md): 60 paired seeds, fixed learner,
confidence intervals. Kept as the record of the first run (`runs/mind2`, old learner, old defaults).

Date: 2026-12-04 · Engine: build with ADR 0012 · Baseline cognition (no LLM) · CPU only.

## Question
Do agents with their own trainable network (ADR 0012) learn, and does that learning change what happens to them,
compared with frozen networks and with instincts alone?

## Setup
- Configs: `experiments/11a`–`11e` (10 founders, 64×64 world, 40 days via `--days 40`, seeds 1–8).
  - 11a GENESIS, networks learning (homeostatic reward on) · 11b GENESIS, networks frozen at birth ·
    11c GENESIS, no network (instincts + strategy averages) · 11d established village (control with initial
    structures), learning · 11e GENESIS, learning without the homeostatic reward.
- Command: `scripts/run_experiments.ps1 -Seeds 1,2,3,4,5,6,7,8 -Filter '11*' -Days 40 -RunsDir runs/mind2`.
- Every number below is mean ± sd over the 8 `runs/mind2/*/seed-*/summary.json` (`metrics.mind`, `metrics.counters`).
  Conservation held in all 40 runs.

## Results (day 40)
| Condition | Alive | Births | Starvation deaths | Help given | Mean weight drift (L2) | Updates/agent | mean \|TD\| |
|---|---|---|---|---|---|---|---|
| 11a GENESIS learning | 3.6 ± 3.1 | 1.9 ± 2.2 | 6.8 ± 2.5 | 6.6 ± 5.7 | 1.85 ± 0.76 | 1,966 | 0.24 |
| 11e GENESIS learning, no homeostatic reward | 3.8 ± 2.9 | 2.5 ± 2.6 | 7.4 ± 1.6 | 7.1 ± 4.6 | 1.56 ± 0.64 | 1,647 | 0.22 |
| 11b GENESIS frozen | 6.6 ± 3.0 | 3.4 ± 2.7 | 6.0 ± 2.0 | 8.9 ± 7.6 | 0 | 0 | — |
| 11c GENESIS instincts only | 3.8 ± 3.5 | 1.5 ± 2.1 | 6.5 ± 2.8 | 2.9 ± 4.5 | — | — | — |
| 11d village learning | 12.5 ± 6.1 | 11.8 ± 6.0 | 6.8 ± 2.7 | 24.3 ± 10.6 | 1.73 ± 0.71 | 1,791 | 0.24 |

## What the runs show
- **Learning is real and measurable**: every learning network moved away from its regenerated initial weights
  (L2 drift ≈ 1.6–1.9 after ~1,700–2,000 updates); frozen networks stayed at exactly 0. Unit evidence that the
  mechanism can learn a paying option: `Brain.LearningBrainFindsTheOptionThatPaysAndFrozenBrainDoesNot`.
- **Learning did not improve survival in 40 days.** Learning, ablated and instinct-only GENESIS runs end with ~3.7
  of ~10–13 people alive. Frozen networks ended with more people alive (6.6), but with n = 8 and sd ≈ 3 the
  difference is not established; a plausible cause is the extra randomness of softmax sampling over noisy frozen
  values, not learning. No claim is made either way.
- The homeostatic reward (hunger and thirst relief between decisions) made no measurable difference here.
- **Initial structure dominates**: the established village keeps 12.5 alive and has 11.8 births against ~2 in
  GENESIS. Starting with houses, a storehouse, a well and known places matters more than anything the brains
  learned in 40 days.
- Motive weights moved far from their set points (mean L1 distance ≈ 1.9 over 8 drives, ≈ 0.24 per drive): the
  experience-salience rate dominates the relaxation rate. This is a calibration question, not yet a finding.
- Runs are deterministic: 11e reproduces the earlier homeostatic-free 11a run exactly (same `state_hash`).

## Limits
Ten founders, 40 days, one map size, 8 seeds: small samples with large variance. Instincts are hand-written; the
network's `influence` (0.5), discount (0.7) and learning rates were not tuned. Credit assignment spans one
decision-to-decision transition. Nothing here is a statement about people.

## Next measurements
Registered in `PENDENCIAS.md` (PEND-012): influence and discount sweep, 30+ seeds, per-action preference shift of
learning vs frozen agents, longer horizons and generations, and the salience/relaxation calibration.
