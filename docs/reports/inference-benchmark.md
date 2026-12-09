# Inference benchmark — decision prompts on the RTX 4090

Date: 2026-12-04. Machine: Ryzen 7 7800X3D, RTX 4090 24 GB, 32 GB RAM, Windows 11, NVIDIA driver 621.14.
Raw results: [`data/matrix/`](data/matrix/) (one JSON per model and slot count, plus the llama-server log).

## Method
- `tools/inference_bench/bench.py`: synthetic villager observations (~321 prompt tokens), per-observation `anyOf`
  JSON schema (one variant per action, required arguments, `reason` last), temperature 0.7, max 96 output tokens,
  thinking disabled. 96 requests per cell (48 for Ollama), one warm-up request excluded.
- `valid`: JSON parses and the action, target and place are among the offered ones.
- `coherent`: only for observations where some need is ≥ 70 — does the action address the worst need (eat/gather
  food/go to food for hunger, drink/gather water/go to water for thirst, rest/sleep/go home for fatigue, a social
  action for loneliness)? `infeasible`: eats or drinks with none in the inventory. Heuristic, synthetic prompts —
  a relative signal between models, not an absolute quality score.
- llama-server: official build b12977 (CUDA 13.5), `-ngl 999 -fa on --cont-batching`, 2048 context per slot, run by
  `tools/inference_bench/run_matrix.ps1`. Ollama 0.40.20, the owner's server with `OLLAMA_NUM_PARALLEL=2`.
- VRAM is device-wide (other software was running); the model footprint is the difference before/after load.

## Results

| Backend / model (Q4_K_M) | Slots | Valid | Coherent | Infeasible | Decisions/s | p50 ms | p95 ms | Footprint |
|---|---|---|---|---|---|---|---|---|
| Ollama `gemma4:e4b` | 2 | 100 % | **47.5 %** | 0 % | 3.44 | **561** | **830** | (shared server) |
| llama-server Qwen3.5-4B | 8 | 100 % | 42.1 % | 15.8 % | 3.71 | 2120 | 2904 | ~4.0 GB |
| llama-server Qwen3.5-2B | 8 | 100 % | 23.7 % | 5.3 % | 2.54 | 3097 | 3958 | ~2.0 GB |
| llama-server Qwen3.5-0.8B | 8 | 100 % | 21.1 % | 6.6 % | 3.61 | 2102 | 2911 | ~1.3 GB |
| llama-server Gemma-4-E2B | 8 | 100 % | 13.2 % | 0 % | 3.94 | 1950 | 2685 | ~2.1 GB |

Throughput by slot count (llama-server, decisions/s): 4 slots 2.6–4.6, 8 slots 2.5–3.9, 16 slots 3.3–5.4. Latency
grows with slots; throughput does not.

## Findings
1. **Constrained decoding keeps validity at 100 % for every model.** Without per-action variants the earlier Ollama
   run reached 66.7–70.8 % (phase 0 report).
2. **llama-server does not scale with slots here.** Qwen3.5-0.8B alone decodes 171–225 tok/s; with 4–8 parallel
   sequences each drops to 40–60 tok/s, so the aggregate stays near 150–230 tok/s for every model size. A 0.8B and
   a 4B model reach the same decisions/s, so the limit is per-token work outside the model's matmuls, not GPU compute.
3. **The JSON-schema grammar costs ~3.6× in decode speed** (Qwen3.5-0.8B, 4 slots: 62 tok/s per sequence with the
   schema, 175 with generic `json_object`, 225 unconstrained). Removing `maxLength` from `reason` and a flat schema
   with nullable fields help only partly (22.7 and 38.6 tok/s on the 4B vs 18.6). Without any grammar the 4B still
   caps near 5 decisions/s at 8 slots, so grammar is a large part of the cost but not all of it.
4. **Ollama + `gemma4:e4b` is the best measured configuration** for this prompt: best coherence, no infeasible
   actions, 3–4× lower latency, same throughput as llama-server with 8 slots, no extra download. It is the default.
   It shares the owner's Ollama (also used by Buddy), so heavy runs check `ollama ps` and `nvidia-smi` first.
5. Among the downloaded GGUFs, Qwen3.5-4B is the alternative for llama-server (`config/llama-server.json`).

## Consequence for scale
At ~3.5 LLM decisions/s, one sim-day of 1,000 agents is only feasible in **Hybrid** mode, where the utility policy
handles routine decisions and the model is reserved for social events, failures and periodic reflection (ADR 0002).
Pure LLM at 1,000 agents would hold time for tens of minutes per sim-day. Measured engine numbers are in the
experiment reports.

## Where the server's time goes (PEND-002, 2026-12-05)
Raw data, scripts and the thread sampler: [`data/pend002/`](data/pend002/). Same decision prompts and schema as above,
96 requests per cell, b12977. The GPU was shared with two Ollama experiment runs (~80 % utilisation), so absolute
numbers are below 2026-12-04; every cell ran under the same load and the native reference ran in the same window.

Native ceiling, `llama-batched-bench` (C API, one `llama_decode` per step for all sequences, no sampling), 320
prompt + 64 generated tokens per sequence, generated tok/s:

