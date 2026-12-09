# Why frozen networks outlive instincts only (PEND-016)

Date: 2026-12-04 · Baseline cognition (no LLM) · CPU only · tool: `tools/brain_sweep.py` (paired seeds, 95% CI).

## Question
PEND-012 found that agents with frozen networks survive far better than agents on instincts only (GENESIS Δ alive
+4.2, village +10). Both start from the same hand-written instinct options and the same motive bias. Which difference
explains it?

| | Instincts only (`utility_decide`) | Frozen network (`choose`) |
|---|---|---|
| Strategy statistics (+0.2 × per-action payoff EMA, `memory.learn`) | yes | no |
| Uniform noise `(u − 0.5)(0.05 + 0.2 impulsivity)` | yes | no |
| Pick | best score | softmax at the genome's `exploration` temperature |
| Frozen random network term `influence × Q` | no | yes |

## Method
`cognition.utility` (`src/core/config.hpp`) makes each part of the instinct-only policy switchable: `sampling`
(`best` or `softmax` at the genome's temperature), `strategy_weight` (0.2) and `noise` (1.0). The defaults reproduce
the old policy exactly: `state_hash` unchanged on `05c-mode-baseline`, `11c-genesis-instinct-only` and
`11a-genesis-brain-learning` (seed 3, 5 days). Tests: `ObservationTest.SoftmaxChoiceSpreadsOverOptionsAtTheGenomesTemperature`,
`ObservationTest.StrategyWeightDecidesHowMuchPastPayoffCounts`. A frozen network with `brain.influence = 0` removes the
random network term. Specs `experiments/sweeps/pend016-decompose.json` (GENESIS, 60 seeds) and
`pend016-decompose-village.json` (established village, 40 seeds), 40 days, reference instinct-only.

## Results
| Variant | GENESIS alive | Δ alive | Village alive | Δ alive | Village Δ need deaths |
|---|---|---|---|---|---|
| instincts only (default) | 2.65 ± 0.84 | — | 14.47 ± 2.12 | — | — |
| no strategy statistics | 4.70 | +2.05 ± 1.21 | 22.80 | +8.32 ± 2.38 | −5.40 ± 1.57 |
| no noise | 2.87 | +0.22 ± 0.91 | 15.75 | +1.27 ± 1.78 | −0.65 ± 1.41 |
| neither (best score) | 4.53 | +1.88 ± 1.03 | 21.27 | +6.80 ± 2.55 | −4.97 ± 1.59 |
| softmax, neither | 5.68 | +3.03 ± 1.28 | 26.52 | +12.05 ± 3.13 | −6.17 ± 1.60 |
| softmax with strategy statistics | 2.83 | +0.18 ± 0.89 | 15.12 | +0.65 ± 2.22 | −0.07 ± 1.72 |
| frozen network, influence 0 | 5.45 | +2.80 ± 1.13 | 27.60 | +13.12 ± 3.05 | −6.03 ± 1.54 |
| frozen network | 6.07 | +3.42 ± 1.03 | 26.60 | +12.12 ± 3.19 | −5.92 ± 1.60 |

Paired contrasts for each part (variant − variant, same seeds):
| Part | GENESIS Δ alive | Village Δ alive | Village Δ need deaths |
|---|---|---|---|
| Strategy statistics (softmax with − without) | −2.85 ± 1.38 | −11.40 ± 3.06 | +6.10 ± 1.62 |
| Softmax instead of best score (no strategy, no noise) | +1.15 ± 1.24 | +5.25 ± 2.19 | −1.20 ± 1.00 |
| Frozen random network term (frozen − influence 0) | +0.62 ± 1.04 | −1.00 ± 2.62 | +0.10 ± 0.66 |
| Same policy through the brain path (influence 0 − softmax instinct) | −0.23 ± 1.46 | +1.07 ± 2.50 | +0.15 ± 0.63 |
| Noise (none − default) | +0.22 ± 0.91 | +1.27 ± 1.78 | −0.65 ± 1.41 |

## Findings
1. **Strategy statistics cost the most lives.** They add a per-action bonus from the running average of what each
   action paid, with no context. Sleep always succeeds and pays comfort, so instinct-only agents sleep 0.35 of the
   time (0.28 without the statistic) and explore 0.06 (0.13 without it); under softmax the statistic raises sleep
   from 0.18 to 0.23 and cuts exploring from 0.15 to 0.08 (GENESIS action shares). This is the same
   context-free action bias that the per-agent networks learn (PEND-012, cause 3), here in a hand-written statistic.
2. **Softmax sampling helps on its own** where the population lives longer (village +5.25 ± 2.19 alive; GENESIS
   +1.15 ± 1.24, same sign, not established). Sampling keeps second-best options such as exploring alive.
3. **The frozen random network adds nothing** measurable, and the brain path with influence 0 matches the
   softmax instinct policy, so the comparison is clean. Noise has no established effect.

The PEND-016 hypothesis ("the softmax sampling, not any learning, is what helps") was half right: softmax helps, but
most of the gap is the strategy statistic hurting the instinct-only policy.

## The decision and what it changes
The owner chose the new default (`docs/DECISIONS.md`): softmax at the genome's temperature, no strategy statistic, no
noise. On the control experiment 05c (Baseline, 30 people, 3 days, 30 paired seeds, `pend016-05c`, same binary with
the old choice as overrides):
| Metric | Old choice | New choice | Paired diff |
|---|---|---|---|
| Alive | 32.37 | 32.27 | −0.10 ± 0.57 |
| Decisions applied | 2953 | 2412 | −542 ± 34 |
| Discoveries | 7234 | 9328 | +2095 ± 507 |
| Trades proposed | 0.30 | 4.40 | +4.10 ± 1.19 |
| Talks | 131 | 111 | −19.4 ± 4.1 |
| Mean hunger / thirst | 23.0 / 24.4 | 28.5 / 30.4 | +5.4 ± 1.3 / +6.0 ± 1.5 |
| Mean happiness | 0.81 | 0.78 | −0.04 ± 0.01 |

Within three days nobody dies either way; people explore twice as much (0.12 → 0.20 of actions) and sleep less
(0.36 → 0.20), and they carry more hunger and thirst while they do. The survival gain shows over 40 days (tables
above), not in a short run.

Experiments 01–10 were rerun with the new default into `runs/pend016/` (3 seeds each). Their earlier runs in `runs/0*`
date from before the brain, Phase 6 and roads entered the engine, so the difference between the two sets is the whole
day's engine change, not this decision (01 seed 1 makes 2.8× more decisions, while the same-binary A/B above shows the
new choice making fewer). The causal effect of this decision is the paired sweeps.

## Limits
Ten founders, 40 days, Baseline cognition only. The strategy statistic also sits in the Hybrid policy's routine
decisions (`utility_decide` serves non-LLM decisions there), so experiments 01–10 carry it; their LLM decisions are
not affected by `cognition.utility`.
