# ADR 0013 — Psyche: self model, world model, metacognition and grounded reflection per agent

Status: accepted · Date: 2026-12-04

## Context
The owner briefs "Emergent Self-Awareness & Individual Cognition" and "Scientific Foundations, Cognitive Research &
Emergent Intelligence" (in `prompts/`) ask every individual to own a persistent cognition: a model of the world and of
itself, causal learning, curiosity, metacognition, hypotheses, an autobiography, theory of mind, inner speech and a
Reality Inquiry Experiment that tests whether questions about the nature of the world appear without being taught.
ADR 0012 already gives each agent a trainable value network; that network estimates value, it does not predict what
will happen, does not know what it does not know and keeps no account of its own life.

## Decision

### A separate subsystem, `src/psyche`
`PsycheSystem` (in `WorldState`, next to `BrainSystem`) holds one `Psyche` per agent. Off by default
(`psyche.enabled = false`): nothing is allocated, nothing is hashed or saved, and a run is bit-identical to one
without the subsystem. On, it is part of the snapshot and of `state_hash()`; from `kSnapshotVersion` 9 the whole
psyche is packed field by field in binary (`psyche_to_blob`, `src/psyche/persist.cpp`), and one field list per type
serves both writing and reading.

It reads the engine only through the event feed (`SimEvent`) and the decision hooks; it never edits world rules.
Its only influence on behaviour is a bounded bias on the options the neural brain scores (`psyche.bias_scale`), so
with `brain.enabled = false` it observes and learns but does not steer, and intrinsic reward reaches the network only
through `mind_reward(…Drive::Knowledge…)` (ADR 0012 keeps rewards in one place).

### Mechanisms (each with state, tests and a metric in `metrics.psyche`)
| Mechanism | State | What it does | Source idea |
|---|---|---|---|
| World model | `WorldModel` per action | Beta prior with forgetting (0.98) whose mean, for an action seldom tried, is the agent's own overall success rate; logistic weights on 15 centred context features learning only the residual; amount head | predictive processing, Bayesian learning |
| Metacognition | `Calibration`, predictions, `known_unknown` | online Platt calibration; Brier, ECE; error when "I do not know" vs "I know"; strategy review after confident failures | Fleming & Lau; Nelson & Narens |
| Self model | `SelfModel` | believed competence per action vs actual recent outcomes; contradictions trigger belief revision | Metzinger (functional only) |
| Curiosity | `DomainProgress` × 4 domains | learning progress over 32 errors, 2-standard-error gate against unlearnable noise | Oudeyer & Kaplan; Schmidhuber |
| Hypotheses | `Hypothesis` | conditional regularities proposed from the agent's own surprises (conditions: time of day, needs, crowd, solitude, trusted partner, resource); prequential evidence; Beta posterior of the difference; Supported / Refuted / Abandoned / Untestable. They explain; with `psyche.belief_weight` > 0 a supported one also moves the options it applies to by weight · confidence · (conditional − pooled success) | Gopnik; scientific reasoning |
| Autobiography | `LifeEvent`, `Chapter` | provenance Lived / Told / Inferred / Imagined / Reflected; chapters at life transitions; cap 256, least important forgotten; questions 64, hypotheses 32, goals 16, settled ones forgotten first, language ones never | Conway; McAdams |
| Theory of mind | `OtherModel` | cooperation estimate, predicted next action, places told → attributed false beliefs, reliability of what was heard | Premack & Woodruff; Baker et al. |
| Imagination | `Imagined` | counterfactual alternatives scored by the agent's own world model after a failure; regret bias; checked later | Byrne |
| Goals | `Goal` | self-set Master / Investigate / Bond / Explore / Provide with progress | — |
| Workspace (optional) | `WorkspaceContent` | salience competition, losers damped; attention schema predicts own attention | Baars; Graziano |
| Reflection (optional) | `Reflection` | inner speech through the shared local LLM, budgeted, see below | Vygotsky; Fernyhough |
| Aversive monitor | counters | needs > 85 or stress × frustration > 0.8 for `aversive_days`; `aversive_stop_fraction` halts the run | ethics of artificial suffering |

### Three knowledge spaces
- **Developer**: this repository, `research/`, the papers (Bostrom 2003 included), engine truth.
- **Objective world**: `WorldState`, what the engine validates.
- **Individual**: what one agent perceived, was told, inferred, imagined or reflected, each with provenance.
Nothing flows from the developer space into the individual space. Engine truth (`truth_window`) is used only to score
the agent's predictions and is never read by its decisions.

### Reflection and epistemic isolation
- The prompt is built only from the agent's own state, in in-world words: who I am, what I remember (cited by id),
  beliefs about myself, what I do not understand, what I have noticed, people, earlier thoughts, right now. Puzzles
  and guesses are given as facts (counts, when it failed, the source memory id), not as ready-made sentences, which
  the model returned as its own question (`psyche.reflection_prompt`, `phrased` kept as the control); earlier
  thoughts are shown without their citations, so every id in the prompt is one it lists. The system prompt
  and the schema never mention simulation, computers, models, JSON, games or observers, and contain no example of
  anyone discovering their world is artificial.
- Output is validated: every citation must be an id the prompt gave, else the reflection is rejected; a contamination
  lexicon flags out-of-world words; a question that repeats an open reflected question is not added again; novelty of
  the question and hypothesis against the prompt's own lines is measured (`question_novelty`) so echoes of the prompt
  are visible.
- A reflection never becomes a lived memory: it enters the autobiography as `Reflected`, a hypothesis from language
  starts `Untestable` until the world model can test it, and no reward is given for any topic.
- Topic categories (origin, death, artificial_world, …) are a developer-side classifier for metrics only.

### What this is not
No mechanism here measures or claims consciousness, experience or self-awareness; there is no "consciousness
percentage". The metrics are functional: calibration, prediction error, competence error, hypothesis gain.

## Consequences
- Cost scales with agents × options per decision (context features + a 16-weight dot product per option). Measured
  with `ase bench-psyche` (`docs/reports/psyche-scale.md`): 6.0%, 7.5% and 8.7% of the tick at 10, 100 and 1,000
  agents; memory 18–27 kB per person, bounded by the caps. A snapshot of 1,000 people with psyche is 35 MB and
  takes 0.16–0.23 s, 9–11% of a simulated day; packing the psyche alone is 2–3% of the day.
- LLM reflections are not deterministic; each answer is recorded in `history.db` and `ase replay` serves it back,
  so a run with reflection replays to the same `state_hash` (ADR 0005, amendment "language reflections").
- Every claim about the Reality Inquiry Experiment cites `runs/inquiry2/*/summary.json` via
  `tools/summarize_inquiry.py` and `docs/reports/reality-inquiry.md`.
