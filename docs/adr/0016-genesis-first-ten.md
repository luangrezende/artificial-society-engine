# ADR 0016 — Genesis: The First Ten

Status: accepted (owner brief `prompts/GENESIS — THE FIRST TEN.md`, 2026-12-06)

## Context

The engine grew towards a civilization: 1M-agent scale, a modern town with money, elections, a socialist regime,
200-year runs, an atmospheric renderer. The owner now wants individual intelligence validated before any of that:
ten people in a small natural world, who learn what matter does, solve their own problems with primitive acts, and
pass knowledge on. Existing systems stay (nothing deleted) but stop growing.

The existing simulation is built for scale: tile resources, a recipe table of buildings (`world/buildings.cpp`:
"12 wood + 6 stone = house"), a SoA `Population`, a 21-version binary snapshot shared by several sessions. A world
of loose pieces with physical properties and compositional structures does not fit there without touching every
hot file other sessions edit.

## Decision

1. **A separate laboratory, `src/genesis/`, inside `ase_engine`.** It reuses the engine's RNG, types, weather
   (`world/weather.hpp`: sky, temperature by hour and season), the per-agent value network (`brain/BrainSystem`,
   ADR 0012) and `Provenance` (ADR 0013). It does not touch `Simulation`, `Population`, the snapshot or the modern
   village. CLI: `ase genesis-lab`.
2. **The engine is the universe, people are the intelligence.** Four layers never mix:
   - *physical truth*: `genesis/matter` (10 properties per matter on a 0..1 scale, natural variation per piece,
     mixing, wetting), `genesis/nature` (ground, pieces, fire, rain, wind, day/night);
   - *structure*: `genesis/structure` — pieces placed upright or flat at a height; support, spans, ties, load
     flowing down, wind push, decay; shelter (rain, wind, insulation, capacity) computed from what is there, never
     from a label;
   - *individual knowledge*: `genesis/mind` — beliefs per (matter, property) with mean, variance, evidence count and
     provenance; an evidence log; a learned stability model and a learned shelter model; hypotheses; goals;
     autobiography; trust in each other person;
   - *graphics*: untouched. A future renderer maps built elements to existing assets or simple procedural geometry;
     it never changes physics (brief §7).
3. **Primitive acts only** (`Act`): explore, look, separate (harvest/cut/dig), pick, drop, place (stack, support,
   cover), bind, test (bend, soak, burn, load), kindle, mix, eat, drink, rest, sleep, tell, demonstrate, teach.
   Each has preconditions checked against the world, a duration, an energy cost and observable results. Nobody
   runs code or names a design; the world validates every act.
4. **The learning loop is explicit and measurable**: need or curiosity → observation → hypothesis (prediction from
   the current belief) → plan (choose the act whose predicted outcome, under the person's own models, is best) →
   experiment → result (engine) → reward (valued with the person's own weights) → memory → belief / model / network
   update → different choices.
5. **Discoveries are recorded by the engine from consequences** (a belief that converged on the truth, a cover that
   kept rain off its builder, a raised flat with no post under it standing for a day (a span between posts or a tied cantilever), a tie that held against wind, a fire, a mixture),
   with author, evidence ids, elements and measured consequence. Words never count as a discovery. A belief that
   converges on a wrong value is recorded as a misconception.
6. **Controls** (`genesis_lab.arm`): `learning`; `frozen` (evidence is gathered but beliefs, models and the network
   never update); `recipe` (true typical properties known from birth plus a known hut design — the "prior
   knowledge" condition that stands for what a pre-trained language model would bring); `social=false` (no telling,
   teaching or demonstrating).
7. **No LLM in the lab yet.** The decision layer is innate drives + the person's own value network + their learned
   models. Language comes with one model per person, the owner's choice (`docs/genesis/llm-per-person.md`,
   PEND-149), and enters as one more arm so pre-trained knowledge can be told apart from
   what was learned in the world.

## Consequences

- One Mind, Two Minds and The First Ten run in seconds per simulated month, so experiments use many seeds.
- Two worlds exist side by side: the scale simulation (preserved, frozen in scope) and the lab (growing). Bringing
  the lab's matter, structures and beliefs into the main simulation is a later decision, not assumed.
- The lab has its own JSON save (`lab.json`, format `ase-genesis-lab` v1) and `state_hash` (FNV-1a of the save);
  a resumed run reproduces a straight run exactly (`runs/genesis/persistence`).
- The viewer shows the lab in `ase-viewer --genesis` through its own host feed (`include/ase/genesis_host.hpp`,
  `genesis_view.hpp`; ADR 0008): a 2D top-down map and a 3D map of its own (`apps/viewer/genesis_scene.*`; the
  city's `Scene3D` reads 10 m lots and building kinds, not 1 m pieces), the ten, the event log and each person's
  beliefs next to the engine truth.
- Approximations are deliberate and documented in `docs/reports/genesis-first-ten.md` (cell = 1 m, two
  orientations, flats on a single post tip unless tied, layered flats pass load, canopy cover 50 %).
