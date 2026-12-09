# Neuroscience and computational neuroscience

Sources: fleming2014, smith2022, conway2000, baddeley2000, bechara1994, dunn2006, gross1998, gottlieb2018, graziano2022.

## Established
- Metacognition can be measured: sensitivity (type-2 ROC, meta-d') separates confidence-accuracy match from bias and from
  first-order performance (fleming2014).
- Autobiographical memories are constructed on demand within a goal-controlled self-memory system, not replayed
  verbatim (conway2000, theory with behavioural and neuropsychological support).
- Patients with ventromedial prefrontal damage keep choosing disadvantageous options in the Iowa gambling task
  (bechara1994; small samples).
- Curiosity in humans and animals is associated with expected information gain and learning progress (gottlieb2018, review).

## Theory
- Self-memory system (conway2000), episodic buffer (baddeley2000), attention schema (graziano2022), emotion regulation
  process model (gross1998), active inference with expected free energy as a unified account of perception and action
  (smith2022 tutorial of the discrete formulation).
- Somatic marker hypothesis: bodily signals bias decisions (bechara1994 evidence). Contested: dunn2006 is the standard
  critical evaluation; its specific points were not extracted from the full text here.

## Hypothesis
- That the free-energy principle explains cognition in general. The tutorial is a method paper; the grand claim is often
  criticised as hard to falsify (general knowledge, not verified here).

## Cheap per-agent mechanisms
| Function | Implementation | Key |
|---|---|---|
| Calibrated confidence | Store confidence with each prediction, track Brier and a type-2 AUROC per domain by running sums | `metacognition_calibration` |
| Knowing what is unknown | Uncertainty per slot (place, person), information-gain bonus, abstain action | `knowing_unknowns` |
| Constructive memory | Event store with levels (event, day summary), reconstruct from summary plus cues, source tags | `autobiographical_memory`, `memory_provenance` |
| Epistemic value | Expected reduction of uncertainty for a hypothesis; discrete small-state active inference only for rare decisions | `hypothesis_testing` |
| Aversive monitor | Sum of negative-valence variables logged per agent for developer review | `aversive_state_monitoring` |
| Regulation | Select among a few strategies (avoid situation, redirect attention, reappraise, suppress response) as actions with costs | `reflection` |

## Criticisms and limits
- Metacognition methods assume signal-detection structure and enough trials per agent; short lives give noisy per-agent
  estimates, so report population-level calibration first.
- Active inference needs discrete small state spaces for exact inference; scaling is hard and the cost is far above a
  microsecond budget.
- Human neuroscience samples are small and task-specific; neural correlates are not mechanisms we copy.

## What NOT to claim
- That an agent "feels" fear, pain or emotion because a negative-valence variable exists.
- That a somatic-marker-like signal reproduces human decision making; the hypothesis is disputed.
- That confidence values are "awareness"; they are a prediction about one's own accuracy.
