# Genesis — The First Ten: audit, lab and first Discovery Experiment

Date: 2026-12-06. Brief: `prompts/GENESIS — THE FIRST TEN.md`. Decision: ADR 0016. Code: `src/genesis/`.
Engine build: `build/genesis` (Release, MSVC); every run below used `build/genesis/apps/ase/ase.exe` from one build.

## 1. Audit: what the brief asks against what existed

| Brief | Before this work | Now |
|---|---|---|
| §2 reduce scope, keep everything | 1M scale, modern town, regime, 200-year runs, atmospheric map | all preserved and still built and tested (640 tests); expansion suspended in `ROADMAP.md` |
| §3 small natural world | tiles with resource counts (`world/`), weather with sky and temperature (`world/weather`) | `genesis/nature`: 40×40 m clearing, pond, forest, bushes, rock; loose pieces; rain, wind, day/night, seasons (reuses `world/weather`) |
| §4 material properties, truth vs belief | none (materials were economic goods with prices) | `genesis/matter`: 10 properties per matter, per-piece variation, mixing, wetting; `genesis/mind` beliefs per (matter, property) with evidence and provenance |
| §5 primitive acts | 37 village actions (`Gather`, `Build <kind>` …) | 18 primitive acts with preconditions, duration, energy cost and observable results; the world validates each |
| §6 compositional construction | recipe table (`world/buildings.cpp`: house = 12 wood + 6 stone + 36 labour) | `genesis/structure`: upright/flat pieces, support, spans, ties, loads, wind, decay; shelter computed from the pieces |
| §7 graphics apart from physics | Kenney models chosen by `BuildingKind` (ADR 0010, 0015) | untouched; the lab has its own 2D and 3D maps in `ase-viewer --genesis` (one box per placed piece at its engine height) |
| §8 individual brain | genome, motives, one value network per agent (ADR 0012); psyche: world/self model, hypotheses, autobiography, ToM (ADR 0013); shared LLM | lab person: temperament + drifting personality, values, body, emotions, beliefs, evidence, stability and shelter models, hypotheses, goals, autobiography, trust, own `BrainSystem` network; LLM options evaluated in `docs/genesis/llm-per-person.md` |
| §9 initial knowledge, controls | GENESIS scenario with instincts; psyche isolation rules | `frozen` and `recipe` arms; table in §3 below |
| §10 discovery loop | psyche hypotheses on action outcomes | loop on matter and structures; engine-verified discoveries with author, evidence and consequence |
| §11 beliefs, trust, transmission | trust and told places in psyche; culture values in the modern town | told evidence weighted by trust; trust revised when lived evidence contradicts what was told; teaching of structural outcomes; demonstrations |
| §12 isolation | rules in `CLAUDE.md`; reflection only through the local LLM | the lab has no language model and reads no developer text |
| §13 interface for the ten | individual observatory (ADR 0014) for the main simulation | `ase-viewer --genesis`: the ten, each person's beliefs × engine truth, evidence, models, hypotheses, life, trust and personality; `summary.json` and `lab.json` hold every person's state |
| §14 roadmap | Phases 0–9 | Phase 10 (One Mind → Two Minds → First Ten → Discovery Experiment → Long-Term Observation) |

## 2. The lab in one page

- **Universe** (`nature`, `matter`): cell = 1 m, tick = 10 min. Matter: wood, stone, earth, leaves, fibre, food,
  and composites people mix. Ground yields pieces (forest: wood, leaves; bush: food, fibre, leaves; rock: stone;
  any open ground: earth by digging). Pieces get wet and wear. Fire burns fuel and goes out faster in rain and wind.
  Wind: mostly light, sometimes strong, rarely a gale. A tree canopy lets half the rain through.
- **Structures** (`structure`): a piece stands (occupies a 1 m band) or lies flat (a surface). A raised flat needs
  a post under it (and then a tie or a neighbour, otherwise it tips), two posts on opposite sides and enough
  stiffness to span (bridge), or a tie to a neighbour and more stiffness (cantilever). Loads flow down; posts and
  spans break when the load exceeds `load capacity × 70 kg` (spans bend: less). Wind pushes broad light sheets more
  than dense blocks; weight on top, footing and ties hold. Shelter for a cell: rain kept off = 1 − product of the
  permeabilities overhead; wind kept off from the closed upwind side; insulation from covers and walls; capacity =
  connected covered cells. A wooden beam on two posts with a stone laid on it keeps 0.985 of the rain off and closes
  two sides (test `ShelterComesFromWhatIsThere`); nothing in the code calls it a hut.
- **Body**: hunger, thirst, energy, warmth, wetness, health. Felt temperature = air + insulation + fire − wind − wet.
- **Mind** (`mind`): see ADR 0016. Beliefs update as a Kalman filter on readings of known noise; told readings carry
  the speaker's uncertainty plus distrust. The stability model is a logistic regression on what a placement looks
  like (orientation, height, post below, neighbours, span, tie, believed load ratio, believed stiffness); the shelter
  model is a linear model of wetness and cold from what a spot looks like. Both learn only from what the person did,
  saw or was taught.
