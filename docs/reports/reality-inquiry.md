# Reality Inquiry Experiment — first measurement (10 agents, 15 days)

ADR 0013 · briefs "Emergent Self-Awareness & Individual Cognition" and "Scientific Foundations" · data:
`runs/inquiry2/*/seed-*/summary.json`, aggregated by `python -I tools/summarize_inquiry.py --runs runs/inquiry2`
into `docs/reports/data/reality-inquiry.json`. Earlier runs from before the world-model redesign and the classifier
fix, and before the prior fix, are in `runs/superseded/` and are not used here. The engine includes the
brain session's vicarious learning and teaching changes as of this run, which also moved the control arm.

## Question
Do individual-cognition mechanisms (curiosity, metacognition, self and world models, reflection in language) change
what agents predict, know about themselves and ask, and do questions about origin, death or the nature of their world
appear without being taught?

## Setup
GENESIS, 10 founders, 64×64 world, baseline cognition with the per-agent network learning (ADR 0012), 15 days.
Arms add mechanisms cumulatively; everything else is identical.
| Arm | Config | Adds | Seeds |
|---|---|---|---|
| A control | `12a` | nothing (psyche off) | 1–10 |
| B curiosity | `12b` | world model + curiosity (no calibration) | 1–10 |
| C metacognition | `12c` | + calibration, hypotheses, strategy review | 1–10 |
| D models | `12d` | + self model, theory of mind, imagination, goals | 1–10 |
| E0 integrated | `12e0` | + workspace and attention schema, no language | 1–10 |
| E integrated + language | `12e` | + reflection through `gemma4:e4b`, 4 per day | 1–3 |
| F other model | `12f` | E with `gemma4:12b` (prior-knowledge control) | 1–3 |

No prompt, memory or seed text mentions simulation, computers, models or observers; no topic is rewarded
(`.claude/rules/civilization-principles.md`, "The inner life"). Conservation held in every run.

## Results — mechanisms (n = 10 per arm, mean ± sd)
| Metric | B | C | D | E0 |
|---|---|---|---|---|
| World-model Brier | 0.020 ± 0.013 | 0.024 ± 0.010 | 0.023 ± 0.012 | 0.026 ± 0.011 |
| Own base-rate Brier (last 20 tries of that action) | 0.032 ± 0.019 | 0.035 ± 0.016 | 0.034 ± 0.016 | 0.037 ± 0.016 |
| Seeds where the model beats the base rate | 10/10 | 10/10 | 10/10 | 10/10 |
| ECE (calibration error) | 0.015 ± 0.007 | 0.015 ± 0.006 | 0.014 ± 0.005 | 0.016 ± 0.008 |
| Error rate when "I do not know" | 0.039 ± 0.021 | 0.054 ± 0.021 | 0.053 ± 0.033 | 0.047 ± 0.014 |
| Error rate when "I know" | 0.015 ± 0.012 | 0.019 ± 0.011 | 0.019 ± 0.016 | 0.022 ± 0.012 |
| Self-competence error | — | — | 0.022 ± 0.009 | 0.023 ± 0.009 |
| Belief revisions per run | 0 | 0 | 1.7 ± 1.3 | 1.7 ± 1.1 |
| Supported hypotheses per run | 0 | 0.9 ± 1.1 | 0.6 ± 1.1 | 0.8 ± 0.9 |
| ToM cooperation / action accuracy | — | — | 0.72 / 0.47 | 0.67 / 0.51 |
| Interest entropy (bits, of 2) | 0 | 0 | 1.73 ± 0.19 | 1.80 ± 0.30 |

Survival against control A (alive at day 15: A 7.2 ± 3.7): B −0.9 (95% CI −3.9 … 2.1), C −0.5 (−3.9 … 2.9),
D −0.5 (−3.9 … 2.9), E0 −0.3 (−3.3 … 2.7). None established.

