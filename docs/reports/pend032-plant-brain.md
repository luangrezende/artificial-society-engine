# Planting and the per-agent brain (PEND-032, brain side)

Date: 2026-12-05 · Baseline cognition (no LLM) · CPU only · tool: `tools/brain_sweep.py`.

## Question
PEND-032 added `Plant` as an action (owner decision: agriculture emerges from the inhabitants). Does having the
option change survival for people with frozen networks, learning networks and instincts only, in small worlds that
are not food-limited?

## Method
Two binaries from the same tree: `build/plant` (with `Plant`) and a control copy whose only change is the removed
affordance line `if (inv[idx(Resource::Food)] > 0 && o.can_plant_here) add(ActionType::Plant);` in
`src/cognition/observation.cpp` (the control plants 0 times; 05c seed 1 with planting: 9 `plant` actions). Same
specs per arm (`experiments/sweeps/pend032-{genesis,village}-{plant,noplant}.json`): GENESIS (11a, 10 founders, 60
seeds) and established village (11d, 40 seeds), 40 days. Diff = with planting − without, paired by seed, mean ±
95% CI half-width. Conservation held in every run.

## Results
| Scenario | Policy | Plant actions | Δ alive | Δ need deaths | Δ person-days |
|---|---|---|---|---|---|
| GENESIS | frozen network | 6.1 | −0.70 ± 0.96 | −0.17 ± 0.51 | −19.9 ± 26.6 |
| GENESIS | learning network | 1.4 | +0.62 ± 0.84 | −0.40 ± 0.67 | +13.3 ± 22.5 |
| GENESIS | instincts only | 5.3 | −0.08 ± 1.37 | −0.18 ± 0.93 | −6.5 ± 40.9 |
| Village | frozen network | 23.2 | +1.93 ± 2.38 | −0.40 ± 0.51 | +35.5 ± 37.9 |
| Village | learning network | 8.5 | **+3.60 ± 1.51** | **−2.73 ± 1.45** | **+64.2 ± 36.4** |
| Village | instincts only | 23.7 | +1.38 ± 2.02 | −0.47 ± 0.52 | +16.6 ± 32.0 |

## Findings
- Everyone uses the new action; with instincts or frozen networks people plant 5–24 times per run.
- In these small worlds food is not the limit (PEND-032's shortage starts above ~400 people), so for instincts and
  frozen networks the effect is not established.
- Learning networks gain in the village (alive +3.6, need deaths −2.7, both established) while planting less than
  the others. Learning networks are the ones that starve in the village (control arm: 9.5 need deaths vs 1.0
  frozen, as in PEND-015),
  so they are the ones a food source helps; the action changes what they can fall back on, not only what they do.
- Learning still costs survival against frozen networks with planting (village alive 14.6 vs 27.9); PEND-015's
  result stands.

## Limits
10 founders, 40 days, Baseline cognition; the food-limited regime (≥ 400 people) is measured by the PEND-032 owner
session. Instinct-only here is the PEND-016 default (softmax, no strategy statistic).