- **Choice** (`policy`): innate drives (thirst, hunger, sleep, shelter-seeking, curiosity, sociability) + the
  person's value network (TD on their own rewards, valued with their own weights) + Gumbel noise. Construction is a
  search over placements around the person's sleeping spot, scored with *their* beliefs and models; fetching picks
  the matter whose best placement they value most plus curiosity about unknown matter.

## 3. What is innate, pre-programmed, pre-trained or acquired

| Capacity | Kind | Where |
|---|---|---|
| Moving, picking, placing, tying, rubbing, mixing, eating, drinking, sleeping | innate motor repertoire (pre-programmed acts) | `Act` |
| Seeing ground kinds and what grows on them, telling matter kinds apart by sight | innate perception | `perceive`, `nearest_source` |
| Rough readings of density and flexibility by looking, mass by hefting | innate perception, noisy | `Look`, `Heft` |
| Needs and their urgency, curiosity, sociability | innate drives, strength from temperament and values | `decide` |
| Temperament, values | predispositions drawn at birth | `init` |
| Small random intuitions in the stability and shelter models | innate variation, sign not given | `init` |
| What any matter is like, what keeps rain off, what stays up, fire, mixing | **acquired** (learning arm) or **given** (recipe arm) | beliefs, models, discoveries |
| Language and human knowledge | **not present** (no LLM in the lab) | `docs/genesis/llm-per-person.md` |

## 4. Discovery Experiment (30 days, 10 people, 5 seeds per arm)

Command: `python -I tools\genesis_experiment.py --exe build\genesis\apps\ase\ase.exe --out runs\genesis\discovery`
(data: `runs/genesis/discovery/experiment.json`, table: `runs/genesis/discovery-table.txt`). Mean ± sd, n = 5;
"established" = paired 95 % t interval excludes 0. Rows counting people count each person once, at their first
engine-verified event of that kind.

| Metric | learning | frozen | recipe | no social |
|---|---|---|---|---|
| Alive at day 30 | 10.0 ± 0.0 | 9.6 ± 0.9 | 10.0 ± 0.0 | 9.4 ± 1.3 |
| Share of rain hours under ≥ 50 % cover | 0.80 ± 0.07 | 0.38 ± 0.17 | 0.83 ± 0.06 | 0.81 ± 0.06 |
| Rain kept off at the sleeping spot | 0.70 ± 0.19 | 0.24 ± 0.11 | 0.79 ± 0.17 | 0.86 ± 0.08 |
| Wind kept off at the sleeping spot | 0.62 ± 0.17 | 0.51 ± 0.13 | 0.97 ± 0.05 | 0.66 ± 0.17 |
| Share of sleeping spots under a built roof | 0.44 ± 0.39 | 0.02 ± 0.05 | 0.78 ± 0.44 | 0.80 ± 0.19 |
| Share under a tree canopy only | 0.56 ± 0.39 | 0.48 ± 0.22 | 0.22 ± 0.44 | 0.20 ± 0.19 |
| People sheltered from rain by their own built cover | 3.6 ± 2.9 | 0.8 ± 0.8 | 9.4 ± 0.5 | 6.6 ± 1.5 |
| People whose raised flat with no post under it stood a day | 2.4 ± 1.8 | 0.8 ± 1.1 | 7.6 ± 2.8 | 3.4 ± 1.1 |
| People who lit a fire | 1.8 ± 1.3 | 0.4 ± 0.5 | 0.8 ± 0.8 | 1.0 ± 0.7 |
| People who made a mixture | 8.8 ± 0.8 | 2.6 ± 0.9 | 2.2 ± 1.3 | 9.4 ± 0.9 |
| People whose tie held a piece against the wind | 0 | 0 | 0 | 0.2 ± 0.4 |
| Belief error, all pairs (0.284 = knowing nothing) | 0.109 ± 0.006 | 0.284 ± 0.000 | 0.007 ± 0.001 | 0.127 ± 0.009 |
| Misconceptions (converged on a wrong value) | 11.4 ± 5.0 | 0 | 0 | 13.0 ± 5.3 |
| Spread of what people know (sd of known pairs) | 1.6 ± 0.5 | 0 | 0.2 ± 0.3 | 3.8 ± 0.6 |
| Value-network drift | 0.20 ± 0.04 | 0 | 0.10 ± 0.01 | 0.07 ± 0.01 |
| Told / taught (whole group) | 1290 / 260 | 0 / 0 | 701 / 261 | 0 / 0 |

Paired learning − frozen. Established: rain hours sheltered +0.42 [+0.17, +0.67], rain kept off at the sleeping
spot +0.46 [+0.27, +0.66], belief error −0.18 [−0.18, −0.17]. Not established: people sheltered by their own cover
+2.8 [−1.0, +6.6], share under a built roof +0.42 [−0.06, +0.90].
Learning − recipe: belief error +0.10 [+0.10, +0.11] (recipe knows the truth), own-cover shelter −5.8 people
[−9.5, −2.1]; bridges −5.2 [−10.6, +0.2] not established.
Learning − no social: belief error −0.018 [−0.025, −0.011], knowledge spread −2.2 [−3.2, −1.1], own-cover shelter
−3.0 people [−5.9, −0.1] (the arm without telling built more); rain kept off at the spot −0.16 [−0.37, +0.05]
not established.

