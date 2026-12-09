# Scientific assumptions

Assumptions the psyche (ADR 0013) rests on. Each is a modelling choice, not an established fact about minds.

| # | Assumption | Where it is used | How it could be wrong | How we check |
|---|---|---|---|---|
| 1 | Functional analogues (prediction, calibration, self-estimates) can be studied without any claim about experience | whole subsystem | functional metrics may say nothing about what the brief calls "self-awareness" | no consciousness score is reported; Butlin indicators are not assessed |
| 2 | Outcome success of an action, given a coarse context, is a learnable regularity | `WorldModel` | outcomes may depend on hidden state (others' plans, world tiles out of view) | Brier vs the agent's own base rate: better in 40/40 runs, mostly on new actions; context share not isolated |
| 3 | Learning progress is a better curiosity signal than raw prediction error | `DomainProgress` | progress may be too slow to measure in short lives | `LearningProgressRewardsLearnableNotNoisyDomains`; arm B |
| 4 | Calibration can be learned online from one's own outcomes | `Calibration` | few samples per agent | ECE arm B vs C |
| 5 | Questions should come from surprise, not from a topic list | `Question` | the mechanistic generator only asks about failures and deaths, which bounds what can appear | Reality Inquiry arms; language arms E/F |
| 6 | A language model can phrase an agent's reflection without injecting outside knowledge | `psyche_reflect` | pretrained knowledge, prompt echo | contamination lexicon, citation validation, arm F, novelty metrics (PEND-025) |
| 7 | Provenance keeps lived, told, inferred, imagined and reflected content apart | `LifeEvent`, `Question` | later code may merge them | tests on provenance; reflections never stored as lived |
| 8 | Stress and unmet needs over days approximate an aversive state worth monitoring | aversive monitor | the proxy may miss or over-flag | flagged counts per run; stop fraction in adversity experiments |
