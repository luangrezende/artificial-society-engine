# ADR 0008 — One host boundary for every front end (REPL, ImGui viewer, Godot)

Status: accepted · Date: 2026-12-04

## Context
The engine had one front end, a line REPL that owned the simulation thread. A desktop viewer is wanted now and a
Godot client (Phase 5, isometric low-poly diorama) later. Each of them needs the same things: run and pause the
clock, read the world without stalling it, inspect agents and change settings.

## Decision
- `include/ase/host.hpp` (`ase::Host`, target `ase_host`) is the only API a front end uses. Its public types come
  from `include/ase` alone (`view::Frame`, `view::Summary`, `Setting`), so a client never includes engine headers.
  The implementation is a pimpl; the library is position-independent so a GDExtension can link it into a shared
  library.
- The simulation runs on the host's thread. Clients read immutable snapshots (`frame()`, `summary()`,
  `watch_output()`) published by that thread at a capped rate (60 frames/s, 4 summaries/s by default). Asking for
  data never takes the simulation lock, so a slow tick (a `barrier` waiting on the model) cannot freeze a UI.
- Control is queued: `play`, `pause`, `step(n)`, `set_speed`, live settings and `watch` reach the world at the next
  tick boundary. `execute(line)` keeps the full REPL command set for consoles and is synchronous by design.
- Settings carry their own schema (key, label, group, type, bounds, options) and an apply class: `Live` (read from
  `state.cfg` every tick: communication limits, saturation policy, decision lag, memory items, persistent memory,
  autosave) or `Restart` (world, population, cognition mode, inference). `restart()` checks the inference backend
  before it replaces the current world, so a failed restart keeps the running one.
- `frame_to_json` gives a stable JSON form of a frame for tools, tests and engine bindings.
- Renderers draw in their own style from tile coordinates. The ImGui viewer (`apps/viewer`, Dear ImGui 1.93.1 +
  GLFW 3.4 + OpenGL 3) is the reference client; it is built with `ASE_BUILD_VIEWER` (default ON, OFF on Linux CI).

## Godot integration (dropped)
A Godot client was planned here and started in ADR 0009; the owner chose to keep every front end inside this
project, and the real-scale 3D map lives in the ImGui viewer instead (ADR 0010).

## Consequences
- Live settings change a running world, so a run edited live is not reproducible from its seed alone. Each change
  that takes effect is written to the `settings` table of `history.db` as a JSON patch stamped with the tick it
  preceded, and `ase replay` applies it before that tick. The REPL `step` applies a pending change before its first
  tick, so the stamp does not depend on thread timing.
- Frames are full copies; at 10^5+ agents a client should lower `max_frames_per_second` or a delta format is needed.