What this shows:
1. **Experience produces verifiable learning.** With learning on, beliefs move from the uninformed guess towards the
   engine's truth (error 0.284 → 0.109) and people use what they learned: twice as many rain hours under cover as
   frozen minds, which have the same body, drives and acts.
2. **Trees first, then building.** The shelter model learns from lying under a canopy that leaves overhead keep one
   drier, and that is what makes covers worth building. At day 30, 0.44 of the learners' sleeping spots had a built
   roof and 0.56 only a canopy (`home_built_roof`, `home_canopy_only`); 3.6 of 10 people per group had already been
   sheltered from rain by a cover of their own. A known design (recipe) gets almost everyone there in a month;
   learners are slower, and against frozen minds the building difference is not established at n = 5. After 120
   days all ten learners slept under a built roof (§6).
3. **Telling makes people right and alike, and builds less.** Communication lowers belief error and halves the
   spread of what people know. Without it, more people sheltered under their own cover (−3.0, established); why is
   not measured here. Rain kept off at the sleeping spot does not differ (not established).
4. **People also learn wrong things.** About 11 (matter, property) beliefs per group converge on a wrong value. The
   most frequent is wood's load capacity (8 of the 57 in the five learning seeds), then wood's density and fibre's
   flexibility (6 each): a beam that breaks while spanning is read as "wood is weak", because a person sees the
   load at which it broke, not why (PEND-152). These are kept as misconceptions, not corrected.
5. **Ties against the wind almost never happen.** One person in one no-social seed; ties exist as an act and hold in
   the structure tests, but in these runs nobody found the use.

## 5. One Mind and Two Minds (30 days, 5 seeds)

`runs/genesis/minds-1`, `runs/genesis/minds-2` (same tool, `--people 1|2 --arms learning,frozen,nosocial`). With
one person the no-social arm is the learning arm (nobody to talk to) and gives identical runs.

| | 1 person learning | 1 person frozen | 2 people learning | 2 people, no social |
|---|---|---|---|---|
| Belief error | 0.126 ± 0.022 | 0.284 | 0.117 ± 0.008 | 0.122 ± 0.006 |
| Rain hours sheltered | 0.86 ± 0.03 | 0.35 ± 0.47 | 0.86 ± 0.03 | 0.81 ± 0.10 |
| Sleeping spot under a built roof | 1.0 ± 0.0 | 0 | 0.4 ± 0.2 | 0.4 ± 0.5 |
| Own built cover used in rain | 0.8 ± 0.4 | 0 | 1.0 ± 0.7 | 1.0 ± 1.0 |
| Told | 0 | 0 | 28.0 ± 15.9 | 0 |

A single person perceives, handles pieces, learns properties, solves the rain problem and keeps it all across a
save. Two people tell each other what they found; at n = 5 that has no established effect on the pair's accuracy
or shelter.

## 6. Persistence and a longer run

`runs/genesis/persistence`: 120 days straight and 60 days + save + load + 60 days give the same state hash
(11377829854142760084). The 120-day run (seed 7): ten alive, health 1.00, all ten sleeping under a built roof and
sheltered by their own covers (10 cover discoveries), 7 bridges, 2 fires, rain kept off at the sleeping spot 0.90,
wind 0.92, belief error 0.095.

Seed 7 was not representative. Over 360 days with seeds 1–5 per arm about half the people die of hunger and cold
in every arm, while the shelter gap against frozen minds holds; the lab's year is 30 days (`season_days`). See
`genesis-longrun.md`; those deaths came from people returning to a bush they had found bare, and after the fix 7 of
150 people die in 360 days, all in `frozen`, all of cold (`genesis-longrun.md`, PEND-154).

## 7. Limitations

- No language model: people communicate structured beliefs, not words. Reflection, discussion and disagreement in
  language wait for the per-person models the owner chose (option A, `docs/genesis/llm-per-person.md`; PEND-149).
- People act in index order each tick (person 0 first), not in a shuffled order.
- Approximations: two orientations only; a flat on a single post tips unless tied or touching a neighbour; layered
  flats pass load without failing; the canopy keeps 50 % of rain off; overload readings ignore why a piece failed.
- Personality also drifts in the frozen arm (soaking, contradiction, comfort); drift is development, not learning,
  and is reported apart.
- Discovery counts per kind are small and noisy at n = 5: own-cover shelter, bridges and fire are not established
  differences against frozen minds, and ties against the wind were seen once in twenty runs.
- Groups, collective behaviour and anything like tradition or religion are not modelled in the lab yet; nothing
  pushes them (brief §11).
- In the 3D map the width of a standing piece and the thickness of a flat one are picture choices; the engine only
  has the 1 m cell and the 1 m band.
