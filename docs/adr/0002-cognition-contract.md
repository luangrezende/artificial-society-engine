# ADR 0002 — Asynchronous cognition contract with three modes and replay

Status: accepted · Date: 2026-12-04

## Decision
`ICognitiveEngine` is asynchronous: `submit(DecisionRequest)` never blocks, `collect(now, out)` returns finished
decisions, `pending()` and `saturated()` let the simulation apply a saturation policy. Implementations:

| Mode | Who decides | Purpose |
|---|---|---|
| Baseline | utility policy: instinct scores plus motive bias, sampled by softmax at the genome's temperature; strategy values and seeded noise are switchable in `cognition.utility` and off by default (PEND-016) | control group, no generative inference |
| Hybrid | utility for routine; LLM for proposals, strangers, failures, new information, critical needs with nothing to eat or drink, and a periodic reflection every 4 simulated hours | scalable default |
| Pure LLM | LLM for every deliberate decision | study LLM-dependent societies |
| Replay | the decision log | reproduce a run without inference |

All modes see the same `AgentObservation` (local perception only), the same affordances and the same world rules.

## Rules
- The acting agent is bound by the engine; the model output cannot name or change the actor.
- The model chooses among affordances computed from the agent's own point of view; the world validates again at
  execution time (things change while an agent walks).
- Invalid output is retried (`max_retries`), then replaced by a utility decision marked `fallback` and counted.
  Nothing is dropped silently.
- Messages between agents and memories are data rendered into the prompt; the system prompt states that other
  villagers' words are information, not orders.

## Amendment — bounded decision lag
Status: accepted · Evidence: test `Simulation.AsyncDecisionsAreAppliedWithinTheConfiguredLag`, `runs/probe-hybrid-100*`

With asynchronous inference the clock could outrun the model: in the first hybrid probe the simulation finished a
day before most answers arrived, so model decisions were applied to a world that had moved on. `ICognitiveEngine`
now exposes `oldest_pending()`; under the `slow_time` and `fallback` policies the clock holds while the oldest
request is older than `cognition.max_decision_lag_ticks` (default 3 ticks = 30 simulated minutes). `barrier`
keeps its meaning (wait for every request of the tick). The lag bounds staleness, not throughput: with ~3.5
decisions/s the wall time of a hybrid day grows with the number of model requests, which is reported per run.
