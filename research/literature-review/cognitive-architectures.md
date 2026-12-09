# Cognitive architectures

Sources: anderson2004actr (ACT-R), laird1987soar (Soar), franklin2014lida (LIDA), kotseruba2020 (survey), park2023
(Generative Agents), baddeley2000.

## Established
- Three long-running architectures exist with human-data fits (ACT-R) or broad capability demonstrations (Soar, LIDA).
  ACT-R declarative memory uses activation that rises with use and decays with time; Soar learns by chunking impasses;
  LIDA runs a cognitive cycle where attention codelets compete for a global workspace.
- kotseruba2020 is a survey of the field organised by capability; use it to find prior art before designing a module.
- Generative agents (park2023, preprint) show that a memory stream with recency x importance x relevance retrieval,
  reflection and planning gives believable behaviour rated by humans; their ablation shows each component helps in that setup.

## Theory
- Modular cognition: perception, working memory buffer, long-term memory systems, action selection (all three
  architectures). The episodic buffer (baddeley2000) is a theory for binding across subsystems.

## Hypothesis
- That a particular architecture is "the" model of human cognition; the survey presents many designs, none settled.

## Cheap per-agent mechanisms
- ACT-R style base-level activation for memory retrieval: store use count and last-use time per memory, compute
  `ln(sum t^-d)` approximately by an incremental trace; O(1) per access. Evidence-matrix key `autobiographical_memory`.
- Soar style impasse-driven learning: when the decision step has no clear winner (small score margin), record the context
  as a learning opportunity for the per-agent network or statistics. Key `hypothesis_testing`.
- LIDA style cycle: perceive, attend, select, act, learn, with attention as a competition. Key `global_workspace`.
- Generative-agents retrieval scoring (recency x importance x relevance) is already close to `MemorySystem::retrieve`.

## Criticisms and limits
- Hand-built symbolic knowledge and many parameters; scaling to thousands of agents at microseconds per decision is not
  their design goal (anderson2004actr, laird1987soar limits in `sources.json`).
- Park 2023 limits reported by the authors: 25 agents, two game days, gpt-3.5-turbo, costly; retrieval errors,
  embellishment, leakage of LLM world knowledge, over-agreeable dialogue, norm errors, unknown robustness to prompt hacking.
  Ablated agents were interviewed on the full memory stream rather than re-simulated.
- ACT-R site was unreachable on 2026-12-04; license (LGPL-2.1) is from secondary sources. Soar license unconfirmed upstream.

## Repositories (status checked 2026-12-04)
| Repo | License | Status |
|---|---|---|
| joonspk-research/generative_agents | Apache-2.0 | not archived, last push 2024-08-05 |
| SoarGroup/Soar | NOASSERTION per GitHub (BSD-style reported by forks) | last push 2026-11-30 |
| ACT-R official | LGPL-2.1 (secondary) | site unreachable; mirror asmaloney/ACT-R not official |

## What NOT to claim
- That our agents "implement ACT-R" or "implement LIDA"; at most "inspired by" a named mechanism, with the mechanism
  described.
- That believability ratings prove cognition.
- That architectures cited here were validated for populations or for long runs.
