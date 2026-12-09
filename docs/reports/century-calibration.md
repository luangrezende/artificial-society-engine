# Century calibration of the modern village against Brazil (IBGE)

Question: started from one village, how far is a century of its life from Brazil today, and which rule or parameter
moves it closer? Each iteration changes one thing, keeps the same starting point and seeds, and is compared with the
previous one.

## Setup
- Starting point: `config/default.json`, seed 4, run to year 30 (`runs/century/p30-s4/society.snap`): 22 people aged
  0–73, 10 catholic, 9 evangelical, 2 without religion, 1 spiritist.
- Branches: 20 futures of 100 years from that snapshot, seeds 1–20, baseline cognition (no LLM):
  `EXE=<exe> runs/century/branch.sh <name> [--set key=value ...]`, which runs
  `ase run --load <snap> --days 100 --seed N [--set ...]`. A loaded world keeps its people and places; `--set` may only
  change `life.*`, `modern.*`, `motivation.*` and `communication.*`.
- Measure: `python -I tools/village_reality.py runs/century/<name>/s{1..20} --from-year 30 --step 25`, against
  `docs/calibration/brasil-ibge.json` (each target with its IBGE source). Life expectancy, infant mortality and
  fertility pool the person-years of all 20 futures; shares and inequality are means over villages still alive
  (≥ 5 people). Gini is not comparable as is: the village measures wealth, IBGE measures income.

## Iterations (last 25 years, 105–130, unless noted)

| | c0 baseline | c1 full pockets + baby at the tap | Brazil |
|---|---|---|---|
| Exe | `ase-c1.exe` | `ase-c2.exe` | |
| Deaths from hunger/thirst (years 30–130) | 136 of 558 | 18 of 519 | ~0 |
| Life expectancy (years) | 65.7 | 77.3 | 76.4 |
| Villages alive at the end | 12 / 20 | 15 / 20 | — |
| Fertility (children per woman) | 1.95 | 1.40 | 1.55 |
| Mother's mean age | 34.5 | 35.5 | 28.1 |
| Median age | 43.1 ± 16.1 | 51.0 ± 14.2 | 35.0 |
| Aged 0–14 | 14.9% | 8.0% | 19.8% |
| Aged 65+ | 20.6% | 23.4% | 10.9% |
| Unemployment | 9.7% | 3.5% | 6.6% |
| No religion | 2.4% | — | 9.3% |
| Infant mortality (‰) | 0 | 0 | 12.5 |

### c1: two bugs, not parameters
- **Full pockets starved people next to a stocked shop.** With pockets full of stone or wood, the village still offered
  "buy food", the world refused it ("carrying too much"), the policy chose it again and the person waited until death.
  95 of the 98 adult deaths from hunger in c0 were this. Now "buy food/water" is offered only with room in the pockets
  and the amount fits the room (`modern_affordances`, `modern_options` in `src/modern/modern.cpp`). Refusals for
  "carrying too much" over years 30–130: 31,537 → 10.
- **Babies died of thirst at home.** An infant drank only what the parent carried or what the house stored; the
  modern home tap did not count. Now a baby at home drinks from the tap (`feed` in `src/simulation/demography.cpp`).
  Deaths from thirst: 38 → 10.
- Tests: `VillageReality.FullPocketsDoNotOfferBuyingFoodOrWater`, `FoodBoughtFitsInWhatIsLeftOfThePockets`,
  `ABabyAtHomeDrinksFromTheTapWhenNobodyCarriesWater`.
- Confound: `ase-c2.exe` also carries the materials work of another session (shopkeeper restocks building materials).
  The mechanism counts above (refusals, deaths by cause) tie the change to the two fixes.

