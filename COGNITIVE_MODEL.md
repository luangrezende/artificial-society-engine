# Cognitive model

How one agent goes from perception to learning. Decisions: ADR 0002 (cognition contract), 0004 (constrained
decisions), 0012 (individual brain). The agents are computational models; nothing here implies experience or
consciousness.

## Cycle
| Step | State and code | Inspectable as |
|---|---|---|
| Perceive | `observe()`: own radius, own memories and relationships only | REPL `inspect prompt`, viewer Prompt tab |
| Needs and emotions | `Needs`, `Emotions` in `Population` | agent panel |
| Recall | `MemorySystem::retrieve` (importance × recency + relevance) | `inspect memory` |
| Options | `affordances()`: actions whose preconditions hold from the agent's view; instincts score them | decision trace |
| Value | per-agent network `Q(state, option)` + motive bias | brain stats, history |
| Choose | softmax at the genome's exploration temperature (or the LLM, when routed) | decision trace with source |
| Validate and act | `validate()` / `begin_action()`: the world decides what happens | events, outcome |
| Consequence | reward vector from the engine | `Motives::received` |
| Learn | TD step + replay on the agent's own weights; motive salience; strategy statistics; lessons from the deaths of people one knew; a child's pull toward its parents' valuation | drift, TD error, weight history, vicarious and taught updates |

## Who decides
| Mode | Routine decisions | Important decisions | Learns from outcomes |
|---|---|---|---|
| Baseline | instincts, softmax at the genome's temperature | instincts | none; strategy statistics are recorded for the LLM prompt, not used by instincts (PEND-016) |
| Baseline + `brain.enabled` | own network on top of instincts | own network | network + statistics |
| Hybrid + `brain.enabled` (architecture B) | own network | shared LLM | network learns from every outcome, including LLM choices |
| Pure LLM | LLM | LLM | statistics (network optional) |

## Learning that is and is not neural
- Neural: changes to the agent's weight block, measured as L2 drift from its regenerated initial weights, TD error
  and update count.
- Not neural: episodic memory, known places, strategy averages, motive weights. They adapt behaviour but are
  reported separately.

## Psyche: predicting, knowing what one does not know, telling one's life (ADR 0013)
Off by default (`psyche.enabled`). Runs beside the cycle above and reads only the event feed and the decision hooks.
| Step | State | What it adds |
|---|---|---|
| Before choosing | `WorldModel`, `Calibration`, `Goal`, curiosity | predicted success per option and how sure it is; a bounded bias (`psyche.bias_scale`) on the network's options |
| After the outcome | `PredictionRecord`, `SelfModel`, `DomainProgress` | prediction error, calibration update, competence belief, learning progress → intrinsic reward through `mind_reward(Knowledge)` |
| Surprise | `Question`, `Hypothesis`, `Imagined` | "why did this fail?", a conditional regularity to test, counterfactual alternatives scored by its own model |
| Others | `OtherModel` | cooperation estimate, predicted action, what I told them (attributed false beliefs), reliability |
| Each day | `LifeEvent`, `Chapter`, `Contradiction` | autobiography with provenance; belief revision when the self model and recent outcomes disagree |
| Reflection (optional) | `Reflection` | inner speech from the shared local LLM over the agent's own cited memories, validated; never lived memory |

Provenance of every item: Lived, Told, Inferred, Imagined, Reflected. Engine truth (`truth_window`) scores
predictions only; the agent's decisions never read it. Knowledge spaces and isolation rules:
`.claude/rules/civilization-principles.md`. Inspectable as `minds.json` per run, `metrics.psyche` in `summary.json`
and the Mind panel (`apps/viewer/mind_panel.cpp`).

## Limits
- Instincts are designed by us; the network starts from them. A run with `brain.influence = 0` or
  `brain.learning = false` is the control.
- Credit assignment bootstraps one transition at a time; the future is discounted by simulated time (half-life
  `brain.half_life_hours`), so value propagates over days only through repeated experience.
- A network learns only from its own life: a death from hunger cannot teach the one who died. Lessons about dying
  can only travel through others (memory, teaching, culture) or through inheritance (Phase 7.4–7.6).
- Measured effect so far: individual learning lowers survival against frozen networks
  (`docs/reports/pend012-learning-vs-survival.md`).
- Pretrained LLM knowledge cannot be fully kept out of LLM-routed decisions; the network never sees text.
- Psyche metrics are functional. They do not measure experience or consciousness; no score of that kind exists.
- The world model beats the agent's own recent success rate mostly on actions it has barely tried (hierarchical
  prior); on familiar actions the context adds little (`docs/reports/reality-inquiry.md`).
- LLM reflections carry the model's pretrained knowledge; the Reality Inquiry F arm and the contamination lexicon
  exist to see it, not to remove it.
