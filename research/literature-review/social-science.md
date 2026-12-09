# Social science and social simulation

Sources: epstein1996 (Sugarscape), grimm2020 (ODD), kazil2020mesa, piao2025 (AgentSociety), yang2024oasis (OASIS),
altera2024sid (Project Sid), mesoudi2006, bandura1977, park2023, wellman2001, rabinowitz2018.

## Established
- Simple rule-based agents on a resource landscape generate wealth inequality, migration, trade and cultural tag dynamics
  (epstein1996, book, widely replicated as a method).
- ODD is the standard way to describe agent-based models for replication (grimm2020, peer-reviewed second update).
- Mesa is a maintained Python ABM framework (kazil2020mesa; repo mesa/mesa, Apache-2.0, active on 2026-12-04).

## Theory
- Cultural evolution as variation, selection and transmission of learned information, with transmission biases (success,
  prestige, conformity) (mesoudi2006).
- Social cognitive theory: learning by observing others (bandura1977 for self-efficacy; the 1986 book is unverified).

## Hypothesis and preliminary claims
- LLM-agent societies reproducing social phenomena at scale. AgentSociety, OASIS and Project Sid are preprints (all arXiv
  as verified). Project Sid calls its results preliminary. None was independently validated here; their evaluations were not read.

## Repositories (checked 2026-12-04)
| Repo | License | Status |
|---|---|---|
| tsinghua-fib-lab/AgentSociety | Apache-2.0 | active, last push 2026-12-01 |
| camel-ai/oasis | Apache-2.0 | active, last push 2026-11-30 |
| mesa/mesa | Apache-2.0 | active, last push 2026-12-04 |
| altera-al/project-sid | no license detected | not archived, last push 2024-11-04; do not reuse code |

## Cheap per-agent mechanisms
- Social learning: observe neighbour's action and outcome, update own value with a bias weight; adoption-curve metrics
  (`social_learning`).
- Cultural variants: heritable cultural items with copy error and lineage ids (`cultural_transmission`). Children inherit
  predispositions only, never memories (project rule), so culture must travel through observation and communication.
- Beliefs about others with last-seen time (`theory_of_mind`, `false_belief`), used for trust and rumour handling.
- ODD document per experiment (grimm2020) as the reporting standard.

## Validation
- Compare against neutral-copying null models and seed-to-seed variance; report mean and sd over seeds with n (project rule).
- Sugarscape-style generative sufficiency shows a mechanism can produce a pattern, not that it caused it in reality.

## Criticisms and limits
- LLM-agent societies inherit pretraining knowledge and are expensive; population-level claims depend on prompts.
- Epstein's "if you did not grow it you did not explain it" is a methodological stance, not a theorem.
- Cultural-evolution analogies to genes are disputed in commentaries (not verified here).

## What NOT to claim
- That emergent roles, norms or religion in preprints validate our model or any theory.
- That a variant spreading in our runs is cultural evolution without a null model and a lineage record.
- That race, ethnicity or culture determine ability (project principle).
