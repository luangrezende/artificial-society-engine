# Proof of life — ten agents, every decision by a local model

Date: 2026-12-04. Config: [`experiments/proof-of-life.json`](../../experiments/proof-of-life.json) — 10 agents,
established village, seed 42, one simulated day, `pure_llm` with `barrier` (every decision is the model's and is
applied in the tick it was requested). Model: `gemma4:e4b` (Q4_K_M, digest `dc35e8d9…`) through the local Ollama,
2 parallel slots, temperature 0.7. Hardware: RTX 4090, Ryzen 7 7800X3D.

The same configuration ran three times. Runs 1 and 2 exposed engine defects that the unit tests could not show;
each was fixed, covered by a test, and the run repeated. All three are kept in `runs/proof-of-life-s42*`.

| | Run 1 | Run 2 | Run 3 (current) |
|---|---|---|---|
| Model decisions | 688 | 632 | 604 |
| Schema-valid / accepted by the world | 100 % / 100 % | 100 % / 100 % | 100 % / 99.2 % |
| Latency p50 / p95 / p99 | 655 / 868 / 1823 ms | 639 / 856 / 2165 ms | 595 / 771 / 900 ms |
| Prompt / output tokens per decision | 476 / 31 | 667 / 29 | 737 / 28 |
| Wall time for one simulated day | 246 s | 225 s | 187 s |
| `move_to` share | 83 % | 67 % | 52 % |
| eat / drink / gather / take | 1 / 1 / 0 / 0 | 52 / 44 / 0 / 6 | 41 / 132 / 23 / 12 |
| Decisions triggered by "a stranger is nearby" | 497 | 10 | 10 |
| End of day: mean hunger / thirst / happiness | — | 57 / 38 / 0.73 | 45 / 10 / 0.79 |
| Deaths / resources conserved | 0 / yes | 0 / yes | 0 / yes |

The 5 rejected decisions in run 3 targeted someone who had fallen asleep earlier in the same tick; the world
refused them and the agents chose again.

## What the runs showed and what changed
1. **The model never saw its options (run 1).** The JSON schema is applied by the server as a grammar and is never
   shown to the model, and the prompt did not list the actions. Thirsty agents standing at the well kept choosing
   `move_to` the well; one agent did so 11 times in a row. The prompt now ends with a menu of the actions available
   right now, one line each with their arguments (`inspect prompt <id>` shows it).
2. **"A stranger is nearby" re-fired on every perception (run 1).** 72 % of decisions were triggered by it. It now
   fires once per stranger per day and at most once per agent every four hours; each notice is a low-importance
   memory.
3. **Moving to where you already are (run 2).** The current location is marked "(you are here)", removed from the
   `move_to` options, and rejected by the world. Arrivals are reported by name ("arrived at the well"), not by
   coordinates.
4. **Nobody knew where food grows (run 2).** The storehouse emptied and nobody gathered. Residents of an
   established village now start knowing the nearest field, forest and rocks (Genesis still starts blank).

## Model output, verbatim from run 3's history log
The log stores each raw answer next to the parsed decision (`export/decisions.jsonl`, column `raw`); prompts are not
stored, `inspect prompt <id>` on the saved snapshot shows the current one.

```text
agent 5, tick 2, trigger failure:  {"action": "drink", "reason": "Thirst is high; need immediate hydration."}
agent 3, tick 30, trigger idle:    {"action": "gather", "resource": "wood", "reason": "Need more wood, forest is nearby."}
```

## Limits of this result
- One seed, one simulated day, ten agents: this shows the loop works end to end with a real model. It is not
  evidence about any social phenomenon.
- `move_to` is still half of all decisions; part of it is the model walking between nearby places before acting.
- The prompt grew from ~480 to ~740 tokens per decision, mostly the action menu.
