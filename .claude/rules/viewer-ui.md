---
paths:
  - "apps/viewer/**"
  - "apps/common/**"
  - "include/ase/world_view.hpp"
  - "include/ase/population_query.hpp"
---

# Viewer UI (owner directives)

Source: owner requests of 2026-12-04, recorded in `docs/DECISIONS.md`; design in ADR 0014.

## Look and feel
- Always clean, responsive, intuitive and easy to understand: a reader gets the point without a manual.
- Deliberate spacing, visual feedback on every interactive thing (hover, active, selected, disabled) and colours
  with meaning; no decoration, no clutter, no wall of controls. Secondary controls collapse (filters) and only the
  active state shows (removable chips).
- Same identity everywhere: palette and widgets from `apps/viewer/ui.hpp` (`set_palette` drives light and dark);
  never hard-code a colour that must follow the theme. Panels use the compact frame style pushed in `Viewer::draw`.
- Modern and neutral: grey palette without tint, panels are rounded cards (12) on `kCanvas` with a gap between them,
  tabs are pills, one page title per view (`ui::page_title`), section titles without rules; secondary actions go
  into an overflow menu instead of another row of unlabeled icons.
- Responsive: no control may be clipped at 1440 px wide. Rows wrap (timeline header), overflowing tabs go into a
  "Mais…" menu, the top bar drops the brand text when narrow.
- Every view says what it is: page title, one sentence on what it shows, "Em resumo" with two or three engine numbers,
  then one muted line per section on how to read it. Numbers in pt-BR form (`ui::dec`, `ui::thousands`).
- Pt-BR on screen. Engine strings (failure reasons, event kinds) go through `apps/common/texts_pt.hpp`.

## Data honesty
- The UI shows the engine's state and never invents it. Not modelled → `ui::unavailable(what, why)`; unknown →
  `N/D`. Memory and strategy statistics are never presented as neural learning.
- No business logic in the UI: counts, classifications and thresholds come from the engine or the host; if a view
  needs a number the host does not publish, add it to the host feed and document it, do not compute a guess.
- Every feed is watched only while something on screen reads it; the simulation thread never waits for the UI.

## Validation
- After a visual change, capture the real viewer (PrintWindow, no synthetic clicks, no focus stealing) with the
  launch options `--step --select --compare --view --tab` and an isolated `ASE_VIEWER_PREFS`, in light and dark,
  at the default 1440×900 window.
- Performance claims about the viewer cite `benchmarks/results/bench-observatory.json` (`ase bench-observatory`).
