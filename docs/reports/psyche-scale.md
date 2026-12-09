# Psyche at scale — 10, 100 and 1,000 agents (PEND-024)

Date: 2026-12-05. Ryzen 7 7800X3D (8C/16T), 32 GB RAM, Windows 11, MSVC Release, single-threaded tick. Other sessions
were running experiments on the same machine, so absolute times carry contention noise.
Command: `ase bench-psyche --config benchmarks/psyche-scale.json --sizes 10,100,1000 --days 15`.
Raw data: [`benchmarks/results/bench-psyche.json`](../../benchmarks/results/bench-psyche.json); the run before the
changes below: [`bench-psyche-before-2026-12-05.json`](../../benchmarks/results/bench-psyche-before-2026-12-05.json).

## What is measured
Established village (`benchmarks/psyche-scale.json`), learning networks, every non-language psyche mechanism of arm
E0 (ADR 0013), 15 days, no LLM reflection, no history log, no autosave. Three arms on the same seed:
- **off**: psyche disabled;
- **cost**: every mechanism running, `bias_scale = 0` (the psyche does not shift option scores);
- **full**: the configured psyche, behaviour included.

The psyche's cost is the wall time spent inside its entry points (`PsycheSystem::busy_ms`: before a decision,
decision applied, event, daily) over the run's tick time, both measured in the same run. Each arm runs 3 times; the
median is reported.

Time per living agent between arms (`agent_us`, "overhead" in the raw data) is not used. The arms follow different
lives, because intrinsic reward reaches the network even with `bias_scale = 0`, and under contention it moved between
−35% and +100% from run to run.

## Results
| Agents | Psyche share of tick (cost / full) | Psyche memory per person | Most questions / hypotheses / goals in one person |
|---:|---:|---:|---:|
| 10 | 6.0% / 5.8% | 18 kB | 7 / 7 / 10 |
| 100 | 7.5% / 7.4% | 23–24 kB | 49 / 13 / 8 |
| 1,000 | 8.7% / 8.3% | 26–27 kB | 64 / 12 / 12 |

Conservation held in every run. Snapshot figures are in [Snapshot](#snapshot-pend-033); the figures in this table
were measured before the snapshot change.

At 1,000 agents the time inside the psyche splits as follows: before a decision 59%, event 27%, decision applied
13%, daily 2%.

## Changes made while measuring
- **Questions had no cap.** People asked one question per death they witnessed and never dropped any: 206–230
  questions per person in 15 days at 1,000 agents. Questions are now capped at 64, hypotheses at 32 and goals at
  16 (`forget_settled`):
  - closed questions, refuted or abandoned hypotheses and inactive goals go first, then the oldest lived question;
  - language (Reflected) questions and hypotheses are never dropped, because they are the record of the Reality
    Inquiry Experiment;
  - the caps are above what any person reached in the 10-agent experiments, so those runs are unchanged.
- **Before-decision work.**
  - The overall success rate is computed once per decision, not once per option.
  - Each option's success prediction is computed once and shared by the world-model and metacognition terms.
  - The other person's most likely next action is updated incrementally.
  - The ranking buffer is reused instead of allocated.

  All four give bit-identical results (`state_hash` 38c14695430ad592 for 100 agents and 3 days, before and after).
  Reusing the slot of the forgotten person in theory of mind was faster but changed which models survive ties, and
  through intrinsic reward the decisions; it was reverted.
- **Snapshot.** The psyche was saved as one JSON document of 72–75 MB at 1,000 agents: 0.5–0.9 s to build it,
  0.6–0.8 s to write it out, 1.5 s to parse it back.
  - First step (`kSnapshotVersion` 8): the bulky numeric parts were packed field by field and the rest stayed JSON:
    85–88 → 42 MB, and saving went from 1.4–4.1 s to 0.50–0.55 s. That was still about 40% of a simulated day.
  - Second step: see [Snapshot](#snapshot-pend-033).

Before the changes, the psyche share was 10.1–10.6% at 100 agents and 10.6–10.8% at 1,000.

## Snapshot (PEND-033)
From `kSnapshotVersion` 9 the whole psyche is binary (`src/psyche/persist.cpp`). One field list per type serves
both writing and reading, so a field cannot be saved and then forgotten on load. The test
`Psyche.PackedSnapshotFormKeepsTheWholePsycheAndRejectsATruncatedBlob` compares the full psyche dump after a
round trip; it fails when any one field is left out of its list.

Raw data: [`benchmarks/results/psyche-v9/bench-psyche.json`](../../benchmarks/results/psyche-v9/bench-psyche.json)
(same command and config). Save time is the median of 5 saves after a warm-up and load time the median of 3; both
include the disk. "Psyche blob" is the CPU time to build or read the psyche part alone, with no disk.
"Day" is 144 ticks × that run's mean tick time.

| Agents | Arm | Snapshot | Save | Load | Psyche blob | Blob build / read | Save ÷ day | Blob build ÷ day |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 10 | off | 0.29 MB | 11.6 ms | 1.3 ms | — | — | 54.5% | — |
| 10 | cost | 0.55 MB | 13.1 ms | 2.2 ms | 0.26 MB | 0.4 / 0.3 ms | 47.4% | 1.5% |
| 10 | full | 0.53 MB | 14.0 ms | 2.3 ms | 0.24 MB | 0.4 / 0.1 ms | 58.4% | 1.7% |
| 100 | off | 2.0 MB | 29.5 ms | 25.4 ms | — | — | 12.6% | — |
| 100 | cost | 4.5 MB | 88.7 ms | 24.3 ms | 2.5 MB | 9.0 / 4.6 ms | 29.9% | 3.0% |
| 100 | full | 3.9 MB | 31.6 ms | 19.2 ms | 2.1 MB | 3.9 / 4.5 ms | 11.7% | 1.4% |
| 1,000 | off | 14.8 MB | 98 ms | 70 ms | — | — | 4.3% | — |
| 1,000 | cost | 35.6 MB | 227 ms | 197 ms | 20.8 MB | 56 / 29 ms | 10.7% | 2.7% |
| 1,000 | full | 34.6 MB | 160 ms | 154 ms | 19.9 MB | 38 / 16 ms | 9.0% | 2.1% |

At 1,000 agents the psyche was 72–75 MB of JSON in v7 and took 0.5–0.9 s to build. It is now 20 MB, built in
38–56 ms. Loading the snapshot went from 0.66–0.81 s to 0.15–0.20 s.

Acceptance was "snapshot with psyche ≤ 10% of the tick time of one autosave interval", with the default interval of
1 day and 1,000 agents:
- full arm (the configured psyche): 9.0%;
- cost arm: 10.7% for the whole snapshot. The psyche adds 128 ms over the off arm (6.1% of the day), and building
  the psyche blob takes 2.7%. The rest is the world snapshot and the disk.

The world part is noisy on this machine: the off arm saved in 47 ms in the PEND-024 run and in 98 ms here, under
contention from other sessions. At 10 and 100 agents the fixed cost of the world snapshot dominates (54% of a day at
10 agents with the psyche off); the psyche part is 1.4–3.0% of the day at every size.

## Limits
- A snapshot's fixed cost (world, file, disk) is a large share of a day for small villages, psyche or not; the
  autosave interval can be raised there if it matters.
- Measured to 1,000 agents. Per-person memory is bounded by the caps (life 256, predictions 128, others 24,
  questions 64, hypotheses 32, goals 16), so memory grows linearly with population; 10,000 and more were not run.
- The share is wall time on a shared machine; the three repetitions agreed within 0.3 points in the final run.