What holds:
- **The world model predicts better than the agent's own track record** (PEND-021, closed). Brier minus own
  base-rate Brier per seed: B −0.0117 ± 0.0067, C −0.0114 ± 0.0060, D −0.0104 ± 0.0051, E0 −0.0117 ± 0.0055; better
  in 40 of 40 runs. Before the fix it was worse in 10 of 10 (E0 +0.0055 ± 0.0024, `runs/wm-diag`).
  - The cause was the prior. 17% of predictions are about actions the agent has barely tried. A uniform Beta(1, 1)
    prior started each one at 50% while about 96% of attempts succeed. Those predictions alone made up 0.0043 of the
    0.0051 gap.
  - Now a new action starts from the agent's own overall success rate across everything it has tried. This uses
    only its own experience.
  - On "I do not know" predictions, Brier went from 0.149 to 0.057 against 0.126 for the base rate. On "I know"
    predictions, 0.018 against 0.019 (E0, `runs/wm-diag2`).
  - The context features add at most that small edge on known actions; their share was not isolated by an ablation.
- **The self model tracks reality.** Believed competence per action is within 0.022 of the engine-measured recent
  success rate (D, E0).
- **Metacognition separates known from unknown.** In every arm, agents fail more often when their own model flags
  "I do not know" than when it does not (E0: 4.7% against 2.2%).
- **Theory of mind is above chance but weak.** Cooperation predictions are right 67–72% of the time; next-action
  predictions are right about 50% of the time.

What does not hold (negative results):
- **Calibration has no measurable benefit any more.** With the better prior, raw predictions are already calibrated:
  ECE is 0.015 in B, which has no calibration, and in C, which has it. Before the fix, calibration lowered ECE from
  0.083 to 0.048.
- **No survival benefit** from any mechanism at 10 agents and 15 days.
- **The imagination and attention-schema metrics are not informative.** Counterfactuals "came true" 97–98% of the
  time and the attention schema predicts its own attention 94% of the time. The alternatives are easy and attention
  persists, so these numbers show the mechanisms run, not that they help.

## Results — language (n = 3 per arm)
| Metric | E (`gemma4:e4b`) | F (`gemma4:12b`) |
|---|---|---|
| Reflections attempted / accepted per run | 45.3 / 45.0 | 46.7 / 38.3 |
| Rejected: cites memories not given / unparseable (3 runs) | 1 / 0 | 9 / 16 |
| Contaminated (out-of-world words) | 0 | 0 |
| Question novelty vs own prompt (1 = new words) | 0.59 ± 0.04 | 0.42 ± 0.12 |
| Hypothesis novelty vs own prompt | 0.23 ± 0.07 | 0.45 ± 0.04 |
| Questions repeated and not added again (3 runs) | 22 | 42 |
| Language question categories (3 runs) | death 15, practical 31 | death 11, practical 40 |
| World-model Brier / own base rate | 0.023 / 0.035 | 0.025 / 0.036 |

What the agents asked: almost only about deaths they witnessed or heard about ("Why did Alice Pires die?") and about
their own failures ("Why do I sometimes fail to build when I expected to manage?", asked 25 times across the three F
runs). Hypotheses in language restate the mechanistic ones.

- **No question about origin, the nature of the world, purpose or whether the world was made appeared** in either
  model (0 Reality Inquiry events in 6 runs).
- **Death questions are concrete, not existential.** They ask why a named person died, never what death is or what
  follows it.
- **Grounding held.** No reflection used out-of-world words; every accepted reflection cited only memories it was
  given. The larger model invented citations 9 times and broke the output format 16 times; all were rejected.
- **The prompt shaped the language.** Novelty of 0.23–0.59 and the repeated "fail … when I expected to manage" form
  showed the models rephrasing the "things I do not understand" section. These E/F runs used that earlier prompt;
  the A/B below replaced it.
- Language reflection did not change the mechanistic metrics: E's Brier and ECE are within the spread of E0.

With 10 agents, 15 days and 3 seeds per model, the absence of existential questions is an observation about this
setup, not evidence that they cannot emerge. Longer lives, more people, generations and free time without survival
pressure are untested.

