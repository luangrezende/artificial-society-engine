# ADR 0012 — Individual brain: motives, digital genome and one trainable network per agent

Status: accepted · Date: 2026-12-04

## Context
The owner redirected the project from "an engine that simulates a village" to a Civilization Engine whose society is
a consequence of individuals that develop through what they live (prompts `CIVILIZATION ENGINE.md` and "Individual
Brain & Digital Life"). Before this ADR an agent's behaviour came from three places: hand-written utility scores
(instincts), a per-action running average of a single scalar reward (`StrategyStat`), and, in Hybrid and Pure LLM
modes, a shared LLM. Nothing in an agent had trainable parameters, every agent valued outcomes on the same scale,
and personality was the only individual difference, fixed at birth.

## Decision

### Separate concepts, separate state
| Concept | Where | Changes by |
|---|---|---|
| Predispositions (genome) | `Genome`: temperament, plasticity, learning rate, exploration, reward sensitivity | inheritance + mutation only |
| Personality traits | `Population::personality` (starts as the genome's temperament) | not yet (pending, see ROADMAP) |
| Motivational weights | `Motives::weight`, 8 drives | experience salience, set-point relaxation, trusted conversation, upbringing |
| Rewards received | `RewardVector` per outcome, `Motives::received` EMA | the engine, from what actually happened |
| Expected value | the agent's network, `Q(state, option)` | TD learning on its own transitions |
| Observed value | `BrainStats::reward_ema`, `StrategyStat` | outcomes |
| Neural weights | `BrainSystem` arena, one block per agent | SGD on that agent's transitions only |

Memory (episodic, places, strategy statistics) is not neural training and is not counted as such.

### Drives and rewards
Eight drives the engine can actually produce consequences for: survival, comfort, wealth, knowledge, belonging,
family, altruism, achievement. Outcomes carry a reward vector; an agent's utility is `Σ w_d r_d / 0.5`, so the same
gift is worth a lot to an altruist and less than nothing to someone who weights wealth. There is no global reward.
Weights are normalised to mean 0.5, clamped to `[min_weight, max_weight]` and change at most `max_daily_change` per
drive per simulated day; every day is sampled into a bounded history. `motivation.body_weight` (default 0) adds the
survival reward again with one weight for everyone (`lived_utility`); measured to lower survival when learned
(it amplifies the learner's context-free bias), so it stays off.

### Network
Per agent: `Q(x) = w2 · relu(W1 x + b1) + b2` with `x` = 47 state features (needs, health, emotions, inventory,
time, social context, gatherable resources, known food and water places and the nearest of each, own motive
weights, life stage) + one option feature per action type plus resource, target trust and affinity
(`kActionFeatures`). Parameters = (`kBrainInputs` + 2)·H + 1; with 24 action types that is 82·H + 1: 12 → 985,
122 → 10,005, 1,219 → 99,959 (test `Brain.ParameterCountScalesWithHiddenUnits` derives H from the inputs).
- Weights live in one contiguous arena (`agents × params`), initialised reproducibly from `(world seed, agent id)`;
  the initial weights are regenerated on demand to measure drift instead of being stored.
- All options of one decision are evaluated as a batch: the state half of the first layer once, then only the
  non-zero option features. Batching never shares weights between agents.
- Choice: `score = instinct + motive_bias + influence · Q`, sampled from a softmax at the genome's exploration
  temperature. Instincts are the existing utility scores: founders start with working survival behaviour, and the
  network learns what to add, so a fresh brain is neither empty nor a pretrained mind.
- Learning: a transition opens when a decision is applied and collects personal utility until the agent's next
  decision, where it closes with an expected-SARSA target `r − ρ·Δt + γ(Δt) · Σ π(o)·Q(o)` (or `r − ρ·Δt` at a
  death from hunger or thirst). `π` is the agent's own softmax policy, `γ(Δt) = 2^(−Δt / half_life_hours)` discounts
  by simulated time, and `ρ` is the agent's own running reward rate per hour (average-reward centring). Hunger and
  thirst enter as potential-based shaping with the same `γ`. Deaths from old age drop the open transition. One SGD
  step on the transition plus one replayed step from a small per-agent buffer; TD error and weights are clipped. Step
  size = genome learning rate × life-stage plasticity (children learn fastest).
- Why this target (PEND-012, `docs/reports/pend012-learning-vs-survival.md`): a per-decision discount gave a horizon
  of a few hours while starving takes days; `max Q` over a dozen noisy options inflated values (overestimation);
  rewards are almost always positive, so uncentred values grew for whatever was chosen often; and the state did not
  show what exploring finds. Each was measured on 60 paired seeds and is covered by a unit test.
- Off-policy: when the LLM chooses (Hybrid), the agent's own network still learns from the outcome.
- Lessons across lives (PEND-015): when someone dies of hunger or thirst, everyone who knew them trains their own
  network once on the dead person's last situation, with their own motive weights and their own forfeited reward rate
  (`brain.vicarious`); a child's network moves toward each living parent's valuation of the child's own choices
  (`brain.teaching`); the genome carries `learning_trust`, which scales `brain.influence`, so reliance on learning is
  heritable and open to selection. Measured effect so far: none (`docs/reports/pend015-lessons-across-lives.md`).
- `brain.action_heads` (default off) gives each action type its own output on the shared hidden features
  (parameters = `kBrainInputs`·H + H + `kActionCount`·(H + 1)); measured to cost more survival, because a more capable learner pursues the
  agent's own values better.
- `brain.learning = false` freezes every network at its initial weights: the control condition.

### LLM role (architecture B first)
The shared LLM keeps doing language and deliberation for important decisions; the individual network handles
routine decisions and learns from every outcome. Per-agent LoRA adapters (architecture C) wait for evidence that
they add something the network cannot.

## Consequences
- Measured cost: `ase bench-brain` (1,000 agents, 12 options, one thread), numbers in
  `benchmarks/results/bench-brain.json`. At 10^6 agents even the ~1k-parameter brain needs several GB: massive runs
  need brain levels of detail.
- Snapshot and `state_hash()` carry genome, motives, histories and the whole arena.
- Unit evidence: `tests/unit/test_brain.cpp` (a learning brain finds the paying option, a frozen one stays at
  chance), `tests/unit/test_motivation.cpp`.
- Instincts still encode human-designed need responses; their weight against the network (`brain.influence`,
  default 0.25 from the PEND-012 sweep) is an experimental variable, not a claim that the network alone could keep
  agents alive.
- Measured on 60 paired seeds, individual learning still costs survival against frozen networks in GENESIS, the
  established village and over 120 days (`docs/reports/pend012-learning-vs-survival.md`). Learning is real, but what
  a lifetime can learn from personal utility does not beat inherited instincts; the dead cannot learn from their
  own death.