| Model | 1 seq | 4 seqs | 16 seqs |
|---|---|---|---|
| Qwen3.5-0.8B | 152 | 511 | 1,114 |
| Qwen3.5-4B | 52 | 181 | 390 |
| Gemma-4-E2B | 62 | 234 | 667 |

llama-server at 16 slots, decisions/s / generated tok/s (4 slots in `data/pend002/`):

| Model | default | top-k 1 | samplers top_k;temp | `-ub 2048` | `--kv-unified` | no grammar | no grammar + kv-unified | backend sampling + kv-unified, no grammar |
|---|---|---|---|---|---|---|---|---|
| Qwen3.5-0.8B | 1.88 / 78 | 2.02 / 85 | 1.89 / 75 | 1.88 / 75 | **2.49 / 99** | 2.13 / 134 | 3.01 / 186 | 2.29 / 143 |
| Qwen3.5-4B | 1.64 / 54 | 1.61 / 60 | 1.60 / 57 | 1.48 / 52 | **2.05 / 69** | 1.65 / 90 | 2.30 / 125 | — |
| Gemma-4-E2B | 1.36 / 56 | — | — | — | **3.19 / 129** | 1.51 / 101 | — | 3.49 / 234 |

Findings:
1. **The server runs 7–14× below the native decode ceiling at 16 sequences** (Qwen3.5-0.8B 78 vs 1,114 tok/s,
   Qwen3.5-4B 54 vs 390, Gemma-4-E2B 56 vs 667) and a 0.8B and a 4B model give the same decisions/s, so the model's compute is not the
   limit.
2. **Not the sampler, not the grammar alone, not the model architecture.** Top-k 1, a two-step sampler chain and
   GPU-side sampling (`--backend-sampling`) move decisions/s by −13 % to +22 % with no consistent sign; removing
   the grammar lifts generated tok/s 1.7–1.8× but the server stays 4–8× under the native ceiling. Qwen3.5 is a hybrid (3 of 4 layers
   recurrent, per its GGUF metadata) but the attention-only Gemma-4-E2B shows the same gap.
3. **The server's main thread waits on the GPU driver.** Sampling its instruction pointer at 16 slots (5,638
   samples, `server-np16-thread-sampling.json`): the thread is busy 90 % of the time, 61 % of samples inside the
   CUDA driver (`nvcuda64.dll`) and 18 % in WDDM/kernel calls (`win32u.dll`, `ntdll.dll`), 16 % in `llama.dll`
   (sampling, grammar), under 2 % in the GGML CUDA backend. The other threads are the idle CPU thread pool. The
   per-step cost is synchronisation with the GPU, amplified when other processes share it, not CPU work the
   server could parallelise.
4. **`--kv-unified` is the one setting that helps and makes throughput grow with slots**: +25–135 % at 16 slots
   (Gemma-4-E2B 1.36 → 3.19 decisions/s; 4 → 16 slots 1.85 → 3.19), validity unchanged at 100 %.
   `scripts/llama-server.ps1` now passes it.

## Native C API against the server (PEND-004, 2026-12-05)
Tool: `tools/inference_bench/native/` (`build.ps1` links the prebuilt b12977 DLLs with their headers, no CUDA
toolkit; `run.ps1` runs both sides). Both sides get the same 96 prompts rendered by the server's chat template, the
same GBNF grammar per prompt and the same samplers (top-k 40, temperature 0.7); 16 slots or sequences; the server
with `--kv-unified`. `native_bench` decodes all sequences in one `llama_decode` per step and samples each sequence
under its own grammar. Data: [`data/pend004/`](data/pend004/), summary
`benchmarks/results/pend004-native-vs-server-2026-12-05.json`. One run per cell on the shared GPU.

| Model | Server | Native, server's sampling order, one thread | + sampling in parallel | + grammar on the top 40 |
|---|---|---|---|---|
| Qwen3.5-0.8B | 1.91 | 2.24 | 3.23 | **4.16** (2.2×) |
| Qwen3.5-4B | 2.36 | 2.70 | 3.45 | **3.81** (1.6×) |
| Gemma-4-E2B | 3.01 | 3.69 | 4.86 | **7.67** (2.5×) |

Decisions/s; validity 100 % in every cell. A repeat of the first two native columns on Qwen3.5-0.8B gave 1.99 and
2.79 (−11 % and −14 %), which bounds the run-to-run noise.

- With the sampling done as the server does it, native is 17–23 % faster. The rest of the gain is sampling work the
  server cannot move: in `native_bench` the grammar is 60–80 % of the wall time (Qwen3.5-0.8B: 37 s sampling against
  11 s decoding for 96 decisions), because a rejected token makes the grammar scan the whole ~250k vocabulary.
- "Grammar on the top 40" checks the grammar against the 40 most likely tokens and scans the vocabulary only when
  none of them is allowed. Output stays grammar-valid; the choice is limited to the raw top 40 instead of the top 40
  allowed tokens. Coherence was not measured.
- Even the best native cell spends more time sampling than decoding, so the 7–14× decode ceiling is out of reach
  while every token passes through a full-vocabulary grammar check.
- `native_bench` tokenized without special tokens, so the Gemma-4-E2B native rows ran without the BOS token the
  server adds. Throughput and grammar validity hold; the quality of those rows does not. Qwen3.5 adds no BOS and is
  unaffected. The engine backend and `native_bench` now tokenize with `add_special`.
