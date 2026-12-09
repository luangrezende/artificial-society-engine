# Reinforcement learning, curiosity and world models

Sources: suttonbarto2018, pathak2017 (ICM), burda2018, oudeyer2007typology, oudeyer2007iac, schmidhuber2010, gottlieb2018,
haber2018, ha2018, hafner2025 (DreamerV3), rabinowitz2018, smith2022.

## Established
- TD learning, Q-learning, function approximation and Dyna-style planning are textbook methods (suttonbarto2018); the
  per-agent Q-network of ADR 0012 sits here.
- Prediction-error curiosity works in many environments without extrinsic reward (pathak2017, ICML 2017; burda2018 preprint
  across many environments), and the feature space matters.
- Its known failure: in stochastic setups an unpredictable-by-nature source keeps paying reward (the "noisy TV" problem). The
  burda2018 abstract states limits of prediction-based rewards in stochastic setups.
- A learned world model enables training in imagination (ha2018; hafner2025, Nature 2025, one configuration across many
  domains). Compute per agent is far above our budget.

## Theory
- Intrinsic motivation typology: knowledge-based (prediction, novelty) versus competence-based (oudeyer2007typology).
- Learning progress as reward: the decrease of prediction error over a region (oudeyer2007iac). Compression progress as a
  formal generalisation (schmidhuber2010). Link to neuroscience: gottlieb2018.
- Self-model that predicts the world model's errors (haber2018, NeurIPS 2018): the agent seeks situations that challenge its
  model while avoiding unlearnable ones.

## Hypothesis
- That learning-progress rewards give human-like curiosity in a society simulator. Plausible, untested here.

## Cheap per-agent mechanisms
| Mechanism | Cost | Key |
|---|---|---|
| Error EMA per (coarse context cell, action) from a tiny forward model; reward = EMA(window t-w) minus EMA(now) | few floats per cell; O(1) update | `curiosity_learning_progress` |
| Visit-count novelty with decay | one counter | `novelty` |
| 1-3 step Dyna rollouts on the agent's own model for ranking options | N small matrix ops per decision | `imagination_counterfactual` |
| Self-model of error: predict own forward-model error per cell | one regressor per cell | `self_model` |
| ToMnet-like observer, reduced to tabular beliefs about others | per known other | `theory_of_mind` |

Noisy-TV control experiment: add a random-outcome cell; raw-error curiosity should over-visit it, learning progress should
not. Report visit share per cell against the learnable cells.

## Criticisms and limits
- Prediction-error curiosity is attracted to irreducible noise (above). Learning progress is noisy to estimate and needs a
  region partition.
- DreamerV3 and ICM were run on game and robotics benchmarks, not societies. The ICM repo license is NOASSERTION per GitHub.
- ToMnet (rabinowitz2018, ICML 2018) was shown on tiny gridworlds; predicting behaviour is not evidence of representing
  mental states (general critique, not verified here).
- Credit assignment in this engine is one transition long (COGNITIVE_MODEL.md); curiosity rewards that arrive late are diluted.
- Intrinsic reward can crowd out extrinsic goals if not bounded.

## What NOT to claim
- That intrinsic reward "is" curiosity as felt by humans.
- That world-model learning gives understanding of the world; it gives predictions in a feature space.
- That a curiosity result is valid without the noisy-TV control and a no-curiosity control.
