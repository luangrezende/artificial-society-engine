# Civilization Engine principles (owner directives)

Source: `prompts/CIVILIZATION ENGINE.md`, `prompts/INDIVIDUAL BRAIN & DIGITAL LIFE.md`, decisions in
`docs/DECISIONS.md`. These hold for every change to this project.

## Emergence, not script
- The civilization comes bottom-up from individuals. No scripted outcome, no hard-coded history, no social result
  written as a rule ("villages form at day N", "leaders appear").
- Never invent or embellish results. Every claim cites a `runs/*/summary.json`, a benchmark JSON or a test; a
  negative or inconclusive result is reported as it is (e.g. PEND-012).
- A domain counts as implemented only with persistent state, executable rules, actions or events, measurable
  consequences, integration, tests, observability and a scenario. `CIVILIZATION_MODEL.md` tracks this per domain;
  update it when a domain changes status.

## The individual
- Keep separate, in separate state: genome (inherited predispositions), personality, motive weights, rewards,
  memories, neural weights (ADR 0012). Children inherit predispositions only, never memories, skills or weights.
- Race, ethnicity or culture are never determinants of ability or behaviour.
- Every agent owns its network weights; batching never shares weights. Initial weights regenerate from the seed so
  learning is measured as weight drift. Memory or strategy statistics are never reported as neural learning.
- Architecture B first: shared local LLM for language and high-level decisions + one small trainable network per
  agent. The network learns off-policy from every outcome, including LLM-chosen ones.

## Experiments
- Every experiment has seeds, a control and a stated question: frozen networks (`brain.learning=false`),
  instincts only (`brain.enabled=false`) and the established village as scenario control for GENESIS.
- Same config + seed must give the same `state_hash`; conservation must hold in every run.
- Report mean ± sd over seeds with n; small-n differences are "not established", not findings.

## The inner life (ADR 0013, briefs "Emergent Self-Awareness" and "Scientific Foundations")
- Three knowledge spaces never mix: developer (code, `research/`, papers, engine truth), objective world
  (`WorldState`), individual (what one agent perceived, was told, inferred, imagined or reflected, with provenance).
- Epistemic isolation: no prompt, memory or retrieval for an inhabitant mentions simulation, computers, models, the
  LLM, hardware, clock, logs or observers; Bostrom's paper is developer-only. Exception decided by the owner: in the
  modern village everyday technology (phones, computers, cars, software, screens, games) is part of the world and not
  contamination; simulation, AI, models, agents, prompts, engines and observers stay flagged everywhere. Out-of-world words in reflections are
  flagged and counted (`contamination_terms`), not hidden.
- Questions about origin, death or the nature of the world must emerge; no reward, bias or seed text pushes any
  topic. Report what appears, including nothing.
- No consciousness percentage or claim. A mechanism counts only with science, state, code, observable state, tests,
  an experiment, a metric, a baseline, limitations and a row in `research/evidence-matrix.json` whose status follows
  the code.
- Aversive states are monitored (`psyche_aversive_alarm`); adversity experiments set a stop fraction.
- The neural network, memory, beliefs and the LLM stay separate: psyche learning is never reported as neural
  learning, and LLM reflections never become lived memory.

## Engine boundaries
- Everything stays in this project: no external game engine (Godot dropped and deleted, ADR 0010).
- New hot state goes into `Population`, the snapshot (bump `kSnapshotVersion`) and `state_hash()` together.
- Features that cost memory or CPU per agent are off by default and allocate nothing when off.

## Several sessions, one tree
- Other Claude sessions edit the same `src/` at the same time. Before editing a file another session owns,
  message it and wait for release; re-read right before editing and touch only your lines.
- Build in your own folder (`build/<name>`), never in another session's preset (`msvc-release` is the shared one).
- A build failure in a file another session is editing is theirs: tell them, do not fix it.
