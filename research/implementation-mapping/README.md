# Implementation mapping

Generated from `research/evidence-matrix.json` (the source of truth; edit there). Status follows the code.

| Mechanism | Status | Engine | Tests | Result | References |
|---|---|---|---|---|---|
| self_model | implemented, tested, measured | SelfModel in src/psyche | AgentsPredictLearnAndBuildALifeFromWhatHappened | self_competence_error 0.023 ± 0.009 (12e0, n=10) | graziano2022, haber2018, conway2000, bandura1977 |
| world_model | implemented, tested, measured | WorldModel, predict_success/learn_outcome in src/psyche/models.cpp | WorldModelLearnsAContextDependentRegularity; ANewActionStartsFromTheAgentsOwnTrackRecord | Brier minus own base-rate Brier -0.0117 ± 0.0055 (12e0, n=10); better in 40/40 runs B–E0; gain mostly on seldom-tried actions | ha2018, hafner2025, haber2018, suttonbarto2018, smith2022 |
| causal_learning | partial: conditional regularities only, no interventions | Hypothesis (feature-conditioned outcome) in src/psyche/psyche.cpp | HypothesisConfidenceFollowsTheEvidence | supported hypotheses 0.800 ± 0.919 per run (12e0) | gopnik2012, suttonbarto2018 |
| curiosity_learning_progress | implemented, tested, measured | DomainProgress, record_error (2-SE gate) in src/psyche/models.cpp | LearningProgressRewardsLearnableNotNoisyDomains | no survival effect vs control (12b, n=10); interest entropy 1.80 bits in E0 | oudeyer2007iac, schmidhuber2010, pathak2017, burda2018, gottlieb2018 |
| novelty | not implemented as a separate signal | — | — | learning progress used instead | lehman2011, mouret2015, pathak2017, oudeyer2007typology |
| metacognition_calibration | implemented, tested, measured: no benefit once the prior is good | Calibration (online Platt), brier_score, expected_calibration_error | CalibrationLearnsToTemperOverconfidence; CalibrationMetricsSeparateGoodAndBadConfidence | ECE 0.015 with (C) and without (B) calibration (n=10); before the prior fix 0.083 → 0.048 | fleming2014, rosenthal1986, butlin2023 |
| knowing_unknowns | implemented, measured | PredictionRecord.known_unknown (experiences < min_experiences) | AgentsPredictLearnAndBuildALifeFromWhatHappened | error when unknown 0.047 vs known 0.022 (12e0, n=10) | fleming2014, gottlieb2018, smith2022 |
| hypothesis_testing | implemented, tested | Hypothesis lifecycle, prequential evidence, Beta posterior | HypothesisConfidenceFollowsTheEvidence | log-loss gain of supported hypotheses 0.020 ± 0.030 (12e0) | gopnik2012, laird1987soar, smith2022 |
| autobiographical_memory | implemented, tested | LifeEvent, Chapter (cap 256) | AgentsPredictLearnAndBuildALifeFromWhatHappened | observable in minds.json and the Mind panel | conway2000, park2023, anderson2004actr, baddeley2000 |
| memory_provenance | implemented, tested | Provenance Lived/Told/Inferred/Imagined/Reflected | GroundedReflectionHasEffectsAndInventedCitationsAreRejected | reflections never stored as Lived | conway2000, park2023 |
| theory_of_mind | implemented, tested, measured | OtherModel (cooperation Beta, next action) | TheoryOfMindKeepsAFalseBeliefApartFromOwnKnowledge | cooperation accuracy 0.666 ± 0.202, action accuracy 0.512 ± 0.080 (12e0) | rabinowitz2018, wellman2001, graziano2022 |
| false_belief | implemented, tested | OtherModel.told_places → attributed false beliefs | TheoryOfMindKeepsAFalseBeliefApartFromOwnKnowledge | 1.200 ± 2.486 per run (12e0) | rabinowitz2018, wellman2001 |
| global_workspace | experimental (optional, off by default) | psyche.workspace salience competition | RunsAreDeterministicAndSurviveASnapshot | no behavioural benefit measured | baars1988, dehaene2011, franklin2014lida, cogitate2025, butlin2023 |
| attention_schema | experimental | attention persistence prediction | — | accuracy 0.935 ± 0.033 (12e0): trivially high, attention is persistent | graziano2022, haber2018 |
| reflection | implemented, tested, run with local LLM | psyche_reflect in src/psyche/reflection.cpp | ReflectionPromptsStayInsideTheWorld; PromptsGiveFactsInsteadOfReadyMadeSentences; FactsPointOnlyToMemoriesThePromptShows; EveryMemoryIdInAPromptIsOneItShows; GroundedReflectionHasEffectsAndInventedCitationsAreRejected | prompt echo A/B: hypothesis novelty 0.25 → 0.78 (e4b), 0.41 → 0.84 (12b) with facts instead of sentences; 0 contamination; 3.6–4.6% invented citations rejected (runs/echo) | park2023, gross1998, conway2000 |
| imagination_counterfactual | implemented, measured | Imagined (world-model scored alternatives) | AgentsPredictLearnAndBuildALifeFromWhatHappened | came true 0.975 ± 0.027 (12e0): not informative, alternatives too easy | ha2018, hafner2025, suttonbarto2018 |
| inner_speech | implemented as budgeted reflection | Reflection.thought | ReflectionPromptsStayInsideTheWorld; PromptsGiveFactsInsteadOfReadyMadeSentences; FactsPointOnlyToMemoriesThePromptShows; EveryMemoryIdInAPromptIsOneItShows; GroundedReflectionHasEffectsAndInventedCitationsAreRejected | prompt echo A/B: hypothesis novelty 0.25 → 0.78 (e4b), 0.41 → 0.84 (12b) with facts instead of sentences; 0 contamination; 3.6–4.6% invented citations rejected (runs/echo) | park2023, baddeley2000 |
| belief_revision | implemented, measured | Contradiction (self model vs recent outcomes) | — | 1.700 ± 1.059 revisions per run (12e0) | tversky1974, simon1955, park2023 |
| social_learning | not implemented in psyche | — | — | PENDENCIAS | bandura1977, mesoudi2006, park2023, epstein1996 |
| cultural_transmission | not implemented | — | — | PENDENCIAS | mesoudi2006, epstein1996, altera2024sid, piao2025 |
| personality_development | not implemented (ROADMAP 7.3) | — | — | — | soto2017, roberts2006, costa1992, osc2015 |
| intrinsic_goals | implemented | Goal (Master/Investigate/Bond/Explore/Provide) | AgentsPredictLearnAndBuildALifeFromWhatHappened | no benefit measured | ryan2000, oudeyer2007typology, simon1955, suttonbarto2018 |
| aversive_state_monitoring | implemented | psyche_aversive_alarm, psyche.aversive_stop_fraction | — | flagged 0.200 ± 0.422 agents per run (12e0) | bechara1994, dunn2006, gross1998, long2024 |

Butlin et al. indicators (RPT, GWT, HOT, AST, PP, AE) are listed in the matrix as *not assessed*: the project makes no consciousness claim (ADR 0013).
