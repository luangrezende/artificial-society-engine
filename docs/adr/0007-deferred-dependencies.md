# ADR 0007 — Dependencies used now and deferred

Status: accepted · Date: 2026-12-04 · Re-evaluated: 2026-12-05 (Flecs, Tracy, oneTBB)

| Dependency | Status | Reason |
|---|---|---|
| nlohmann/json 3.12.0 (MIT) | used | configs, schemas, logs |
| cpp-httplib 0.20.1 (MIT) | used | header-only HTTP client to the local inference server |
| SQLite 3.50.4 (public domain) | used | history log |
| GoogleTest 1.17.0 (BSD-3) | used | tests |
| Dear ImGui 1.93.1 (MIT) | used | desktop viewer (`ASE_BUILD_VIEWER`), ADR 0008 |
| GLFW 3.4 (zlib) | used | window and OpenGL context for the viewer |
| Flecs | not adopted | re-evaluated 2026-12-05, below |
| FTXUI | dropped | the live dashboard is the ImGui viewer (ADR 0008) |
| Tracy | deferred | re-evaluated 2026-12-05, below |
| oneTBB | deferred | re-evaluated 2026-12-05, below |
| llama.cpp native API | measured, not in the engine | prebuilt b12977 DLLs + headers in `third_party/llama.cpp`, used only by `tools/inference_bench/native`; engine backend pending (ADR 0003, PEND-004) |
| GGML (direct), ONNX Runtime | deferred | ADR 0003 |
| embeddings / vector RAG | deferred | entity/tag/recency retrieval first; add only with a measured benefit |
| FLAME GPU 2, Recast, FastNoise2 | deferred | no current need (value noise and straight-line movement suffice) |

Versions are pinned by URL in `CMakeLists.txt`; they must be re-verified when the toolchain is first available
(PEND-001).

## Re-evaluation of Flecs, Tracy and oneTBB at 10^5–10^6 (PEND-005)
Numbers: `benchmarks/results/bench-scale.json` and `benchmarks/results/bench-scale-pend008-2026-12-05.json`
(`docs/reports/scale-benchmark.md`). At 100,000 agents an instrumented build put 49% of the tick in A* path search
and 30% in the nearby-people scan of `observe`; both were algorithmic costs (per-search allocation, sorting everyone
in sight) and fell by 27–30% per agent without any dependency. Needs, economy and memory together stay under 1% of
the tick. After the fix the tick is 12.5 µs per agent at 10^6 on one thread.

- **Flecs — not adopted.** No measured cost comes from storage layout: the SoA vectors are walked in id order and
  the hot time is inside path search and observation, which an ECS would not change. The schema is still fixed
  (people only; buildings and items are world data, not actors). Adopting it would cost the `memcpy`-per-field
  snapshot and the id-order determinism of ADR 0001. Re-open only when non-person actors with their own systems
  exist and their queries are measured to be the cost.
- **Tracy — deferred.** The per-subsystem timers found the hot subsystem; the call-level split was done once with a
  throwaway instrumented build. Add Tracy behind an off-by-default CMake option the next time a hotspot needs
  call-level profiling, so release builds and the determinism tests do not depend on it.
- **oneTBB — deferred.** The remaining lever is parallelism (8 cores idle while one runs the tick), but the blocker
  is design, not a scheduler: actions mutate shared world resources, so a parallel tick needs a read/plan phase
  per chunk and a commit in agent-id order to keep the same `state_hash` with 1 and N threads. Do that first with
  `std::jthread` and a fixed chunk partition; take oneTBB only if work stealing is measured to beat the fixed
  partition on uneven chunks.
