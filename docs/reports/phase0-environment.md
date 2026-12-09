# Phase 0 — Environment audit and first real inference

Date: 2026-12-04. All numbers below were measured on this machine; raw JSON in `docs/reports/data/`.

## Machine

| Item | Found |
|---|---|
| CPU | AMD Ryzen 7 7800X3D, 8 cores / 16 threads |
| RAM | 31.2 GB |
| GPU | NVIDIA GeForce RTX 4090, 24,564 MiB, driver 621.14 |
| Free disk (C:) | 293 GB |
| OS | Windows 11 Pro 10.0.26200 |
| Visual Studio | VS 2026 Enterprise 18.5.2 installed **without** the C++ workload (`VC\Tools\MSVC` empty) |
| Windows SDK | **not installed** |
| CMake / Ninja / clang / gcc | **not installed** |
| CUDA | `v13.5` runtime libraries only (cudart, cuBLAS); **no `nvcc`** |
| llama.cpp | not installed |
| Ollama | 0.40.20, shared with other local software; `OLLAMA_NUM_PARALLEL=2` set by the machine owner |
| Local models | `gemma4:e4b` (6.6 GB), `gemma4:12b`, `qwen3:30b`, `nomic-embed-text` |
| GPU at audit time | 3.7 GB used by other processes, 4–6 % utilization |

**Consequence:** the C++ engine cannot be compiled until a C++ toolchain is installed (see `PENDENCIAS.md`, PEND-001).
Everything in this phase that needed execution used Python (stdlib only) against the local Ollama server.

## First inference: decision prompts on `gemma4:e4b`

Tool: `tools/inference_bench/bench.py`. 48 synthetic agent observations (same shape the engine renders: identity,
traits, needs, inventory, nearby people, known places, memories, pending proposal), one warm-up request excluded,
concurrency 2 (the server's parallel limit), `temperature 0.7`, `num_ctx 2048`, `think false`.

| Run | Output constraint | Valid decisions | p50 / p95 / p99 latency | Decisions/s | Aggregate gen tok/s | Per-sequence gen tok/s |
|---|---|---|---|---|---|---|
| A | one static JSON schema | **66.7 %** (16 × `move_to` without a place) | 462 / 661 / 1213 ms | 3.98 | 156 | 119 |
| B | static schema + per-request enums for places/targets | **70.8 %** (14 × `move_to` without a place) | 420 / 635 / 1216 ms | 4.51 | 170 | 126 |
| C | per-request `anyOf`: one variant per available action, each with its own required arguments, `reason` last | **100 %** (48/48) | 356 / 531 / 838 ms | 5.34 | 207 | 151 |

Average prompt: 323 tokens; average output: 38–39 tokens.

### What this shows

- Grammar-constrained decoding alone does not make decisions usable: in A and B the JSON was always valid, but a
  third of the decisions lacked a required argument. Making requiredness depend on the action (C) fixed it
  completely on this sample. This is the design adopted by the engine (`decision_schema()`, ADR 0004).
- Run C was also faster (shorter, more deterministic outputs).
- Validity here means "references only things the agent can see and has every argument". It does **not** measure
  decision quality; that needs the comparative experiments (Pure LLM vs Hybrid vs Baseline).

### Limits of these numbers

- Two parallel slots is a cap set on a shared server, not a hardware limit. Aggregate throughput with
  `llama-server -np 16..64` is expected to be much higher but **has not been measured** (PEND-002).
- `gemma4:e4b` is a placeholder that happened to be installed; model selection among 0.5B–4B candidates
  (Qwen3.5 small sizes, Gemma 4 E2B/E4B, Granite, Llama 3.2 3B…) still requires downloads and real benchmarks.
- The sample is 48 requests with synthetic observations; engine-generated observations are measured by
  `ase bench-infer` once the engine compiles.
