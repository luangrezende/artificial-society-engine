# Roadmap

Levels of proof used below: implemented → compiled → tested → run with a real LLM → measured at scale.

## Current focus — Phase 10: Genesis, The First Ten (owner brief 2026-12-06, ADR 0016)
Ten individuals in a small natural world, learning what matter does and solving their own problems with primitive
acts, before any further civilization work. Lab: `src/genesis/`, `ase genesis-lab`; report:
[genesis-first-ten.md](docs/reports/genesis-first-ten.md).
- [x] 10.0 Audit of the brief against the engine (report §1); innate / pre-programmed / acquired table (report §3).
- [x] 10.1 Universe: ground, water, vegetation, wood, stone, earth, leaves, fibre, food; temperature, rain, wind,
      day and night, seasons; ten material properties with per-piece variation, mixing and wetting. Tested.
- [x] 10.2 Primitive acts (18) validated by the world; compositional structures (support, spans, ties, load, wind,
      decay) with shelter computed from the pieces. Tested.
- [x] 10.3 One Mind: beliefs with evidence and provenance, hypotheses, learned stability and shelter models, own
      value network, goals, autobiography, save/load with identical continuation. Measured (5 seeds).
- [x] 10.4 Two Minds: telling (trust-weighted), teaching structural outcomes, demonstrations, trust revised by lived
      evidence. Measured (5 seeds); no established effect for a pair.
- [x] 10.5 The First Ten and the Discovery Experiment: learning × frozen × recipe × no-social, 5 seeds, 30 days.
- [x] 10.6 Long-Term Observation: 360 days × 5 seeds × learning, frozen, nosocial (`docs/reports/genesis-longrun.md`); shelter gap holds, exploration ends by day 90, half the people starved in the cold until each person remembered a bush they found bare (PEND-154: deaths 71 → 7).
- [x] 10.7 Observatory for the lab in the viewer (brief §13; PEND-148): `ase-viewer --genesis`, 2D and 3D map (PEND-153).
- [ ] 10.8 Language: one model per person, owner's choice A (`docs/genesis/llm-per-person.md`), prior
      probe and a language arm (PEND-149).
- [ ] 10.9 Groups, shared practices and interpretation of events from the general mechanisms, without pushing any
      (brief §11; PEND-150).

## Suspended (preserved, not deleted — brief §2)
Everything below stays built, tested and runnable. Its expansion is suspended until the First Ten justify it:
massive populations (Phase 3, 4, 6d), cinematic rendering (ADR 0015 follow-ups, PEND-142–144, 147), urban growth
and the growing city (Phase 6e, 9.9, PEND-088–095, 118–140), economy, regime and institutions (Phase 9,
PEND-096, 133–138, 146), industrial production, and any cloud model. Runs in progress elsewhere are not stopped.

## Phase 0 — Discovery
- [x] Hardware, toolchain and inference audit ([report](docs/reports/phase0-environment.md))
- [x] Architecture and ADRs 0001–0007
- [x] First real local inference on the RTX 4090 (`gemma4:e4b`, 48 decisions, 100 % valid with per-action schema)
- [x] C++ toolchain installed (MSVC 14.50, CMake, Ninja; [report](docs/reports/phase0-environment.md))
- [x] `llama-server` b12977 + four GGUF models 0.8B–4B benchmarked against Ollama
      ([report](docs/reports/inference-benchmark.md)); llama-server throughput ceiling still open (PEND-002)

## Phase 1 — Proof of Life (10 agents) — run with a real LLM
- [x] World (seeded terrain, river, forests, rocks, bushes, fields, village with houses, storehouse, well, plaza),
      clock, day/night, temperature, regrowth
- [x] Agents: identity, Big Five + 8 extra traits, needs, emotions, inventory, skills, home
- [x] 21 actions with preconditions, durations, costs, effects; conservation ledger
- [x] Local perception, memory (episodic, places with provenance, strategy values), consolidation and forgetting
- [x] LLM decisions through local server with constrained decoding; utility baseline; hybrid router
- [x] Snapshots, SQLite history, replay, REPL
- [x] Compiled with `/W4`, unit and simulation tests pass (`scripts\build.ps1 -Test`)
- [x] `experiments/proof-of-life.json` with `gemma4:e4b`, every decision by the model: 604 decisions, 100 % schema-valid,
      99.2 % accepted by the world, resources conserved ([report](docs/reports/proof-of-life.md))

