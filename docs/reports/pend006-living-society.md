# Living society, Phase 6a–6c: what is tested and what the runs show (PEND-006)

Question: do demography (6a), construction and roads (6b) and settlements (6c) work as rules with tests, can they be
seen in the viewer, and do separate places emerge from where people build? Evidence: the tests named below,
`docs/reports/data/pend006.json` (10 paired seeds), experiments `15a-settlements-nearest` and `15b-settlements-street`.

## Tested rules
| Slice | Rule | Tests |
|---|---|---|
| 6a | pairing needs mutual affinity and adults; conception limited by food and room; birth grows every per-agent system; infants carried and fed; ageing on the calendar; old-age death; families and pregnancies in the snapshot; inherited and mutated genome; learning by life stage; family surnames | `DemographyTest.*`, `DemographyLongRun.*`, `Genome.*`, `Mind.ChildrenInheritPredispositionsNotWhatTheirParentsBecame` |
| 6b | sites need materials and several work sessions; helpers deliver; one site of a kind per area; paving costs stone and doubles walking speed; wear makes tracks that fade; paths cross the river at the bridge; sowing makes a field | `ActionsTest.HouseTakesSeveralWorkSessionsThenHousesItsHomelessBuilder`, `HelperDeliversMaterialsToAnotherBuildersSite`, `SecondSiteOfTheSameKindNearbyIsRejected`, `PavingTurnsGroundIntoARoadForTwoStone`, `PavedRoadDoublesWalkingSpeedAndFeetWearTheGround`, `HeavyTrafficMakesATrackThatFadesWhenUnused`, `PathCrossesTheRiverAtTheBridge`, `SowingTurnsOpenGroundIntoAFieldThatRegrowsFood` |
| 6c | crowded households lay out a house where they are; homeless adults move into the nearest empty house; with `world.street_plots` a new site takes the best free tile within two; places are measured by grouping finished houses | `DemographyTest.HomelessAdultMovesIntoAnEmptyHouseWithPartner`, `ActionsTest.StreetPlotsPutANewSiteBesideTheRoadInsteadOfUnderfoot`, `Settlements.FinishedHousesWithinTheGapFormOnePlaceAndRoadsBesideThemAreCounted` |

Not built: houses of different sizes and a workshop (6b), which belong with crafts and tools (6e).

## A defect found on the way
`free_spot_near` returned the first ring around the builder that had any free tile. Ring 0 is the builder's own
tile, so someone standing on free ground always built underfoot and the score for a road beside the plot never
counted. `world.street_plots` (default off, so every existing trajectory keeps its `state_hash`) lets the search look
at every tile within two and keep the best score; ties keep the nearer tile.

## What the runs show
Village of 60, baseline cognition, 60 days, seeds 1–10 paired; a place is finished houses within 6 tiles of one
another, a hamlet a place of 3 or more houses whose centre is more than 8 tiles from the plaza. Mean ± sd, n = 10;
difference on − off with a 95% t interval.

| Metric | nearest tile (15a) | street plots (15b) | on − off |
|---|---|---|---|
| alive at day 60 | 84.8 ± 18.0 | 81.6 ± 18.1 | −3.2 [−9.4, 3.0] |
| finished houses | 48.0 ± 8.5 | 49.2 ± 7.9 | 1.2 [−3.8, 6.2] |
| share with a road beside | 0.675 ± 0.072 | 0.694 ± 0.054 | 0.019 [−0.051, 0.090] |
| places | 12.6 ± 2.8 | 14.2 ± 2.6 | 1.6 [−0.6, 3.8] |
| hamlets | 2.6 ± 1.5 | 1.7 ± 0.9 | −0.9 [−2.4, 0.6] |
| houses in the largest place | 27.1 ± 4.7 | 28.9 ± 6.3 | 1.8 [−2.2, 5.8] |

Conservation held in all 20 runs; the stored config reproduces seed 1 (`state 3d805d1c4e40d9a4`).

- Separate places emerge without any rule for them: by day 60 the village has 12.6 places and 2.6 hamlets away from
  the plaza. A house goes where its builder stands when deciding; why builders stand there was not measured.
- Two thirds of the houses already stand beside a track or road, since tracks form where people walk.
- Street plots change nothing that ten seeds can establish; every interval crosses 0.

## In the viewer
`docs/reports/img/living-society-day60.png`: seed 1 of 15a at day 60 (`ase-viewer --config
experiments/15a-settlements-nearest.json --load <run>/society.snap`): the central village with paved roads and tracks,
houses scattered along the tracks, a cluster to the north-east, sown fields, 93 alive of 147 born or founded (87
births, 54 deaths); the timeline counts 190 life events and 36 constructions.

## Limits
- One scenario (established village, 60 people, normal resources) and a baseline policy; LLM-driven runs were not
  measured (the GPU is busy with other experiments).
- The 6-tile gap and the 8-tile hamlet distance are measurement choices, not rules of the world.
