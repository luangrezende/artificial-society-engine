# A language model per person: architectures and limits

Brief §8 asks for a "mini local LLM" per inhabitant and an evaluation of ten independent models against a shared
base with individual state and parameters. This page is that evaluation. Nothing here is decided until the owner
chooses (Phase 10, M1.5); measured numbers come from `docs/reports/inference-benchmark.md` (RTX 4090 24 GB,
2026-12-04), the rest is marked as unverified.

## What each person already owns without a language model

Identity, temperament and current personality, values (motive weights), body needs, emotions, beliefs with
evidence and provenance, a learned stability model, a learned shelter model, hypotheses, goals, autobiography,
trust in each other person, and one trainable value network (`BrainSystem`, its own weights). All of it is
individual and persistent (`lab.json`). A language model would add language: describing, asking, explaining,
reflecting, and possibly proposing plans in words.

## Options

| | A. Ten independent models | B. Shared base + per-person adapter | C. Shared base + individual state (today's ADR 0012 "architecture B") |
|---|---|---|---|
| Individual parameters | full weights per person | a small adapter (LoRA) per person on one base | none in the language model; individuality in beliefs, memory, network |
| VRAM (Q4_K_M, measured footprints) | 10 × 1.3 GB (0.8B) ≈ 13 GB; 10 × 4.0 GB (4B) ≈ 40 GB, does not fit | one base (1.3–4.0 GB) + adapters (size depends on rank; not measured) | one base (1.3–4.0 GB) |
| Throughput | measured ceiling is per-token overhead, not model size: aggregate 150–230 tok/s for every size, slots do not help; ten processes would split the same ceiling | same ceiling; whether llama-server can switch adapters per request in our build is **not verified** | same ceiling; already integrated (`inference` backends) |
| What makes people differ | only training on each person's own experience; ten copies of the same pre-trained weights are ten identical minds | training each adapter on that person's own experience | the state given to the model each time, and every non-language part they own |
| Prior human knowledge | ten times the same pre-trained knowledge | the base's knowledge, shifted by the adapter | the base's knowledge |
| Cost to grow a mind | fine-tuning full weights per person: not practical on this machine during a run | adapter training per person between days: plausible offline, cost not measured | none |
| Main limitation | VRAM and no real gain in individuality without training | needs a training pipeline and evaluation per person; adapter switching unverified | the language model itself does not learn; individuality is only as rich as the state passed in |

Shared GPU: the owner's assistant (Buddy) keeps its own models on the same card (`qwen3:30b`, `gemma4:12b`), so
any option must leave room for them (project rule: check `nvidia-smi` and `ollama ps` first).

## Controls every option needs

Pre-trained models already know that stone is heavy and leaves let water through. The lab separates what was known
from what was learned:
- the `recipe` arm gives true properties and a design from birth — the upper bound of prior knowledge;
- a language arm must be compared with the same seeds without language (`learning`), and its claims are never
  evidence: only engine-observed outcomes update beliefs as Lived; words enter as Told with the speaker's trust;
- a "prior probe" asks each model, before any experience, for its guesses on every (matter, property) and stores
  them apart, so later beliefs can be split into prior and acquired parts.

## Owner decision

The owner chose **A** (`docs/DECISIONS.md`, 2026-12-06). What A needs to work, from the table above:
- individuality in language comes only from training each copy on that person's own lived experience; ten
  untrained copies are ten identical minds;
- the prior probe runs on every copy before any experience;
- ten copies must fit next to Buddy on the shared GPU: ten 0.8B Q4 models ≈ 13 GB, larger sizes do not fit;
- full-weight training per person during a run is not practical on this machine, so training happens between days
  or offline, and its cost is measured before the first experiment (PEND-149).