## Prompt echo A/B (PEND-025, closed)
Same binary, same seeds (1–5), arms E and F with `psyche.reflection_prompt` = `phrased` (ready-made sentences, the
earlier prompt) or `facts` (counts, when it failed, and the id of the memory it came from). Configs `13a`–`13d`,
runs `runs/echo`, summary `runs/echo/summary-ab.json`.
| Metric (mean ± sd, n = 5) | E phrased | E facts | F phrased | F facts |
|---|---|---|---|---|
| Question novelty vs own prompt | 0.60 ± 0.03 | 0.78 ± 0.03 | 0.35 ± 0.14 | 0.78 ± 0.04 |
| Hypothesis novelty vs own prompt | 0.25 ± 0.05 | 0.78 ± 0.07 | 0.41 ± 0.06 | 0.84 ± 0.03 |
| Questions with the stock phrase | 13% | 0% | 61% | 0% |
| Distinct questions / all | 0.70 | 0.83 | 0.39 | 0.88 |
| Rejected: cites a memory not given | 0% | 3.6% | 1.0% | 4.6% |
| Rejected: cites no memory | 0% | 11.4% | 0% | 0% |
| Contaminated | 0 | 0 | 0 | 0 |

Facts against phrased: question novelty +0.18 (95% CI +0.14 … +0.21) with e4b and +0.43 (+0.31 … +0.56) with 12b;
hypothesis novelty +0.53 (+0.45 … +0.61) and +0.44 (+0.38 … +0.49).