## Phase 2 — First Society (100 agents) — compiled and tested
- [x] Talk, share information, trade proposals/acceptance, gifts, help requests, groups, commons storehouse
- [x] Inference scheduler: priority, aging, bounded queue, saturation policies
- [ ] Run experiments 01–10 over ≥ 3 seeds each; report

## Phase 3 — The Thousand
- [x] Batching through server slots, priorities, backpressure, exports, all three modes
- [ ] `experiments/the-thousand.json` with real inference; long stability run; benchmark report
- [x] Engine cost measured from 10 to 1,000,000 agents ([report](docs/reports/scale-benchmark.md))
- [ ] Decide native llama.cpp integration vs server (ADR 0003): servers measured, native path waits for the
      server profile (PEND-002)

## Phase 4 — Mass Intelligence (design only)
- Parallel needs/actions (per-chunk), SIMD over SoA fields, regional simulation levels of detail,
  adaptive cognition budgets, GPU-side utility policy. Gate each on `bench-scale` numbers.
- [x] Hot paths cut (A* storage, bounded nearest-people scan): −27% at 10^5, −30% per agent at 10^6, same
      `state_hash` (`docs/reports/scale-benchmark.md`). Flecs/Tracy/oneTBB re-evaluated in ADR 0007.

## Phase 5 — Visual World
- [x] Front-end boundary `ase::Host` and ImGui viewer (ADR 0008).
- [x] Isometric low-poly diorama style in the viewer (flat fallback).
- [x] Real-scale 3D map inside the viewer: 1 tile = 10 m, CC0 low-poly models, sun and shadows by time of day,
      pan, zoom, quarter turns, picking (ADR 0010). Godot client dropped.
- [x] Agent inspector from structured `view::AgentDetail` (decisions, memory, places, relationships, prompt) in
      Portuguese instead of REPL text.

## Phase 6 — Living Society (in progress: 6a + 6b first, owner decision 2026-12-04)
Calendar: compressed and configurable, default one year of life per simulated day.

The owner wants a society that grows: people age, pair up, have children and die of old age; they build houses,
roads and whole neighbourhoods; and the world is large enough to read as real scale. Each slice keeps the engine's
rules (the world validates, nothing social is scripted) and lands with tests, snapshot, `state_hash()` and viewer
support together.
- [x] 6a Demography: life stages (child, adult, elder), ageing on a configurable calendar, pair bonds that agents
      choose from affinity and trust, conception and birth limited by food and housing, inherited and mutated
      traits, genealogy, children fed by their household, natural deaths. Population is no longer fixed.
      Tested and seen in the viewer ([report](docs/reports/pend006-living-society.md)).
- [x] 6b Construction and roads: buildings as projects that need materials and days of labour (storehouse, well,
      fields by sowing); roads as built tiles that make walking faster; pathfinding around water that prefers roads.
      House sizes and the workshop moved to 6e (owner decision 2026-12-05).
- [x] 6c Settlements: plots chosen next to roads and neighbours, so streets and districts emerge from behaviour;
      crowding pushes households to found new hamlets. Measured: a village of 60 has 12.6 ± 2.8 places and
      2.6 ± 1.5 hamlets by day 60 (n = 10); `world.street_plots` (scored plots) adds nothing established
      ([report](docs/reports/pend006-living-society.md)).
- [ ] 6d Scale: larger maps (kilometres), simulation levels of detail far from the camera, time compression.
- [ ] 6e Work and economy: farming cycles, crafts and tools (workshop), house sizes, specialisation, teaching skills.

