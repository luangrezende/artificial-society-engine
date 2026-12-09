# Experiments 01–10 — first results with a local model

Date: 2026-12-04. Every number below comes from `runs/<experiment>/seed-<n>/summary.json` (aggregated by
`tools/summarize_runs.py` into [`data/experiments-1day.json`](data/experiments-1day.json)) or from the exported
history of those runs. Means are over seeds 1, 2 and 3, shown as mean ± standard deviation.

## Setup
- Configs: [`experiments/`](../../experiments/). 100 agents in an established village (30 in experiments 05a–c),
  `gemma4:e4b` (Q4_K_M) through the local Ollama, 2 parallel slots, temperature 0.7, Hybrid cognition with
  `slow_time` and a decision lag of at most 3 ticks unless stated otherwise.
- Duration: **one simulated day** (two for 03/04, which need a nightly memory consolidation). The configs default to
  three days; the three-day suite is reported in its own section once it has run.
- One binary for all 36 runs, built before the suite started. Machine: RTX 4090, Ryzen 7 7800X3D; the GPU was
  shared with other software during the runs.
- A difference is called an **effect** only when it is larger than the sum of the two standard deviations; anything
  smaller is reported as "no difference shown". Three seeds can show large effects, not small ones.

## Did the engine hold up?
| Check | Result over the 36 runs |
|---|---|
| Resources conserved (ledger) | yes, every run |
| Deaths | 0 |
| Model answers valid and accepted by the world | 98.8 %–99.9 % per run |
| Fallback decisions (model failed twice) | 0 |
| History rows dropped | 0 |
| Requests still awaiting an answer at the end | at most 9 of ~700–1,800 per run |
| Wall time per simulated day, 100 agents, Hybrid | 150–220 s (~700 model decisions, 23 % of all decisions) |

**Noise floor.** Experiments 07 and 09 have identical configs and seeds; they differ only by the model's sampling
and by inference timing. They agree within one standard deviation on every measure (friendships 33 ± 4 vs 38 ± 5,
talks 270 ± 15 vs 276 ± 16, happiness 0.80 vs 0.80), so the differences below are not artifacts of a single noisy run.

## Results (one simulated day)
| Experiment | Hunger | Happiness | Gini (carried) | Talks | Info shared | Friendships | Model decisions |
|---|---|---|---|---|---|---|---|
| 01 abundant resources | 20.1 ± 1.7 | 0.807 ± 0.009 | 0.42 ± 0.05 | 282 ± 10 | 12 ± 2 | 34 ± 3 | 719 ± 27 |
| 02 scarce resources | 24.5 ± 0.4 | 0.796 ± 0.008 | 0.45 ± 0.01 | 270 ± 12 | 31 ± 28 | 30 ± 5 | 704 ± 15 |
| 03 no persistent memory (2 days) | 22.7 ± 0.3 | 0.811 ± 0.002 | 0.37 ± 0.02 | 489 ± 26 | 23 ± 5 | 59 ± 10 | 1,370 ± 39 |
| 04 persistent memory (2 days) | 21.1 ± 0.5 | 0.830 ± 0.003 | 0.42 ± 0.05 | 522 ± 28 | 32 ± 23 | 55 ± 5 | 1,390 ± 12 |
| 05a Pure LLM (30 agents) | 47.2 ± 0.5 | 0.787 ± 0.011 | 0.69 ± 0.03 | 119 ± 9 | 0 | 16 ± 5 | 1,780 ± 53 |
| 05b Hybrid (30 agents) | 19.8 ± 3.2 | 0.838 ± 0.002 | 0.29 ± 0.01 | 76 ± 5 | 7 ± 6 | 13 ± 3 | 199 ± 1 |
| 05c Baseline, no LLM (30 agents) | 19.7 ± 2.3 | 0.828 ± 0.016 | 0.30 ± 0.06 | 49 ± 6 | 3 ± 3 | 6 ± 3 | 0 |
| 06 similar personalities | 19.5 ± 0.5 | 0.812 ± 0.003 | 0.42 ± 0.02 | 297 ± 6 | 13 ± 3 | 109 ± 9 | 727 ± 20 |
| 07 diverse personalities | 21.4 ± 1.3 | 0.800 ± 0.009 | 0.45 ± 0.04 | 270 ± 15 | 13 ± 8 | 33 ± 4 | 712 ± 22 |
| 08 limited communication | 22.1 ± 0.7 | 0.781 ± 0.007 | 0.44 ± 0.03 | 218 ± 4 | 9 ± 4 | 37 ± 8 | 741 ± 20 |
| 09 free communication | 20.6 ± 0.9 | 0.803 ± 0.010 | 0.45 ± 0.03 | 276 ± 16 | 22 ± 11 | 38 ± 5 | 727 ± 13 |
| 10 unequal start | 21.7 ± 1.2 | 0.801 ± 0.017 | 0.40 ± 0.02 | 258 ± 30 | 11 ± 11 | 24 ± 9 | 707 ± 5 |

