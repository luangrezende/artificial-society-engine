# ADR 0009 — Godot 3D client at real scale

Status: superseded by ADR 0010 · Date: 2026-12-04

## Context
The owner wants the society shown as a real-scale low-poly diorama: lit 3D models, cast shadows, small people next
to houses, trees and props, the kind of look a 2D ImDrawList renderer cannot reach. ADR 0008 already made
`ase::Host` the only front-end boundary and planned a Godot client for Phase 5. The owner chose to start it now.

## Decision
- **Engine and bindings.** Godot 4.7 (portable editor and export templates under `tools/godot/`, not installed
  system-wide) with a GDExtension built from `apps/godot_ext/` by CMake against godot-cpp v10 (FetchContent, pinned
  commit and hash, `api_version` 4.7). The extension links `ase_host` and includes only `include/ase/*`; the engine
  stays untouched. The built library goes to `godot/bin/`; the Godot project lives in `godot/`.
- **Node API.** One node, `AseSociety`, owns a `Host`: `open(config)`, `play()`, `pause()`, `step(n)`,
  `set_speed(tps)`, `restart()`, `set_setting(key, value)`, `settings()`, `summary()`, `execute(line)`,
  `watch(cmd)`. Frames cross as packed arrays (positions, destinations, action ids, needs, colours) rather than one
  Dictionary per agent, so 1,000 agents cost a few array copies per frame. A `frame_changed` signal fires when
  `frame_serial()` moves.
- **Scale.** One tile is 10 m. A person is 1.7 m tall, a house fits an 8 m footprint, trees are 6–12 m. Movement is
  interpolated across the tick using `dest_x/dest_y`; the engine's walking speed (3 tiles per 10-minute tick) is a
  simulation abstraction and is not changed to match the picture.
- **Scene.** Terrain is generated per 16×16-tile chunk as an `ArrayMesh` with flat-shaded faces and gentle height
  per terrain type; water is a separate plane. Repeated things use `MultiMeshInstance3D`: trees and bushes per
  forest/bush tile (several per tile, seeded by tile position), rocks, crop rows and people (one instance per agent,
  colour from activity, needs or mood). Buildings are scenes chosen per kind with a variant from the building id.
  Paths are decoration only: tiles that agents cross often turn into dirt paths, so roads come from behaviour rather
  than from data the engine does not have.
- **Look.** `DirectionalLight3D` with soft shadows driven by the frame's time of day, a sky that follows it, SSAO,
  and an orthographic isometric camera (pan, zoom, quarter turns, follow an agent) with a perspective option.
- **Assets.** CC0 packs from Kenney (City Kit Suburban, City Kit Roads, Nature Kit, a character pack) under
  `godot/assets/kenney/` with their licence files. No third-party artwork is copied or imitated.
- **UI.** Godot `Control` nodes reproduce the viewer's layout A with the toggle to HUD B, Portuguese copy from the
  same texts as `texts_pt.hpp`, and the settings drawer built from `settings()`.
- The ImGui viewer stays as the light, dependency-free client and the reference for behaviour.

## Consequences
- A second toolchain (SCons is avoided by building godot-cpp with CMake) and binary assets enter the repository.
- `godot/bin/` must be rebuilt when `ase_host` changes; `run.cmd` gains a target for the Godot client.
- The client is Windows-first; Linux CI keeps building the engine without it.
