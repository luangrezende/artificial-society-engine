# ADR 0003 — Inference through a local llama.cpp-family server first; native API after measurement

Status: accepted (server path) · native path: pending measurement · Date: 2026-12-04

## Context
llama.cpp can be used as a server (`llama-server`, continuous batching across `-np` slots sharing one copy of the
weights, per-slot KV cache, grammar/JSON-schema constrained decoding) or linked through its C API.
No C++ toolchain or CUDA compiler exists on the machine yet; prebuilt CUDA server binaries do exist upstream.

## Decision
1. The engine talks HTTP to a local server through `IInferenceBackend` (`ollama` or `llama-server` dialects).
   One process, weights loaded once, `N` slots = `N` concurrent sequences; the engine's `InferenceScheduler`
   keeps at most `N` requests in flight and owns priority, aging, queue bounds and backpressure.
2. No KV cache is kept per agent: each decision is a fresh, short context (~300–450 prompt tokens). The shared
   system prompt is identical across requests so the server can reuse its prefix (`cache_prompt`).
3. The native C API integration is **not** built until the server baseline is measured on the target model with
   16–64 slots. It will be adopted only if it wins on throughput/latency/VRAM by a margin that pays for its
   build and maintenance cost (CUDA toolkit, version pinning).

## Consequences
- Works today with Ollama (2 slots on this machine, owner-controlled) and with `llama-server` once downloaded.
- Each backend reports token counts and server-side timings; latency percentiles and queue wait are measured
  client-side.

## Amendment — measured backends
Status: accepted · Evidence: [`docs/reports/inference-benchmark.md`](../reports/inference-benchmark.md)

Both dialects were measured on the decision prompt. llama-server b12977 with 4–16 slots stayed at 2.5–5.4
decisions/s for models from 0.8B to 4B, and its JSON-schema grammar cost ~3.6× in decode speed. Ollama with
`gemma4:e4b` (2 slots, the owner's server) matched that throughput with 3–4× lower latency and the best
coherence, so it is the default backend; `config/llama-server.json` keeps the llama-server path for Qwen3.5-4B.
The native C API integration stays unbuilt: no measured backend was GPU-bound, so linking llama.cpp directly is
worth testing only after the per-token CPU cost of the server is profiled (PENDENCIAS).

## Amendment — where the server's time goes (PEND-002, 2026-12-05)
Evidence: section "Where the server's time goes" of [`docs/reports/inference-benchmark.md`](../reports/inference-benchmark.md).

At 16 slots llama-server runs 7–14× below the native batched-decode ceiling of the same build. Sampler settings,
GPU-side sampling and model size do not move it; the grammar costs 1.7–1.8× in generated tok/s but is not the
ceiling; an attention-only model shows the same gap as the hybrid Qwen3.5. The server's main thread spends ~80 %
of its samples in the CUDA driver and WDDM calls, waiting on the GPU. `--kv-unified` is the one setting that
raises throughput with slots (+25–135 % at 16 slots) and `scripts/llama-server.ps1` passes it.

The native C API path does not need `nvcc`: the prebuilt `llama.dll` carries the CUDA backend and only the
matching headers (`third_party/llama.cpp/include`) and import libraries generated from the DLLs are needed.
A measurement prototype (`tools/inference_bench/native/`) beat the server
with `--kv-unified` by 1.6–2.5× in decisions/s at 100 % validity on the same prompts and grammar, mostly by
sampling sequences in parallel and checking the grammar against the top 40 tokens first. Building it into the
engine as an `IInferenceBackend` is an owner decision (it replaces the shared Ollama for experiments and needs a
GGUF of the chosen model); until then the server path stands.