### c2: people from outside (partner arrival)
- Rule: a single adult of 18–40 whose home has room may bring a partner from outside (`modern.partner_arrival`,
  yearly chance; `src/modern/migration.cpp`). Snapshots moved to v15 (another session's work), so the start point
  was rebuilt the same way (`runs/century/p30v15-s4`, `ase-c4.exe`) and compared with its own control.
- Result (years 105–130, 20 futures each, `runs/century/c3-*`):

| | control (0) | 0.10 a year | 0.25 a year | Brazil |
|---|---|---|---|---|
| Villages alive | 15 / 20 | 20 / 20 | 20 / 20 | — |
| People at the end | 10.4 ± 9.5 | 138 ± 70 | 188 ± 55 | — |
| Median age | 44.2 | 36.5 | 40.3 | 35.0 |
| Aged 0–14 / 65+ | 12% / 18% | 23% / 11% | 18% / 16% | 20% / 11% |
| Fertility | 1.70 | 2.14 | 1.96 | 1.55 |
| Life expectancy | 74.7 | 57.8 | 39.9 | 76.4 |
| Hunger/thirst deaths (105–130) | 6 | 417 | 1,359 | ~0 |

- Arrivals fix the ageing village: the age structure comes close to Brazil's and no village dies out. But nobody
  leaves, the village keeps growing, and the shop does not grow with it. In the diagnostic run (seed 1), 10 → 221
  people, 1 shopkeeper, and 172 of 263 deaths from hunger. Those who starved failed 1,868 times on "the market has
  run out" while the village's money rose from R$ 43 k to R$ 818 k. Arrivals stay off by default until food keeps
  up (PEND-085).

### c3: whom people fall for
- Found while checking why mothers are 35: 52% of the couples formed from year 30 on were of one sex (130 of 250 in
  `c2-control`), because pairing looked only at affinity and trust. In Brazil about 0.5% of households have a
  same-sex couple (Censo 2022), and 1.24% / 0.72% of adults who state one are homosexual / bisexual (PNS 2019).
- Rule: each person has an attraction (opposite sex, same sex or both), drawn once at those shares; in the modern
  village two people pair only if each is attracted to the other's sex (`Population::attraction`, `pair_allowed`,
  snapshot v16). A partner from outside is of the sex the local is attracted to.
- Result (`runs/century/c4-*`, start point `p30v16-s4`, `ase-c5.exe`): couples of one sex 47% → 0% without arrivals
  and 1.4% with them. Without arrivals the village still does not replace itself (fertility 0.48–0.64 in years
  55–105, 8 of 20 villages die out): in a village of 20, most adults have no unrelated single person of the right sex
  to fall for. Mothers stay at 34.5, so the late mother comes from partner scarcity, not from the rule.
- Tests: `VillageReality.TwoPeopleOfOneSexPairOnlyIfBothAreAttractedToTheirOwnSex`,
  `AttractionIsDrawnNearTheSharesBraziliansReport`, `SomeoneAttractedToTheirOwnSexBringsAPartnerOfTheirOwnSex`,
  `SnapshotKeepsWhomEachPersonIsAttractedTo`; migration: `ASingleAdultBringsAPartnerFromOutsideToTheirHome`,
  `MoneyANewcomerBringsCountsAsInflow`, `NobodyComesToAHouseWithNoRoomLeft`, `NobodyComesFromOutsideWhenArrivalsAreOff`,
  `ChildrenAndCouplesDoNotBringAnyone`, `AVillageWithArrivalsRunsAndKeepsItsBooks`.

### c4: leaving religion
- Before, outside influence only moved people between religions; nobody ever left one that way. In 100 years of
  the diagnostic run only 60 changes of faith happened (31 from outside, 29 in talk); the mix came from inheritance.
- Rule: outside influence draws the destination from the 2022 census shares other than the person's own, "none"
  9.3% included (`kOutsideFaith` in `src/modern/modern.cpp`). A destination that does not depend on the origin pulls
  the village toward the census mix, at the pace of the switching rate.
- Start point rebuilt for snapshot v17 (`runs/century/p30v17-s4`, `ase-c6.exe`); control = same exe with
  `modern.faith_switch` 0 (no outside influence, so no one leaves religion that way, as under the old rule).
  Demography is identical in all four sets (same deaths, births and ages), so only faith moved.

| years 105–130 | control (0) | 0.005 (old rate) | 0.015 (new default) | 0.03 | Brazil |
|---|---|---|---|---|---|
| Catholic | 92.9% | 84.6% | 74.6% | 60.9% | 56.7% |
| Evangelical | 7.1% | 13.1% | 23.3% | 32.1% | 26.9% |
| No religion | 0.0% | 0.5% | 1.6% (2.8–4.1% earlier) | 5.3% (4.9–7.5%) | 9.3% |
| Spiritist | 0.0% | 1.8% | 0.5% | 1.8% | 1.8% |

- Default raised to 0.015: about 0.6% of adults change religion each year (× (1 − tradition)), in line with the
  lifetime switching Pew measured in Latin America (84% raised Catholic, 69% Catholic today; unaffiliated 4% → 8%,
  "Religion in Latin America", 2014). 0.03 matches the census mix better but needs about twice that churn, so it was
  not adopted. The rest of the gap to 9.3% is generational (people raised without religion), not switching.