## Phase 7 — Individual Brain & Digital Life (owner brief 2026-12-04, ADR 0012)
The civilization must follow from individuals who develop through what they live. Order follows the brief.
- [x] 7.0 Audit: [CIVILIZATION_MODEL.md](CIVILIZATION_MODEL.md) (state per domain).
- [x] 7.1 Individual brain: digital genome with inheritance and mutation, 8 motive drives with reward vectors and
      bounded drift, one trainable network per agent (1k/10k/100k parameters measured, `ase bench-brain`), TD +
      replay, frozen control, snapshot v3, `inspect mind`. Tested (`test_brain`, `test_motivation`, `test_mind`).
- [x] 7.2 Ten agents learning to survive: measured on 60 paired seeds after fixing five learner defects; individual
      learning still lowers survival against frozen networks (−3.5 ± 1.4 alive), with causes
      ([report](docs/reports/pend012-learning-vs-survival.md)). Lessons about death need others or inheritance
      (PEND-015, 7.4–7.6).
- [ ] 7.3 Personality that changes with experience (temperament vs current, history), personal goals with progress.
- [ ] 7.4 Social learning (imitation, teaching) and knowledge with provenance beyond places; general beliefs.
      Started: lessons from the deaths of people one knew, parents teaching children, heritable trust in learning;
      no survival effect measured; a heavier body (`motivation.body_weight`) makes learning cost more
      ([report](docs/reports/pend015-lessons-across-lives.md), PEND-015).
- [ ] 7.5 Groups and rules without initial institutions; then culture, economy, technology on top.
- [ ] 7.6 Generations over long horizons; brain levels of detail for 10^5–10^6 agents.

## Phase 8 — Individual cognition and Reality Inquiry (owner briefs 2026-12-04, ADR 0013)
- [x] 8.0 Research base: `research/` (verified sources, evidence matrix, literature review, limitations).
- [x] 8.1 Psyche per agent: world and self models, metacognition, curiosity, hypotheses, autobiography, theory of
      mind, imagination, goals, workspace, aversive monitor; snapshot v5; `test_psyche`.
- [x] 8.2 Grounded reflection through the local LLM with epistemic isolation and citation validation.
- [x] 8.3 Reality Inquiry arms A–F at 10 agents ([report](docs/reports/reality-inquiry.md)).
- [ ] 8.4 Arm G (law change), twin, personality, moral dilemma, cultural transmission experiments; 100 / 1000 agents.
- [x] 8.5 Mind tab in the viewer (`apps/viewer/mind_panel.cpp`, between Brain and Personality).

## Phase 9 — The 21st century: a modern village of 10 (owner decision 2026-12-05)
- [x] 9.1 Scenario `modern_village` as the default (`config/default.json`; the old default is
      `config/established-village.json`): five homes, market, town hall, church, clinic, school, fields.
- [x] 9.2 Economy with money: jobs and shifts, wages and taxes, treasury, benefit, pensions, market with prices from
      stock, imports and exports, money ledger checked with conservation, inheritance.
- [x] 9.3 Politics: candidacy, election of a mayor, laws on tax and benefit voted by everyone, records.
- [x] 9.4 Culture (four values that drift in conversation), school, clinic, church, leisure; phones, computers, cars.
- [x] 9.5 Twelve actions in instincts, observation, prompt, per-observation schema and parser; snapshot v11 and
      `state_hash`; `test_modern` (14 tests); experiment `16a-modern-baseline`.
- [x] 9.6 Viewer and REPL: Política, Economia, Cultura, Tecnologia, Instituições and the person's economy, values and
      schooling show the modern state; REPL `economy` and `inspect` print it.
- [x] 9.7 Hybrid run with the local LLM, seeds and a control (instincts only) to see which institutions people use
      (5 seeds, 12 days: `docs/reports/pend079-modern-village.md`; PEND-079).
- [x] 9.8 Modern activity colours on the 3D map.
- [ ] 9.9 3D models for the new buildings (PEND-078).
- [x] 9.10 A town of 10,000 in neighbourhoods (own market, prices, clinic, school, church), start money and a seeded
      rich group from the config, daily macro series; experiments `17a-macro-equal` / `17b-macro-rich`
      (`docs/reports/macro17-ten-millionaires.md`).

## Not yet implemented (by design for v0.1)
Credit instruments, embeddings-based memory retrieval. Reproduction, ageing, construction beyond houses,
roads, pathfinding and teaching moved to Phase 6.
