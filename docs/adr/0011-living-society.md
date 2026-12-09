# ADR 0011 — Living society: demography, construction projects and roads (Phase 6a + 6b)

Status: accepted · Date: 2026-12-04

## Context
Until now the population was fixed: nobody was born, aged meaningfully or died of old age, and the only thing
anyone could build was a house, instantly, from carried materials. The owner wants a society that grows: people pair
up, have children, grow old; they build houses, storehouses, wells and roads, and neighbourhoods emerge. The
engine's rules still hold: the world validates every decision and nothing social is scripted.

## Decision

### Calendar
`life.days_per_year` (config, live) sets how many simulated days make one year of life; default 1, real time is 365.
Ageing, pregnancy and fertility windows are in years, so changing the calendar changes only the pace.

### Demography
- New per-agent fields: `sex`, `partner`, `mother`, `father`, `born_at`, `pregnant_since` (ticks; 0 = not
  pregnant). They live in `Population`, the snapshot and `state_hash()` together.
- Life stages from age: infant (< 4), child (4–15), adult (16+), elder (60+). Infants do not act; children act through
  the utility policy only and cannot pair, trade, build or found groups; elders work slower.
- **Pairing** is an action, `pair_up` with a target. The world accepts it only between two unpaired adults who see
  each other and whose relationship, in both directions, has affinity ≥ 0.35 and trust ≥ 0.2. A new couple moves into
  one home (the less crowded one) when either has a home.
- **Conception** is checked once per simulated day for each couple sharing a home: the woman is 16–45, both are fed
  (hunger and thirst under 60), the household (every resident's food plus the home's storage) holds at least 2 food,
  and the home has room (fewer than `life.household_cap` residents). A first cut that required 4 food from the couple
  alone almost never held, because nobody stocks food at home, and halved births in 60-year runs. The yearly chance is `life.fertility` (default 0.35), converted to a daily chance
  from the calendar. Pregnancy lasts 0.75 year.
- **Birth** adds an agent at the mother's position: age 0, the parents' home, traits averaged from both parents plus
  seeded noise, a fresh name, and strong family ties in the social graph. Per-agent systems (memory, social, groups,
  commons balance, cognition) grow with the population.
- **Care**: infants are fed by a parent within reach who carries food or water, or from the home's storage; the
  transfer is recorded in the ledger as consumption. Unfed infants suffer like anyone else.
- **Old age**: from 60 years a daily Gompertz hazard (seeded per agent) ends a life; median lifespan is about 75.
  Belongings go to the home's storage, or the storehouse, as with any death.
- **Founders** are settlers: ages 16–60, skewed young (the smaller of two uniform draws). The v0.1 range 18–70 made
  the founding cohort die out before children grew up.
- **Housing**: once a day homeless adults, and adults lodging in a crowded home they do not head, move into the
  nearest empty house, with their partner and young children.

### Construction projects
- Buildings gain `kind`-specific requirements (materials and labour ticks) and a site state: a building exists from
  the moment a site is laid out, with `progress` and the materials delivered so far; it works only when complete.
- Kinds: house (12 wood, 6 stone, 36 labour-ticks), storehouse (24 wood, 12 stone, 96), well (16 stone, 72).
- `build` carries a `kind` and optionally a `place`. With a place it works on the unfinished site there and is
  rejected if there is none (a site finished by someone else does not turn into a new one). Without a place it works
  on a site of that kind within 2 tiles, or lays out a new one on free ground nearby, which anyone can then help
  finish. A new site needs at least one material in hand, no unfinished site of its kind within 8 tiles, and one open
  house site per founder. New sites prefer spots beside roads and keep a lane from other buildings, so streets form.
- One work session is 12 ticks: the agent delivers what the site still needs, then adds labour (elders 0.6, children
  0.5, plus up to 50% from building skill), capped by the share of materials already delivered.
- A finished house goes to a homeless builder, else the homeless founder, else the nearest homeless adult, else the
  founder's household if it is crowded (it moves in); otherwise it stands empty for the daily housing step.

### Roads
- Tiles get `wear` (traffic) and `road` (0 none, 1 track, 2 paved). Every step wears a tile; once a day open ground
  with wear of 40 or more becomes a track, a track below 3 grows over, and wear halves.
- `build_road` paves the tile the agent stands on (or a given place) with 2 stone over 6 ticks.
- Movement follows a path found by A* over tiles: paved roads cost 0.5, tracks 0.75, open ground 1, forest and rocks
  1.5, water 4 (wading). Each tick an agent spends up to `kMoveSpeed` cost units, so roads make trips faster and
  rivers are crossed at a bridge when one is near. Each agent keeps its remaining path and reuses it while it still
  leads to the destination. The path is saved in the snapshot: recomputing it after a load can break ties differently
  and a resumed run would no longer match an uninterrupted one.

### Cognition and view
- The prompt names partner, children, pregnancy, life stage, nearby sites with what they still need, and offers
  `pair_up`, `build` with `kind`, and `build_road`; the per-action JSON schema grows with them.
- The utility policy pairs lonely adults with high affinity, lays out a house when a household is crowded or
  homeless, finishes nearby sites, and paves heavily worn tiles near home.
- `view::Agent` gains age and sex; `view::Building` gains completion; the frame carries per-tile road levels; the
  agent detail carries family. The 3D map scales people by age, draws sites as scaffolding and roads as paved strips.

## Consequences
- Population is no longer fixed, so per-agent containers must grow everywhere; tests cover birth growing every one.
- Snapshot format version goes up to 2; older snapshots are rejected rather than loaded with guessed defaults.
- Infant deaths and old-age deaths become normal outcomes; reports must separate them from starvation.
- Building now takes cooperation and time; experiments comparing house counts with v0.1 are not comparable.