- Tests: `HealthFaith.OutsideInfluenceLeadsSomeOutOfReligionAtTheCensusShare`,
  `SomeoneWhoCaresAboutReligionCanChangeItUnderOutsideInfluence`.
- Runs: `runs/century/c5b-noswitch`, `c5b-faith`, `c5b-switch015`, `c5b-switch030`.

### c5: the shop follows the village; babies can die in their first year
- **Shop (PEND-085).** A market's stock target (80 food, 30 water per 10 residents) was set once, from the
  founders, so a village of 200 was stocked for 10. Now it is recomputed every day from the people living in the
  neighbourhood (`retarget_markets`). Diagnostic run (seed 1, arrivals 0.1, 100 years): starvation deaths 172 → 27,
  and the "the market has run out" failures of those who starved 1,868 → 0.
- **What still starves a large village is land and work, not the shop.** Across 20 futures with arrivals,
  starvation stays near zero below ~450 people and reaches 150–240 deaths in villages of 650–770 (`c7-arrive10`).
  In the worst future (seed 17), 160 of those who starved had become farmers. They harvested 1,317 times and bought
  only 43 times in their last 5 years, and failed 4,354 times on "food source was empty". Farming has no limit on
  jobs, so 256 farmers share fields that are worn out, and nobody leaves the village. Arrivals stay off by default.
- **Babies (PEND-086).** With one day per year a baby meets the end of a day once in its first year, so contagious
  illness (damage per day, recovery from day 2) cannot produce an infant rate. Deaths in the first year in Brazil
  come mostly from conditions around birth. One yearly hazard stands for them: `modern.infant_death` 0.0125, the
  IBGE 2023 value, counted as "illness in the first year". Measured: 4 of 372 births in `c7-control` (10.8 per
  1000) and 102 of 10,273 in `c7-arrive10` (9.9). Babies who die of hunger or thirst first never meet the hazard,
  and those born in the last year of a run have not met it yet.
- Start point `runs/century/p30c7-s4` (`ase-c7.exe`), runs `ase-c8.exe`; conservation OK in 40 of 40.
- Tests: `VillageReality.TheShopStocksForThePeopleLivingThereToday`, `ABabyCanDieOfIllnessInItsFirstYearButNobodyOlder`,
  `AChildPastItsFirstYearIsOutOfThatRisk`, `NoBabyDiesInItsFirstYearWhenTheRateIsZero`.

### c6: people who cannot make a living move away

Owner's choice (2026-12-06, "Emigração"): a household that cannot feed itself leaves instead of starving in place.
Each day an adult of 18+ who is hungry and whose couple together lacks a day's food price moves away with
`modern.departure` 0.5 a year, with the partner and the children under 18 at home. Leaving is not death: the money
leaves as ledger outflow, the person keeps `left_at`, and `tools/village_reality.py` ends their exposure there
(censoring), so life expectancy counts only deaths.

| Years 105–130 unless noted | c5 arrivals 0.1 (`c7-arrive10`) | c6 arrivals 0.1 + departure 0.5 (`c9-arrive10-leave50`) | Brazil |
|---|---|---|---|
| Deaths from hunger/thirst (years 30–130) | 2,143 | 36 | ~0 |
| Life expectancy (years) | 58.8 | 75.5 | 76.4 |
| People at the end | 553 ± 161 | 318 ± 74 | — |
| Arrivals / departures (years 30–130) | 4,680 / 0 | 2,832 / 6,541 | — |
| Fertility (children per woman) | 2.53 | 5.16 | 1.55 |
| Median age | 32.8 ± 3.3 | 21.1 ± 2.1 | 35.0 |
| Aged 0–14 | 24% | 40% | 19.8% |
| Aged 65+ | 9% | 5% | 10.9% |
| Unemployment | 12% | 23% | 6.6% |

- Hunger is gone as a cause of death: people who would have starved leave. About 2.3% of the village leaves each
  year in the last period (3,468 departures over 20 villages of ~300 people in 25 years).
- The village that stays is young and has many children: those who leave are the hungry and broke, and the young
  couples who arrive stay. Fertility of 5 children per woman and 40% under 15 are far from Brazil.
- Closed village (`c9-leave50` against `c7-control`): 68 departures in 20 futures; hunger deaths 23 against 21 and
  people at the end 12.2 ± 9.2 against 9.8 ± 9.7; no difference established.
- Start point `runs/century/p30c9-s4` (snapshot v18, same state hash as `p30c7-s4`), runs `ase-c9.exe`;
  conservation OK in 40 of 40.
