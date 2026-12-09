# ADR 0010 — Real-scale 3D map inside the ImGui viewer

Status: accepted · Date: 2026-12-04 · Supersedes ADR 0009

## Context
The owner wants the society shown at real scale: lit low-poly models, cast shadows, people small next to houses and
trees. ADR 0009 started a Godot client for that. The owner then chose to keep the existing viewer and its interface
exactly as they are and to keep everything inside this project, without an external engine.

## Decision
- The viewer's map becomes a 3D scene rendered by our own OpenGL 3.3 code (`apps/viewer/scene3d.cpp`, entry points
  loaded through GLFW in `gl3.cpp`, no loader library). It renders into an MSAA framebuffer that ImGui draws as an
  image, so the layout, panels and controls around it do not change.
- Scale: one tile is 10 m, a person 1.7 m, a house about 8 m, trees 6–12 m. Terrain is built per 16×16-tile chunk
  with heights per terrain type and colours blended within the same terrain family; water is a plane.
- Models: Kenney nature and suburban kits (CC0, `assets/kenney`) baked at build time by `tools/bake_models.py`
  (standard-library Python) into one vertex-coloured pack, `models.bin`, next to the executable. Houses are baked
  once per palette variation. Repeated things are instanced (one draw per model).
- Light: the sun follows the frame's time of day; a 4096 shadow map with 3×3 PCF, hemisphere ambient and a contact
  darkening term at the base of props.
- Same contract as the flat diorama (`draw`, hover, click, fit, rotate, zoom), which stays as the fallback when
  OpenGL 3.3 or the model pack is missing; the reason is kept in `fallback_reason()`.

## Consequences
- Building the viewer needs Python 3 for the model pack; without it the build warns and the viewer uses the flat map.
- No Godot editor, GDExtension or godot-cpp download in the build; the Godot client files are removed.
- Movement is interpolated for the picture only; walking speed in the engine stays a simulation abstraction.
