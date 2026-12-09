# ADR 0014 — Individual observatory in the viewer

Status: accepted · Date: 2026-12-04 · Builds on ADR 0008 (host boundary) and ADR 0010 (map in the viewer)

## Context
The owner asked to turn the viewer into a lab for watching artificial life with the individual at the centre:
search and filter the population, inspect one person in depth, compare people, read society-wide views, follow a
timeline of what happened, and do it from 100 to a million people without slowing the simulation. The audit found
that some numbers on screen looked wrong but were not bugs: births vanished from the feed because the frame's event
buffer keeps only recent events, "0 hostile" was a true count (no tie ever reached the hostility threshold), decision
counters ignored the neural source, validity showed 100% before any decision, and deaths by old age came fast
because `life.days_per_year` defaults to 1.

## Decision
- **Feeds on demand.** The host publishes four immutable snapshots besides the frame and the summary, each only while
  something watches it: `watch_census` → `Census` (one POD `PersonRow` per person, names in shared 4096-name chunks),
  `watch_timeline(query)` → `TimelinePage`, `watch_society` → `Society` (histograms, pyramids, groups, daily samples),
  `watch_agents(ids)` → `AgentDetail` per watched person. Rates adapt: census every ≥ 500 ms or 20× its cost,
  society every ≥ 1 s or 20× its cost, frame interval widened to 20× its cost when frames get expensive.
- **Chronicle.** `Observatory` (in `src/simulation/observatory.*`) records notable events in a 200k ring, keeps
  births, deaths and couples forever, counts every category, and counts decisions per person and source. It is
  observation only: not in the snapshot, not in `state_hash()`. Test `ReadingTheFeedsNeverChangesTheWorld` and
  `HostWithFeedsRunsTheSameWorldAsHostWithout` hold this.
- **Queries off both hot threads.** `query_population` is a pure function over a census (`include/ase/population_query.hpp`);
  the viewer runs it on its own `PopulationWorker` thread.
- **Viewer layout.** Top bar (transport, clock with the life calendar, population, cognition chip with the active
  mechanisms, status, save, theme, console, settings); population explorer on the left; centre with the map and
  thirteen global views (`Center`); inspector on the right with thirteen tabs plus the psyche session's Mind tab;
  timeline at the bottom. Every side panel resizes and collapses; preferences persist in
  `%LOCALAPPDATA%\ArtificialSocietyEngine\viewer.json` (`ASE_VIEWER_PREFS` overrides the path).
- **Honesty on screen.** What the engine does not model (ethics, culture, politics, technology, currency, multi-step
  plans, reputation; beliefs and goals exist only with the psyche, ADR 0013) is shown as unavailable with the reason,
  never filled in. Unknown values show `N/D`. Memory and strategy statistics are labelled as such, never as neural
  learning.
- **Launch options** for reproducible captures without synthetic input: `--step`, `--select`, `--compare`, `--view`,
  `--tab`.

## Consequences
- Cost per feed is measured by `ase bench-observatory` (`benchmarks/results/bench-observatory.json`). The frame
  shares what does not change with the previous one: names in the census's chunks, and the terrain, capacity and
  road layers until a tile changes, so each frame copies only positions, needs and the amount on every tile. At 100k
  people a frame costs 19 ms against 27 ms for the census, at 1M 82 ms against 180 ms; the first frame of a world,
  which builds the layers, costs 52 ms and 202 ms. Every feed grows about linearly to 1M; there the engine's own
  tick (12.9 s after PEND-031, longer while other work shares the CPU) and initialisation (11 s) dominate, not the
  feeds, and the adaptive interval keeps the simulation moving.
- The chronicle, the decision tallies and the daily society samples stay out of the snapshot (the samples are written
  to the history as `day_sample` metrics rows). Loading a world rebuilds them from the
  `history.db` next to the snapshot (or the open log), up to the snapshot's tick: the snapshot at tick T holds ticks
  before T, so history stamped T or later is left out. A resumed world writes to a folder of its own (ADR 0005). Routine started and
  completed actions are not read. With 3000 people after 10 days (218k events, 690k decisions) loading takes 0.6 s
  instead of 0.2 s.
- The Brain tab explains the network's last choice unit by unit: the hidden activations for the input of the agent's
  last transition (`BrainSystem::hidden_activations`, the same pre-activation `train` uses), each unit's output weight
  into that action's value, its contribution, and the input weights as a heat map. The sum of the contributions plus
  the output bias is the value `forward` gives, which a test checks with and without action heads.
- Model use per person (answers that became decisions, prompt and generated tokens, mean and peak latency, queue
  wait) is summed as decisions are applied and rebuilt from the `decisions` table on load. Failed or unparseable
  attempts count only in the world total, because the scheduler does not attribute them.
- The Experiments view compares universes side by side from the `summary.json` files under a folder
  (`Host::read_runs`, read-only, three folders deep). Fields an older engine version did not write show `—`.
- `view::Agent` gained `approaching`, so a stale destination is never shown as where someone is going.
