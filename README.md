# Artificial Society Engine

A native C++23 laboratory for artificial societies: agents with needs, personality, memory and relationships
share one world, decide through a local LLM (or a utility policy), and the engine records what happens.

> **Status: v0.1 — builds, tests pass, runs with a real local model.** Measured on an RTX 4090 / Ryzen 7 7800X3D:
> - 10 agents, every decision by `gemma4:e4b` through Ollama: one simulated day in ~3 min, 604 decisions,
>   100 % schema-valid, 99.2 % accepted by the world, resources conserved
>   ([proof of life](docs/reports/proof-of-life.md)).
> - 100 agents in Hybrid mode: one simulated day in 3.5 min, 23 % of decisions from the model; a real asynchronous
>   run replays from its log to the identical state hash.
> - Engine alone (utility policy, no model): linear from 1,000 to 1,000,000 agents at 7–10 µs per agent per tick
>   ([scale benchmark](docs/reports/scale-benchmark.md)); model throughput is the limit for LLM-driven societies
>   ([inference benchmark](docs/reports/inference-benchmark.md)).
>
> Experiment results: [docs/reports/experiments.md](docs/reports/experiments.md). Open work: [ROADMAP.md](ROADMAP.md),
> [PENDENCIAS.md](PENDENCIAS.md).

## What it is

- **Headless engine, desktop and terminal front ends.** `ase-viewer` shows the world live on a real-scale 3D map
  (one tile is 10 m, low-poly CC0 models lit by the simulated sun, ADR 0010) with people, needs, decisions, memory,
  relationships, events and settings applied live or on a new world; `ase` runs the same session as a line REPL or
  as a batch experiment that writes a summary, a snapshot and a full history. Both use one host API (ADR 0008).
- **Rules belong to the world, choices to the agents.** Agents perceive locally, pick from the actions available
  to them, and the engine validates and applies consequences. A model cannot create resources, teleport, act for
  someone else or touch anything outside the simulation.
- **Three cognition modes on the same world**: `baseline` (utility policy, no LLM), `hybrid` (LLM for social,
  novel or failed situations), `pure_llm` (LLM for every deliberate decision), plus `replay` from a log.
- **Nothing social is scripted.** No leaders, governments or prices are created by the engine. Groups, trades,
  gifts, help, information sharing and building exist only when agents choose them.
- **Measured, not assumed.** Inference latency percentiles, tokens, queue waits, validity, tick time per
  subsystem, RAM, VRAM and history size are exported for every run.

## Quick start (Windows)

```powershell
scripts\setup.ps1          # checks MSVC, Windows SDK, CMake, NVIDIA driver, local inference servers
run.cmd                    # builds (Release) and opens the viewer with config\default.json
run.cmd --repl             # the same session as a line REPL
```

Inside the REPL:

```text
start | pause | step 6 | speed 30
stats | world | population | economy | events | timeline
inspect agent 12 | inspect memory 12 | inspect relationships 12 | inspect group 0 | inspect prompt 12
save | load | export | benchmark | help | exit
```

Batch experiments:

```powershell
build\msvc-release\apps\ase\ase.exe run --config experiments\05c-mode-baseline.json --seed 1 --out runs\baseline-1
scripts\run_experiments.ps1 -Seeds 1,2,3 -Filter "0*"
build\msvc-release\apps\ase\ase.exe replay --config experiments\05b-mode-hybrid.json --log runs\x\history.db
build\msvc-release\apps\ase\ase.exe bench-scale --sizes 10,100,1000,10000,100000,1000000
build\msvc-release\apps\ase\ase.exe bench-infer --config config\default.json --requests 256
```

Each run writes `summary.json` (config, seed, git hash, model identity and digest, inference parameters, system,
final metrics, conservation check, state hash), `society.snap`, `history.db` and `export/*.jsonl|csv`.

## Requirements

- Windows 11 with Visual Studio 2022/2026 **Desktop development with C++** (MSVC x64, Windows SDK, CMake tools),
  or Linux with GCC 14 / Clang 18, CMake ≥ 3.28 and Ninja.
- For LLM modes, a local server: [Ollama](https://ollama.com) with `gemma4:e4b` (default, best measured) or
  [llama.cpp](https://github.com/ggml-org/llama.cpp) `llama-server` (`config\llama-server.json`,
  `scripts\llama-server.ps1 -Model models\Qwen3.5-4B-Q4_K_M.gguf -Slots 8`). No cloud API is ever called.

Dependencies are fetched by CMake: nlohmann/json, cpp-httplib, SQLite, GoogleTest (see
[ADR 0007](docs/adr/0007-deferred-dependencies.md)).

## How a decision is made

1. The engine builds the agent's observation: identity, traits, needs, mood, inventory, people in sight with
   relationship summaries, known places (`P1..Pn`, with provenance), groups, a pending proposal, up to five
   retrieved memories and learned strategy values.
2. It renders a compact prompt (~600–750 tokens) that ends with the menu of actions available right now, and a
   JSON schema whose `anyOf` admits exactly those actions with their required arguments
   ([ADR 0004](docs/adr/0004-constrained-decisions.md)). The menu matters: servers apply the schema as a grammar
   but never show it to the model.
3. The inference scheduler queues the request by urgency with aging for fairness and keeps at most `slots`
   requests in flight. Outside barrier mode the clock waits whenever a decision is older than
   `cognition.max_decision_lag_ticks` (default 3 ticks = 30 sim minutes), so time never runs ahead of thought.
4. The answer is parsed, checked against the observation, then validated by the world when applied.
5. Outcomes update memory, relationships and strategy values, which feed the next observation.

## Repository layout

```text
apps/ase/            CLI: REPL, run, replay, bench-scale, bench-infer, export, sysinfo
src/                 engine library (core, world, population, actions, memory, social, cognition,
                     inference, persistence, telemetry, simulation)
include/ase/         public read-only view types for renderers
config/, experiments/  run configurations (10 experiment families)
tests/               GoogleTest unit and simulation tests
tools/inference_bench/  stdlib-only Python benchmark for decision prompts
docs/adr/, docs/reports/  decisions and measured results
```

## Honest limits

- Emotions are numeric state used to bias choices; agents are not conscious.
- "Learning" in v0.1 is behavioural adaptation through memory and strategy statistics. No neural weights change.
- One run says nothing about human societies. Use several seeds and compare against the Baseline mode.
- Model, prompt, rules and initial conditions all bias results; every run records them.

## License

Not yet chosen.