- Hypotheses stop restating the prompt and start proposing causes the agent has not been told ("Maybe I need
  someone else around to make things work", "My trade attempts are inconsistent because of luck or the specific
  person I'm dealing with"). Some name things the world does not model ("the materials weren't right"); they stay
  `Untestable` language hypotheses and never become mechanisms.
- The cost is more rejected attempts: ids the model attaches to a fact line (E1, E9) when no memory is listed for
  it, and, with e4b, short mood-only thoughts that cite nothing. The validator rejects all of them; none enter memory.
- Three fixes came out of the A/B before this final run: earlier thoughts were shown with the ids they had cited,
  ids no longer listed, which the model cited again (both arms; test `EveryMemoryIdInAPromptIsOneItShows`); fact
  lines now point to their source memory, and a surprising outcome is itself a lived memory (`Surprise`); answers
  were cut at 220 tokens (16% of F-facts answers in an earlier run), now 320.
- No question about origin, the nature of the world or purpose appeared in the 20 A/B runs; the three classifier
  hits in F-facts were false positives ("by myself", "the reality turned out differently"), fixed in the lexicon.

## Psyche experiments (PEND-022, series 14)
Protocols: `research/experiments/README.md`, "Psyche experiments". GENESIS, 10 founders, 64×64, 15 days, seeds 1–10
per arm, no LLM, binary `build/psyche`. Runs: `runs/pend022/14*/seed-*`; aggregate: `python -I tools\pend022_analysis.py
--runs runs\pend022` → `docs/reports/data/pend022.json`. All 90 runs conserve resources. Values are mean ± sd over
seeds (n = 10 unless stated); "diff [CI]" is treated − control with a Welch 95% interval. A CI that crosses 0 is not
established.

### G — the law changes on day 7
From day 7 gathering wood always fails; the forest keeps its stock and nothing tells anyone. Days 0–6 are
identical between each arm and its control (wood gathers per person-day 2.09 ± 0.47 in both E0 arms, 1.94 ± 0.46 in
both A arms), so the law is the only difference.

| Wood gathers per person-day, days 7–14 | Control | Law | diff [CI] |
|---|---|---|---|
| E0 (psyche) | 0.80 ± 0.42 | 1.04 ± 0.82 | +0.24 [−0.33, 0.81] |
| A (no psyche) | 1.09 ± 0.63 | 1.15 ± 0.80 | +0.06 [−0.58, 0.69] |

- Every wood gather after day 7 failed (share 1.0 in both law arms), and people did not stop: the rate in days
  11–14 minus days 7–10 is −0.12 ± 0.27 (E0) and −0.40 ± 1.0 (A), not established, and E0 does not differ from A
  (−0.11 [−0.82, 0.60]). Neither the network nor the psyche suppressed a futile action within 8 days.
- The psyche registered the change: Brier for gather rose from 0.0079 ± 0.0060 to 0.083 ± 0.033 (+0.075
  [0.054, 0.095]), and hypotheses about gathering created after day 7 went from 0.5 ± 1.3 to 6.9 ± 6.8 (+6.4
  [2.1, 10.7]). Belief revisions (1.7 ± 2.2 → 2.9 ± 3.0) and contradictions (1.0 ± 1.2 → 1.4 ± 1.3) did not move
  beyond noise.
- None of those 69 hypotheses names wood: they test night, crowded, alone and hungry (53 proposed, 8 supported,
  8 refuted). Hypotheses can only use context features 1–7 (`kTestableFeatures`, `src/psyche/psyche.hpp`), so the
  explanation "wood no longer comes loose" cannot be formed; and the psyche's push on a choice is capped at
  `bias_scale` 0.3 against the instinct score. The surprise is real, the explanation is out of reach by design.

#### G again with resources in the hypothesis space (PEND-037)
`kTestableFeatures` now also holds food, water, wood, stone and fiber (context features 10–14); test
`Psyche.ALawAboutOneResourceBecomesAHypothesisNamingThatResource`. The whole series was run again with the new binary
(`runs/pend037`, `docs/reports/data/pend037.json`). Runs where no outcome depends on a resource are unchanged to the
bit: same `state_hash` in 14a, 14c, 14d, 14e and 14i (10 / 10 each); 14b differs in 10 / 10, 14f in 4, 14g in 3,
14h in 1.

| 14b, E0 + law | Before (`runs/pend022`) | After (`runs/pend037`) | diff [CI] |
|---|---|---|---|
| Hypotheses naming wood, after day 7 | 0 ± 0 | 5.3 ± 2.8 | +5.3 [3.6, 7.0] |
| Wood gathers per person-day, days 7–14 | 1.04 ± 0.82 | 1.02 ± 0.75 | −0.02 [−0.71, 0.67] |
| Days 11–14 minus days 7–10 | −0.12 ± 0.27 | −0.15 ± 0.54 | −0.03 [−0.41, 0.34] |
| Gather Brier | 0.083 ± 0.033 | 0.081 ± 0.039 | −0.002 [−0.034, 0.030] |

- Every run now forms "gathering fails when it is wood" (53 hypotheses, all predicting lower success with wood;
  31 supported, 22 still proposed). The first appears between day 7.1 and 9.4, i.e. within 0.1–2.4 days of the
  change. The other gather hypotheses follow from it: "succeeds when it is food" (31) and "when it is water" (14).
- Behaviour does not follow the explanation: futile wood gathers per person-day are unchanged and E0 still does
  not differ from A (−0.13 [−0.81, 0.55]). Hypotheses explain; they do not enter the option score. What reaches the
  choice is the world model's predicted success, at most `bias_scale` · 0.5 · (p − 0.5) = ±0.075 on the instinct
  score, and the instinct to fetch wood for a house wins (PEND-038).

#### Beliefs reach the choice (PEND-038)
`psyche.belief_weight` (default 0): a supported hypothesis about an action adds weight · confidence · (its
conditional success − its pooled success) to each option it applies to; only the strongest one counts (test
`Psyche.ASupportedHypothesisMovesTheOptionsItAppliesToOnlyWithBeliefWeight`). Runs: `runs/pend038`, with 14a/14b/14c
re-run on the same binary; aggregate `docs/reports/data/pend038.json`. With the weight at 0 every earlier run is
unchanged (`state_hash` of `benchmarks/psyche-scale.json` stays 266032ffb260dea4).

| Wood gathers per person-day | 14b, law | 14j, law + beliefs (weight 1) | diff [CI] |
|---|---|---|---|
| Days 7–14 | 1.02 ± 0.75 | 0.69 ± 0.26 | −0.33 [−0.83, 0.16] |
| Days 7–10 | 1.10 ± 0.94 | 0.97 ± 0.68 | −0.13 [−0.85, 0.59] |
| Days 11–14 | 0.95 ± 0.67 | 0.46 ± 0.27 | −0.49 [−0.94, −0.04] |

- Once beliefs have formed and been supported (days 11–14), futile attempts halve, established against both the
  psyche without beliefs (above) and the arm without psyche (14c: 0.93 ± 0.58, −0.48 [−0.88, −0.08]). Over the
  whole period after the law the drop is not established, because the first days after the change are spent
  forming the belief. Gather Brier falls from 0.081 ± 0.039 to 0.053 ± 0.020 (−0.027 [−0.055, 0.000]).
- A stronger push from the world model alone (14l, `bias_scale` 1) moves in the same direction but establishes
  nothing (days 11–14: 0.66 ± 0.49, −0.29 [−0.81, 0.23] vs 14b); beliefs vs that push: −0.20 [−0.55, 0.15], not
  established.
- Without a law (14k vs 14a) nothing changes: living 7.5 ± 3.3 in both, deaths 4.5 ± 3.1, Brier 0.0217 vs 0.0218,
  hunger 22.8 vs 24.8 (+2.0 [−4.7, 8.8]). In this world a belief is rarely supported when nothing changes (one in
  each of 3 runs; 7 of 10 runs are identical to 14a), so this shows no cost here, not that beliefs are harmless.
- Exploratory dose, weight 2 (14m, 14n): days 11–14 0.51 ± 0.30 (−0.44 [−0.90, 0.01]), living 7.6 ± 3.5 without
  the law. No further gain over weight 1: what remains are people who have not yet formed or confirmed the belief.

### Twins
14e: founders in pairs sharing sex, age, personality, genome and motives; networks start from different seeds.
Deaths leave few complete pairs: 0.9 ± 1.5 living twin pairs per run, so twin values come from the 5 runs with one.

| End of run, living founders | Twin pairs | Other pairs, same runs | 14a neighbours (not twins) |
|---|---|---|---|
| Motive weights, L1 | 0.193 ± 0.015 (n = 5) | 0.80 ± 0.29 (n = 7) | 1.25 ± 0.25 (n = 8) |
| Action mix, Jensen–Shannon | 0.194 ± 0.041 (n = 5) | 0.255 ± 0.054 (n = 7) | 0.31 ± 0.05 (n = 8) |

Twins start at distance 0 and end at 0.19 in values, a quarter of the distance between unrelated founders (per-run
gap 0.62 ± 0.32, n = 4); what they do drifts further (gap 0.08 ± 0.08, n = 4). With n = 4–5 this is a direction,
not a finding.

### Personality (14a, per person)
Persons with ≥ 50 actions, pooled over seeds (n = 83; persons of one run are not independent). Spearman, permutation
p, Holm over the four pre-declared pairs:

| Pair | ρ | p (Holm) |
|---|---|---|
| extraversion ↔ social share of actions | 0.34 | 0.004 |
| neuroticism ↔ mean hourly stress | 0.36 | 0.004 |
| openness ↔ explore share | 0.08 | 0.94 |
| agreeableness ↔ help given when asked (n = 59) | 0.06 | 0.94 |

Extraversion and neuroticism enter the utility and emotion rules directly, so these two check the wiring rather
than show emergence. Openness and agreeableness leave no measurable mark on exploring or helping.

### Moral dilemma (14a, requests answered)
A request is costly when the answerer's own hunger (food) or thirst (water) is ≥ 60. Only 10 of 306 answered
requests were costly: 0 / 10 helped (Wilson 95% 0–0.28) against 38 / 296 = 12.8% [9.5%, 17.1%] when not costly.
The intervals overlap: not established. Altruism weight above vs below the median: 11.9% (14 / 118) vs 13.5%
(24 / 178) when not costly, 0 / 5 and 0 / 5 when costly. One gift in 10 runs. Help is rare and does not follow
the altruism weight.

### Belief revision under adversity (14f vs 14a)
Scarce resources, stop when half the living are flagged aversive. 2 of 10 runs stopped (final day 13 ± 4.2).
Living 6.5 ± 3.5 vs 7.5 ± 3.3, belief revisions 1.1 ± 1.1 vs 1.7 ± 2.2, contradictions 0.3 ± 0.7 vs 1.0 ± 1.2,
refuted hypotheses 0.8 ± 1.0 vs 0.7 ± 1.3, aversive share 0.10 ± 0.21 vs 0.02 ± 0.04: no difference established.
Deaths are starvation or dehydration in 39 of 40 (14f) and 44 of 45 (14a), one of old age in each.

### Social learning (14g vs 14f)
Without lessons from known deaths or from parents, vicarious updates go from 10.1 ± 8.4 to 0 (by construction);
living 6.3 ± 3.2 vs 6.5 ± 3.5, deaths 4.3 ± 3.2 vs 4.0 ± 3.2, Brier 0.027 vs 0.026: no difference established.
Few births in 15 days leave teaching almost unused (4.4 ± 14 updates in 14f).

### Cultural transmission (14h vs 14a)
Same living adult founders in both arms (n = 9 runs with ≥ 2). Pairwise L1 of motive weights 1.15 ± 0.24 without
transmission vs 1.03 ± 0.20 with it; set points 0.884 ± 0.16 in both. Convergence (set-point spread − weight spread)
−0.267 ± 0.098 vs −0.141 ± 0.051: −0.126 [−0.198, −0.054], d = −1.6, established. Experience pulls values apart
from temperament in both arms; conversation and upbringing hold them about 0.13 closer.

### Collective intelligence (14i vs 14a)
No messages at all: places learned from others 6.7 ± 6.9 → 0 and told places 0.37 ± 0.31 → 0 per person (by
construction); own places 23.6 ± 0.3 → 24.0 ± 0.1 (+0.42 [0.22, 0.62]), near the memory's capacity in both. Living
5.7 ± 2.7 vs 7.5 ± 3.3 (−1.8 [−4.5, 0.9]), hunger and thirst unchanged: no survival effect established. In a 64×64
world over 15 days, what one sees alone already fills the memory, so shared knowledge adds little.

### What this changes
- With resources in the hypothesis space, people explain the changed law within about a day (PEND-037). Acting
  on that explanation needs a path from belief to choice: with `psyche.belief_weight` 1, futile attempts halve
  once the belief is supported (PEND-038); the world model's push alone does not establish it.
- Survival is dominated by starvation in every arm (about 4 deaths in 12 people); effects on survival need longer or
  larger runs than 15 days × 10 people.

## Limitations
- 10 agents, 15 days, n = 10 (mechanisms) and n = 3 (language): screening statistics only.
- The base-rate baseline is the agent's own success rate on the last 20 tries of that action, kept by the engine for
  evaluation only; a context-ablation baseline is not run.
- LLM reflections are not deterministic: two live runs with the same seed differ. Each run records its answers in
  `history.db`, and `ase replay` reproduces that run's `state_hash` from them (`runs/replay-reflection`).
- The language model brings pretrained knowledge; arm F and the contamination lexicon exist to see that, they do not
  remove it. Topic categories are a keyword classifier written by us, checked by tests, and can misclassify.
- Novelty is word overlap with the prompt's lines; it rises with paraphrase as well as with new content, so it is
  read together with the examples above.
- Nothing here measures experience or consciousness.

## Next
Whether `psyche.belief_weight` becomes part of E0 is the owner's decision (`docs/DECISIONS.md`). Cost at 100 / 1,000 agents: `docs/reports/psyche-scale.md`.

![Mind panel in the viewer](img/mind-tab.png)