Needs are 0 (fine) to 100 (critical). Gini is over what agents carry, 0 = equal. Talks, info shared and friendships
are counts for the whole village.

## What each comparison shows
| Question | Comparison | Shown after one day |
|---|---|---|
| Does scarcity change behaviour? | 01 vs 02 | Hunger is higher under scarcity (24.5 vs 20.1). Inequality, talks and friendships: no difference shown. Scarcity needs more than a day to bite. |
| Does memory across nights matter? | 03 vs 04 | Persistent memory: higher happiness (0.830 vs 0.811) and slightly lower hunger (21.1 vs 22.7). Social measures: no difference shown. Small effects; the three-day runs will confirm or drop them. |
| What does the model add? | 05a / 05b / 05c | **Clear effects.** The model makes agents more social: talks 49 (no LLM) → 76 (Hybrid) → 119 (Pure LLM), friendships 6 → 13 → 16. Left to decide everything, it neglects food: hunger 47 vs 20 and Gini 0.69 vs 0.30. Hybrid keeps the baseline's hunger and inequality while talking 57 % more, with the model making 21 % of decisions. |
| Do similar personalities bond more? | 06 vs 07 | **Clear effect:** 109 vs 33 friendships in one day, over three times more. Other measures: no difference shown. |
| Does a message budget matter? | 08 vs 09 | Four messages per agent per day: talks fall 21 % (218 vs 276) and happiness is lower (0.781 vs 0.803). Information shared looks lower (9 vs 22) but varies too much between seeds to call. |
| Does an unequal start persist? | 10 vs 07 | Inequality starts at Gini 0.70–0.72 and falls to 0.40 in one day, ending at the same level as an equal start, which rises from 0.15–0.16 to 0.45. Neither group gave anything to the other (0 gifts, 0 help given): the gap closes because the poor gather, not because the rich share. |

## Behaviour the runs exposed
- **Agents almost never transfer resources.** Over all 36 runs: 0 gifts, 0 help given (4 requests), 19 accepted trades
  (47 proposed). In Pure LLM mode the model never chose `give`, `ask_help`, `propose_trade` or `share_info` in any of
  the 5,354 decisions of the three seeds, although they were offered. Example from
  the saved state of 05a seed 1 (`inspect prompt 12`): agent #12 has hunger 82, carries 12 wood, stands next to two
  acquaintances, and the menu lists `ask_help`, `give` and `propose_trade`. Over that run the model's choices were
  `move_to` 1,053, `drink` 220, `eat` 121, `talk` 120, `sleep` 106, `idle` 90, `gather` 58, `take` 29, `rest` 16,
  `explore` 4; seeds 2 and 3 have the same shape. Whether this comes from the model, the prompt or the short horizon is open (PENDENCIAS).
- **Pure LLM agents let hunger climb.** Thirst stays as low as in the other modes, so it is not a failure to act on
  needs in general. `move_to` is 55–58 % of the model's decisions; in the inspected prompts the known food sources are
  11–16 tiles away and the well 3–5.

## The Thousand (1,000 agents, one day): a world defect, not a social result
The first run (`runs/_superseded/the-thousand-seed-1-one-well`, Hybrid, 1,000 agents on 224×224) held together as
software: resources conserved, 0 deaths, 8,509 model decisions with 99.1 % valid, p50 429 ms, 32 minutes for the
day, 0 history rows dropped. But mean thirst climbed from 25 to 70 and happiness fell to 0.55, against ~23 and
~0.80 at 100 agents. 4,111 actions failed for lack of water ("no water here" 2,190, "water source was empty" 1,921),
and the thirstiest agents were the ones living next to the well.

Cause: the village generator placed **one well regardless of population**. A well refills 20 water per hour
(~480 a day), about what 100 villagers drink; houses scaled with population, the well did not, and the river is
~67 tiles from the plaza. Without the model, the same world killed 212 of 1,000 agents in two days.

Fix: one well per 100 residents, the first one where it always was (test `World.WaterSupplyGrowsWithTheVillage`).
Worlds of up to 100 agents are unchanged — state hashes of experiments 01, 05c and 10 in Baseline are identical
before and after — so experiments 01–10 stand. With the fix, the same two-day Baseline run of 1,000 agents ends
with thirst 28, hunger 27, 0 deaths. The three-day Thousand below runs on the fixed binary.

## Limits
- One simulated day (two for 03/04) and three seeds. Effects that need time — starvation under scarcity, memory over
  several nights, a trading economy — cannot show yet.
- One model (`gemma4:e4b`) at one temperature. The behavioural findings are about this model with this prompt.
- The 05 experiments use 30 agents so that Pure LLM finishes a day in ~6 minutes; their counts are not comparable
  to the 100-agent experiments.
- The comparison rule (difference larger than the sum of standard deviations) is a screen, not a significance test.
