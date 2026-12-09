# Scale benchmark — engine without inference

Date: 2026-12-04. Ryzen 7 7800X3D (8C/16T), 32 GB RAM, Windows 11, MSVC 14.50 Release, single-threaded tick.
Command: `ase bench-scale --config config/default.json --sizes 10,100,1000,10000,100000,1000000`.
Raw data: [`benchmarks/results/bench-scale.json`](../../benchmarks/results/bench-scale.json).

## What is measured
Every agent is **stored and simulated** (needs, perception, actions, economy, memory) and decides through the
Baseline utility policy. **No agent is cognitively active through a model** in this benchmark and nothing is in
inference: it isolates the engine's own cost. LLM-driven numbers are in the inference benchmark and the experiment
reports. No history log, no autosave. World side grows with population (64 → 4096 tiles).

| Agents | World | Init | RSS Δ | Tick | Per agent | Decisions / tick | Sim days / hour |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 64² | 1 ms | — | 0.03 ms | 3.2 µs | 2 | 769,395 |
| 100 | 70² | 1 ms | 1 MB | 0.48 ms | 4.8 µs | 25 | 51,894 |
| 1,000 | 221² | 10 ms | 7 MB | 8.3 ms | 8.3 µs | 235 | 3,005 |
| 10,000 | 700² | 84 ms | 35 MB | 71 ms | 7.1 µs | 1,735 | 350 |
| 100,000 | 2213² | 1.2 s | 243 MB | 0.95 s | 9.5 µs | 18,977 | 26.4 |
| 1,000,000 | 4096² | 7.6 s | 1.8 GB | 9.2 s | 9.2 µs | 207,926 | 2.7 |

Conservation of resources held at every size. Cost per agent is flat (7–10 µs) from 1,000 to 1,000,000, so the
tick is linear in population.

Where the time goes at 1,000,000 agents (ms per tick): utility cognition 8,562 (observation + scoring for ~208k
idle agents, ~41 µs each), perception 434, actions 144, needs 28, economy 4.

## Fixed while measuring
The first run of this benchmark exposed three scaling defects, all fixed and re-measured:

| Defect | Before | After |
|---|---|---|
| Housemates linked by comparing every pair of agents (O(n²)) | init 98 s at 100k | 1.2 s |
| Every agent scanned every building for the storehouse/well/plaza (O(agents × buildings)) | init 311 s at 1M | 7.6 s |
| Perception checked every visible stranger against the social graph and memory, every hour | 146 ms/tick at 1k | 8.3 ms |

## Hot paths cut (PEND-008)
An instrumented build at 100,000 agents put 49% of the tick in A* path search and 30% in `observe`, which
collected everyone in sight (437 people on average) before keeping the closest few. Two changes, same simulation:

- `find_path`: one record per cell (cost, parent, visit stamp) and heap storage reused between searches; the heap
  operations are the ones `std::priority_queue` performed, so ties pop in the same order and paths are identical.
- `observe`: keeps the closest `max_agents` people while scanning (bounded insertion under the same total order)
  instead of collecting and partially sorting everyone in sight.

| Size | Before | After | Change |
|---|---|---|---|
| 100,000 (3 alternated pairs, mean) | 1,390.7 ms/tick | 1,021.1 ms/tick | −27% |
| 1,000,000 (1 pair) | 17.85 µs/agent | 12.52 µs/agent | −30% |

The machine was shared with other CPU/GPU work, so absolute times are above the quiet first run; before and after
ran alternated under the same load. `state_hash` unchanged (05c seed 2, 2 days `158c2eb7744c4202`; 11a seed 3,
3 days `8a02c713be65b4ea`), conservation held, test suite 230/230. Evidence:
`benchmarks/results/bench-scale-pend008-2026-12-05.json`.

## Next steps (Phase 4 design)
- Parallel needs/actions/utility per spatial chunk; the tick is single-threaded today.
- Levels of detail: agents far from any cognitively active agent simulated coarsely.
