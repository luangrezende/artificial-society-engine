# Artificial life and open-ended evolution

Sources: lehman2011 (novelty search), mouret2015 (MAP-Elites), wang2019poet (POET), suarez2019 (Neural MMO), ofria2004avida
and lenski2003 (Avida), chan2019lenia (Lenia), epstein1996.

## Established
- Selecting for behavioural novelty instead of an objective can solve deceptive problems (lehman2011, peer-reviewed).
- In Avida, complex features evolved through intermediate steps that were individually neutral or deleterious (lenski2003,
  Nature 2003).
- Lenia is a continuous cellular automaton with lifelike self-organising patterns (chan2019lenia, Complex Systems 2019).

## Computational models (sufficiency, not biology)
- MAP-Elites keeps the best solution per behaviour cell, producing a diverse archive (mouret2015, arXiv only as verified).
- POET co-evolves environments and agents with a minimal-criterion test (wang2019poet; arXiv, GECCO version peer-reviewed).
- Neural MMO provides a persistent multi-agent environment for RL (suarez2019, preprint).

## Hypothesis
- That open-ended evolution, meaning unbounded novelty, can be obtained by one of these mechanisms in a society simulator.
  Not established anywhere in the sources here.

## Repositories (checked 2026-12-04)
| Repo | License | Status |
|---|---|---|
| Chakazul/Lenia | MIT | last push 2024-07-19, not archived |
| devosoft/avida | no SPDX license detected | last push 2026-11-26 |
| uber-research/poet | Apache-2.0 | last push 2022-03-23, not archived |
| NeuralMMO/environment | MIT | last push 2024-08-30 |
| openai/neural-mmo | MIT | archived, last push 2023-07-21 |
| MAP-Elites official code | not identified | QDax is third-party (MIT) |

## Cheap per-agent mechanisms
- Visit-count novelty on a coarse hashed context with decay (`novelty`); costs one counter increment per decision.
- Behaviour descriptors per lifetime (for example fractions of time per activity) stored per agent for population-level
  archives; archive kept by the analysis code, not by agents.
- Minimal-criterion rule for environmental variation: new scenario or cell is kept only if some agents survive in it
  (adapted from POET's idea, not its algorithm).
- Genome mutation within the ADR 0012 predispositions; fitness is never a single global objective.

## Criticisms and limits
- Novelty search needs a meaningful behaviour characterisation; without it novelty wanders into irrelevance.
- MAP-Elites needs hand-picked behaviour dimensions.
- Digital organisms are abstract programs; transfer to biology or to societies is an analogy.
- Open-endedness has no agreed metric; "more diversity" is not evidence of unbounded novelty.

## What NOT to claim
- Open-ended evolution, unless a stated metric of continued novelty is measured over long runs against a control.
- That a diversity archive means interesting behaviour.
- That a reused repo is free to copy when no license was detected.