- Tests: `VillageReality.AHungryCoupleWithNoMoneyForFoodMovesAwayWithTheirChild`, `MoneyThatMovesAwayCountsAsOutflow`,
  `AHouseholdThatCanStillBuyFoodStays`, `NobodyMovesAwayWhenDeparturesAreOff`,
  `AVillageWithDeparturesRunsAndKeepsItsBooks`, `SomeoneWhoMovedAwayShowsAsLeftNotDead`.

### c7: couples stop at the children they want

Owner's choice (2026-12-06, "Filhos desejados"): in the modern village each person wants 0–4 children (5/15/55/17/8 %,
mean 2.1 as in PNDS 2006; the spread is assumed) and a woman stops conceiving once she has borne that many.
Departure stays at 0.5. The rule starts at year 30 (branches from `p30c9-s4`).

| Years 105–130 unless noted | c6 arrivals 0.1 (`c9-arrive10-leave50`) | c7 arrivals 0.1 + wanted children (`c11-arrive10`) | c7 closed (`c11-control`) | Brazil |
|---|---|---|---|---|
| Fertility (children per woman) | 5.16 | 1.96 | 0.57 | 1.55 |
| Mother's mean age (last period) | — | 30.1 | 33.9 | 28.1 |
| Median age | 21.1 ± 2.1 | 36.0 ± 2.9 | 54.7 ± 14.2 | 35.0 |
| Aged 0–14 | 40% | 19% | 8% | 19.8% |
| Aged 65+ | 5% | 12% | 29% | 10.9% |
| Life expectancy (years) | 75.5 | 74.0 | 77.0 | 76.4 |
| Unemployment | 23% | 9% | 2% | 6.6% |
| People at the end | 318 ± 74 | 213 ± 61 | 3.6 ± 3.3 | — |
| Villages with ≥ 5 people at the end | 20 / 20 | 20 / 20 | 7 / 20 | — |
| Deaths from hunger/thirst (years 30–130) | 36 | 53 | 16 | ~0 |
| Departures (years 30–130) | 6,541 | 0 | 0 | — |

- With people arriving, the age structure, fertility and unemployment now sit close to Brazil's across 75 years
  (fertility 1.94–2.04 from year 55 on). Nobody left: with fewer children, no household was broke and hungry.
  The 53 hunger deaths happen without a departure; who they are is not yet measured.
- Without arrivals the village dies out (fertility 0.57; 13 of 20 villages below 5 people): in a village this small
  most adults never find a partner, and those who do now stop at about two.
- Runs `ase-c11.exe`, start point `runs/century/p30c9-s4`; conservation OK in 40 of 40.
- Tests: `VillageReality.ACoupleStopsHavingChildrenOnceTheyHaveTheChildrenTheyWanted`,
  `WantedChildrenAverageWhatBrazilianWomenNameAsIdeal`, `TheEstablishedVillageHasNoLimitOnWantedChildren`.

## What is still far from Brazil
- **A closed village dies out.** Without people from outside, few find a partner and the village shrinks to a
  handful; with arrivals (0.1 a year per single adult) it matches Brazil's age structure. Arrivals are on by default
  since c7 (owner's decision).
- **Mothers are 30–34, not 28.** With arrivals and wanted children the mean mother is 30; couples still form late: in a village this
  small, few unrelated single people of the right sex exist, and pairing needs affinity and trust built over years.
- **Few people without religion** (2–4% against 9.3%): outside influence now also leads out of religion at a
  realistic pace, but the census share comes mostly from people raised without one; children inherit their
  parents' religiosity, so the village does not secularize across generations.

## The hunger deaths of c7 (PEND-093)
- The 53 deaths from hunger or thirst in `c11-arrive10` were young adults who left school, took the fields (the job
  everyone gets when nothing else is vacant) and harvested nothing once 191 of 301 people farmed them; a farmer had no
  wage, the benefit went only to the unemployed and nobody went back to unemployed, so they had no money and no
  benefit even with the benefit at 100 a day; their small children died with them. `c11-arrive10` ran with
  `departure` 0 (the start point's setting), which is why nobody left. Replay with the log: seed 11, same state hash,
  `runs/pend093/c11-s11-arrive/history.db`.
- Fixed: a shift that harvests nothing puts the farmer back to unemployed, and the doctor no longer tries to see
  themself. On today's engine, 20 futures of 100 years from `runs/pend093/p30-now`: hunger deaths 2 → 0 (departure
  0.5) and 4 → 0 (departure 0); departures 367 → 0; people at the end 77.5 → 132.3. The c2–c11 numbers above were
  measured before the fix (PEND-098).
