# ADR 0015 — Atmospheric semi-realistic map renderer

Status: accepted · Date: 2026-12-06 · Builds on ADR 0008 (host boundary) and ADR 0010 (map in the viewer)

## Context
The owner approved a new art direction for the 3D map (lookdev canvas, sources in `tools/lookdev/`): a semi-realistic
isometric diorama with real light, soft shadows, haze and grade, in the spirit of STILL and Tiny Glade, instead of the
flat toy look of the Kenney kit. It had to stay inside our OpenGL 3.3 viewer (no external engine, ADR 0010), read only
`include/ase/host.hpp`, and never show state the engine does not have.

## Decision
- **Passes.** Shadow map → forward pass into a 4× MSAA RGBA16F target → resolve (colour and depth texture) → half-res
  SSAO from linear orthographic depth (only when zoomed in) → composite: depth-aware AO, distance fog behind the
  focus, low mist over the water level, rain streaks and snow flakes in screen space, ACES tone map, S-curve,
  saturation, split tint, vignette, grain, sRGB into the texture ImGui draws. Shaders live in
  `apps/viewer/scene3d_shaders.hpp`.
- **Light from the simulated minute.** `light_at(minute)` blends moon and sun by sun height, with warm low sun,
  morning mist after sunrise and a higher exposure at night. Street lamps on paved roads and door light of occupied
  buildings are the only night lights.
- **Lit windows are honest.** A per-tile occupancy texture holds how many awake people are inside a roofed building;
  windows glow from it, so a dark house is an empty or sleeping one.
- **Materials from the engine.** `Host::building_materials()` publishes the building table (wood, stone, brick,
  flats). `houses.cpp` composes each housing kind from parts (walls, openings with frames, sills and shutters,
  doors, chimneys, gable or flat roof, balconies) and picks wall and roof material from that recipe: brick → brick
  or plaster, more stone than wood → masonry, mostly wood → planks or half-timber; roof tile, slate or shingle the
  same way. No look is unlocked by era or progress; the recipe decides.
- **Procedural detail in the shader.** Vertex alpha carries a material code (glass, lamp, brick, plaster, timber,
  masonry, roof tile, slate, concrete, metal, thatch) and the fragment shader draws its pattern in world space,
  faded by screen-space derivatives so it never shimmers when far.
- **Vegetation.** Procedural broadleaf, tall, conifer and bush meshes (`trees.cpp`) sway in the wind in both the
  shadow and the colour pass.
- **Weather on the map.** Clear, cloudy, rain, snow and fog change the image (wet ground and puddles, snow on
  up-facing surfaces, haze). When the world runs with `weather.enabled` (engine state, ODD section 7), the map
  shows the sky from the host frame with season and temperature, and the preview menu is replaced by that state;
  only a world without weather offers the preview, labelled as such.

## Consequences
- GPU cost is higher than the old forward pass (MSAA HDR target, SSAO, composite). Not measured yet (PENDENCIAS).
- Civic and commercial buildings (market, clinic, church, shops) still use hand-made meshes, only desaturated.
- Captures for review: `ase-viewer --config <cfg> --step N --select id --zoom metres --weather clear|cloudy|rain|snow|fog` (preview, worlds without weather).
