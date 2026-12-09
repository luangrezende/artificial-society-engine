# Architecture

Artificial Society Engine is a native, headless simulation library (`ase_engine`) with one executable (`ase`).
Decisions are recorded in [`docs/adr`](docs/adr).

```mermaid
flowchart LR
  subgraph Engine[ase_engine]
    SIM[simulation<br/>tick loop, policies, inspect, frame]
    W[world<br/>tiles, buildings, clock, regrowth, spatial grid]
    P[population<br/>SoA agents: needs, traits, inventory, actions]
    A[actions<br/>validation, effects, ledger]
    M[memory<br/>episodic, places, strategy values]
    S[social<br/>sparse graph, groups, proposals]
    C[cognition<br/>observation, prompt, schema, utility, router]
    I[inference<br/>scheduler, HTTP backend, native llama.cpp, mock]
    MIND[motivation + brain<br/>drives, reward vectors, genome, one network per agent]
    PS[persistence<br/>snapshot, SQLite history, replay]
    T[telemetry<br/>latency, timers, RAM, NVML]
  end
  CLI[apps/ase<br/>REPL, run, replay, benchmarks] --> SIM
  SIM --> W & P & A & C & PS & T
  A --> W & P & M & S
  C --> M & S & W
  C --> I
  SIM & A --> MIND
  I -- HTTP, localhost --> LLM[(llama-server / Ollama<br/>shared weights, N slots)]
  I -- in-process, prebuilt DLLs --> NAT[(llama.cpp C API<br/>one batched decode per step)]
  SIM -. view::Frame copy .-> VIEW[apps/viewer<br/>ImGui + 3D map]
```

## One tick (10 simulated minutes)

1. Daily work at midnight (memory consolidation, message budgets, ageing); morning trigger at 06:00.
2. Rebuild the spatial grid.
3. Needs, health, emotions; starvation deaths (belongings move to the storehouse so the ledger stays exact).
4. Perception for 1/6 of the agents (each agent once per simulated hour).
5. Expire unanswered proposals.
6. Apply finished decisions (validated against the world; invalid ones become feedback).
7. Advance actions: walking, timed work, completion effects; collect agents that need a decision.
8. Build observations and submit decision requests; apply what is already done; apply the saturation policy.
9. Hourly: resource regrowth and a metrics row.
10. Advance the clock; autosave on configured day boundaries.

## Separation of concerns

| Concern | Owner | Guarantee |
|---|---|---|
| What an agent may know | `cognition/observation` | only its perception radius, its memories, its relationships |
| What an agent may try | `affordances()` + per-request schema | only actions whose preconditions hold from its point of view |
| What actually happens | `actions` | re-validated at execution; resources only move, regrow, get consumed or transformed |
| Who is acting | the engine | model output never names the actor |
| Time vs inference | `simulation` + saturation policy | barrier, slow time or counted fallback; nothing dropped silently |
| Reproducibility | seeds, per-agent RNG streams, decision log | same seed = same Baseline run; any run replays from its log |

## Individual mind (ADR 0012)

Each agent carries a genome (inherited predispositions, never written by experience), motivational weights over 8
drives, and, with `brain.enabled`, its own value network in a shared contiguous arena. The world turns every
outcome into a reward vector; each agent values it with its own weights. Routine decisions are sampled from
`instinct + motive bias + influence · Q`; the network learns by TD from its own transitions, including those an LLM
chose. Model: [COGNITIVE_MODEL.md](COGNITIVE_MODEL.md); domain state: [CIVILIZATION_MODEL.md](CIVILIZATION_MODEL.md).

## Data layout

- `Population`: one vector per hot field (`pos`, `needs`, `inventory`, `action`, …), cold names and traces apart.
- `MemorySystem`: per agent, ≤ 64 episodic items (merged repeats, eviction by importance × recency), ≤ 24 known
  places with provenance and confidence, and per-action strategy statistics.
- `Population` also holds `genome`, `motives` (weight, set point, salience, social pull, received) and a bounded daily
  weight history; `BrainSystem` holds `agents × params` floats, per-agent stats, the open transition, a small replay
  buffer and a daily drift/TD history. All of it is in the snapshot (v3) and `state_hash()`.
- `SocialGraph`: per agent, ≤ 48 directed relationships (familiarity, trust, affinity, counts).
- `World`: row-major tiles (`terrain`, `amount`, `capacity`, `building`), buildings with storage.

## Scale model

Four populations are distinguished in every benchmark: entities **stored**, entities **simulated** (needs, actions,
perception), entities **cognitively active** (asked for a decision this tick), entities **in inference** (≤ slots).
`ase bench-scale` measures the first three without an LLM; `ase bench-infer` measures the last one.

## Front ends

Every front end goes through `ase::Host` (`include/ase/host.hpp`, ADR 0008): the line REPL, the ImGui viewer
(`apps/viewer`). The host owns the simulation thread and publishes immutable `view::Frame` (terrain, resource
amounts, agents with action, destination, needs and mood, buildings, recent events), `view::Summary` and, for the
agent an inspector watches, `view::AgentDetail` snapshots; clients read them without taking the simulation lock and
never drive the clock. The viewer draws the frame as a real-scale 3D map (`scene3d.cpp`, OpenGL 3.3, models baked
from `assets/kenney` by `tools/bake_models.py` at build time, ADR 0010) and falls back to the flat diorama when
OpenGL 3.3 or the model pack is missing.
Settings come with their schema and say whether they apply live or need a new world.

The viewer is an observatory centred on the individual (ADR 0014): population explorer, inspector with one tab per
facet of a person, comparison, global views and a timeline. Besides the frame and summary the host publishes, only
while watched, a `view::Census` (one POD row per person), `view::TimelinePage` (from the `Observatory` chronicle,
which keeps births, deaths and couples forever), `view::Society` (histograms, pyramids, groups, daily samples) and
the details of every watched person. Filtering and sorting run on a viewer thread (`query_population`). The
observatory never changes the world: it is outside the snapshot and `state_hash()`. Cost per feed:
`ase bench-observatory`.
