# Why affinity almost never turns into hostility (PEND-019)

Date: 2026-12-05 · Baseline cognition (instincts, no LLM) · CPU only.

## Question
The observatory showed "0 hostile" ties (affinity ≤ −0.25) in a village of 100 people over 5 days. Is that a
counting error, and what pushes affinity down in the model?

## Method
`ase run --config experiments/05c-mode-baseline.json --population 100 --days 30 --seed 1..5` (build/observatory).
Each day boundary records a histogram of affinity over every tie with two or more interactions, 20 equal bins over
−1..1 (`view::DaySample::affinity`, written to `history.db` as a `day_sample` metrics row). Events give the counts of
talks, refusals and accepted trades. Mean ± sd over the 5 seeds.
Evidence: `benchmarks/results/pend019-affinity-2026-12-05.json`.

## Results
| Day | Negative ties (%) | Hostile ties (≤ −0.25) | Friendships (≥ 0.35) | Lowest bin |
|---|---|---|---|---|
| 1 | 0.0 ± 0.0 | 0.0 | 13.0 | 0.0 |
| 3 | 0.8 ± 0.7 | 0.0 | 38.2 | −0.1 |
| 5 | 2.0 ± 1.0 | 0.0 | 68.4 | −0.2 |
| 10 | 4.2 ± 2.1 | 0.4 | 167.2 | −0.4 |
| 15 | 5.3 ± 1.9 | 0.4 | 275.0 | −0.4 |
| 20 | 6.3 ± 2.0 | 0.8 | 372.6 | −0.4 |
| 25 | 6.9 ± 2.0 | 0.8 | 450.4 | −0.4 |
| 29 | 7.8 ± 2.3 | 1.0 | 507.2 | −0.4 |

Over 30 days each seed had 4,035–5,179 talks, 1,485–2,884 refused trades, 619–1,219 refused requests for help and
422–470 accepted trades. One person refused the same proposer up to 33–42 times, yet no tie fell below −0.4.

## Findings
- The count is right. Hostility does appear, but slowly: about one hostile tie per 100 people by day 30, against
  about 500 friendships. The share of negative ties grows steadily (0.8% on day 3, 7.8% on day 29).
- People avoid those they dislike. To talk, a person picks the visible person with the highest affinity
  (`best_agent`, `src/cognition/utility_policy.cpp`), so once a tie turns negative the two stop seeking each other
  out and the tie stops moving.
- Refusals fall on friends. Trades and requests for help go to the closest friend (affinity + trust). Each refusal
  lowers the proposer's affinity by 0.04 (`RejectTrade`, `src/actions/actions.cpp`), but the same pair keeps talking,
  and every talk between compatible people raises it again. That is why 42 refusals never reached hostility.
- Affinity is one number with no decay and no conflict over anything: the model has no theft, dispute or competition
  for a resource (CIVILIZATION_MODEL: "Conflict and diplomacy: absent"). Only a refusal or a talk with an
  incompatible person can make it negative.

## Limitations
- Instincts only, 100 people, one config. A learning network or the LLM choose partners differently and were not
  measured.
- The thresholds (−0.25 hostile, 0.35 friend) are display definitions in `src/simulation/observatory.cpp`; none of
  the dynamics above depend on them.
