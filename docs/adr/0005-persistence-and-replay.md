# ADR 0005 — Versioned binary snapshots + SQLite history + decision replay

Status: accepted · Date: 2026-12-04

## Decision
- **Snapshot**: the full `WorldState` (world, agents, memories, relationships, groups, proposals, ledger,
  counters, RNG state, config) in one binary file: magic, version, length, payload, CRC32. Written to `.tmp`,
  previous file kept as `.bak`, then renamed. Load rejects bad magic, version mismatch, truncation and checksum
  failure. Decisions still in flight are not stored; those agents ask again after restore.
- **History**: SQLite (WAL, `synchronous=NORMAL`) with tables `runs`, `events`, `decisions`, `metrics`. Rows are
  queued and committed in batches on a writer thread. A restored world writes a history of its own (see the
  amendment on resumed worlds).
- **Replay**: every decision row stores requested tick, applied tick and the structured decision. `ReplayCognition`
  re-applies them at the same ticks, so a run whose decisions arrived at timing-dependent moments is reproduced
  exactly (test `Replay.AsyncModelRunIsReproducedFromTheDecisionLog`). Within a tick, decisions are applied in
  agent-id order and any randomness used while starting an action comes from a per-agent stream, so arrival order
  inside a tick does not matter.

## Amendment — apply batches and fresh histories
Status: accepted · Evidence: tests `Replay.AsyncModelRunIsReproducedFromTheDecisionLog`,
`EventLog.LogFromAnOlderSchemaFailsAtOpenWithAClearError`, `EventLog.AFreshRunSetsAsidePreviousHistoryInsteadOfAppending`;
`runs/probe-hybrid-100-v2` replayed to the same state hash

- A tick can apply decisions in several batches (before and after the clock waits for late answers), and what the
  second batch sees depends on the first. Each decision row now stores its apply batch, and replay applies by
  (tick, batch). Requests still unanswered when the log ends stay pending in replay, as they were in the run, and
  are reported as "unanswered at log end".
- The history schema is checked when the log opens; a log from an older build fails with "incompatible with this
  build" instead of failing later on the writer thread. A writer failure rolls back its batch, is counted
  (`db_rows_dropped` in the run summary) and reported once.
- A fresh run in a directory that already holds `history.db` renames it to `history-<stamp>.db` instead of
  appending a second run to it.

## Amendment — language reflections
Status: accepted · Evidence: tests `Psyche.RunWithLanguageReflectionReplaysToTheSameStateFromItsLog`,
`Psyche.RecordedReflectionsFlagAQuestionTheOriginalRunNeverAsked`; `runs/replay-reflection` (`gemma4:e4b`, seed 3,
3 days: two live runs `d69fbc54a2b43e28` and `0d1b4be218f47c2d`, the replay of the first `d69fbc54a2b43e28`)

- A language model gives different answers to the same prompt, so a run with `psyche.reflection` (ADR 0013) is not
  reproducible from its seed. Every reflection exchange is written to the `reflections` table of `history.db`
  (tick, agent, hash of the request, model, answer, error, latency, tokens) in the order it was asked.
- `ase replay` serves those answers back in order (`RecordedBackend`). A request whose hash differs from the
  recorded one counts as diverged, and a request after the recording ran out as unanswered; either makes the
  replay exit 4, like a decision divergence.

## Amendment — resumed worlds write elsewhere
Status: accepted · Evidence: test `Snapshot.ResumingARunNeverWritesIntoTheRunItCameFrom`; `ase run --load` on a
60-person 05c run (seed 2, two days, then two more): the original `history.db` and `society.snap` hash the same
before and after, and the resumed world ends on the same state hash as four straight days (`d23c72ff8a34137c`)

- Loading a snapshot used to open the log in the snapshot's `output_dir` and delete rows from the snapshot's tick
  on. That rewrote the history of the run it came from: an autosave from the middle lost what followed it, and a
  final snapshot got new ticks appended to a measured run.
- A loaded world now writes into `<snapshot folder>/resumed-t<tick>` (`-2`, `-3` if taken), or into
  `SimulationOptions::resume_dir` (`ase run --load ... --out dir`); naming the original folder is refused. Its
  `output_dir`, history, autosaves and summary all go there. The folder is created only when the world steps or
  saves, so a world that is only looked at (viewer, REPL) writes nothing.
- The new history starts with the rows stamped before the snapshot tick, copied from the original, which is only
  read. A snapshot saved by the resumed world therefore has its whole past next to it, and replay still sees every
  decision from tick 0.
