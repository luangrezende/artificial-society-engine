# Research base

Verified scientific literature mapped to implementable per-agent mechanisms for the artificial-society engine.
Everything here is **Developer Knowledge**. Own summaries only; no full texts are stored.

Accessed and verified on 2026-12-04. The agents are computational models; nothing here implies experience or
consciousness (see `limitations/README.md`).

## The three knowledge spaces

| Space | Content | Who sees it |
|---|---|---|
| Developer Knowledge | This folder: papers, theories, criticisms, simulation-argument, ODD, ethics | Developers only. Never in agent prompts, agent memory, RAG indexes or any text a model sees |
| Objective World State | What the engine knows to be true (positions, resources, events, `state_hash()`) | The engine and the validator; agents see only their local slice through `observe()` |
| Individual Knowledge | What one agent has perceived, remembered, believed, learned (memory, beliefs, network weights) | That agent only; may be wrong, stale or missing |

Rules that follow:
- A mechanism may use only Individual Knowledge as input. Using Objective World State inside an agent's decision is a leak.
- Metrics may compare Individual Knowledge against Objective World State (calibration, belief accuracy); that comparison lives in
  analysis code, never in the agent.
- Terms such as "consciousness", "simulation", "AI" and paper titles must not appear in anything an agent can read.
  `literature-review/philosophy.md` explains why Bostrom's argument is kept out explicitly.

## Layout

| File | Purpose |
|---|---|
| `sources.json` | One record per source: metadata, evidence type, peer-review status, limitations, criticisms, mechanisms, license of code |
| `bibliography.bib` | BibTeX for verified entries only |
| `evidence-matrix.json` | Mechanism -> references -> proposed implementation -> validation metric (status `reference identified`) |
| `literature-review/*.md` | Short reviews by topic: established, theory, hypothesis, cheap mechanism, criticisms, what not to claim |
| `limitations/README.md` | What the literature does not let us claim |
| `implementation-mapping/README.md` | Mechanism → code → test → result, generated from `evidence-matrix.json` |
| `scientific-assumptions/README.md` | Modelling assumptions, how each could be wrong and how it is checked |
| `experiments/README.md` | ODD-style protocols for the experiments, run and planned |
| `results/README.md` | Where each result, its data and its runs live |

## Evidence-status legend

`type` in `sources.json` is one of (some records combine two, e.g. `review / scientific theory`):

| Type | Meaning |
|---|---|
| empirical result | Measured data from experiments, meta-analyses or replications |
| scientific theory | Explanatory framework with at least some empirical support; may be contested |
| hypothesis | Proposed but weakly tested; used only to motivate design |
| computational model | An implemented model or architecture; shows sufficiency in its setting, not truth about humans |
| philosophical position | Argument, not data |
| review | Survey or tutorial |
| method / protocol | Procedure or standard (for example ODD) |
| software | Framework or repository |

`peer_reviewed`: `yes` only when a peer-reviewed venue was verified. arXiv-only entries are `preprint`; if a published version
exists but was not checked, the field says so. `verified: false` means at least part of the metadata could not be confirmed;
`unverified_reason` says why. `verification` states how each record was checked (Crossref, arXiv API, PubMed, publisher or
catalog page, web search). Many summaries were written from abstracts or secondary descriptions; the field `limitations` and
`verification` say where the full text was not read.

`engine_modules` and `experiments` are left empty on purpose: the engineer fills them when a source is used.

## How to add a source

1. Find the record in a primary place: DOI via Crossref (`https://api.crossref.org/works/<doi>`), arXiv API, PubMed, publisher
   or library catalog. Never invent or guess authors, DOIs, results or quotes; a guessed DOI must be checked against its title.
2. Add an object to `sources.json` with all fields (copy an existing one). Set `accessed` to the date you checked it.
3. Write limitations and known criticisms in your own words; keep them short and factual. Say what was not verified.
4. If verified, add a BibTeX entry with the same id. If not, set `verified: false` and `unverified_reason`.
5. Link it from `evidence-matrix.json` (mechanism, implementation, metric) and the relevant `literature-review/` file.
6. When code or data is involved, record the repository, the license and its status (archived, last push). No license
   means do not reuse.
7. After implementing, fill `engine_modules` and `experiments` with the module and the `runs/*/summary.json` or test that
   backs the claim.
