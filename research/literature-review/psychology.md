# Psychology

Sources: ryan2000 (self-determination), bandura1977 (self-efficacy), bandura1986 (not verified), costa1992 and soto2017
(five-factor traits), roberts2006 (trait change), simon1955 (bounded rationality), tversky1974 (heuristics and biases),
wellman2001 (false belief), gopnik2012 (causal learning), osc2015 (replication), mesoudi2006 (cultural evolution, see also
social-science.md).

## Established
- Trait structure: five broad dimensions are measured by instruments such as BFI-2 with 15 facets (soto2017) and NEO PI-R
  (costa1992, citation confirmed only in a third-party reference list).
- Mean-level personality keeps changing across the life course in longitudinal samples (roberts2006 meta-analysis;
  effect sizes not re-checked).
- Children's false-belief performance develops with age and varies with task design (wellman2001 meta-analysis).
- Human judgement departs systematically from normative rules via heuristics (tversky1974).

## Theory
- Self-determination theory: autonomy, competence and relatedness needs support intrinsic motivation (ryan2000).
- Self-efficacy: beliefs about one's capability, built from mastery, vicarious experience, persuasion and arousal, shape
  persistence (bandura1977).
- Bounded rationality: agents satisfice under limited information and computation (simon1955).
- Child as scientist: causal structure learned by intervening and updating (gopnik2012).

## Hypothesis
- That the three SDT needs are universal in strength and form; that the Bayesian-learner reading of children's learning is
  literal. Both debated (general knowledge, not verified here).

## Cheap per-agent mechanisms
| Function | Implementation | Key |
|---|---|---|
| Personality development | Five traits start at genome temperament; slow experience-driven drift within a clamp (ADR 0012 daily-change style) | `personality_development` |
| Self-efficacy | Per action type success EMA used as expected competence; raises or lowers attempt probability | `self_model` |
| Intrinsic goals | Competence and relatedness satisfaction as reward terms beside the eight drives | `intrinsic_goals` |
| Satisficing | Aspiration level per drive; accept the first option above it | `intrinsic_goals`, `belief_revision` |
| Bias as option | Anchoring or availability implemented as an explicit parameter, off by default | `belief_revision` |
| False belief | Time-stamped beliefs about others, not updated out of view | `false_belief` |

## Criticisms and limits
- Replication: a large replication project found smaller average effects than originals (osc2015). Do not hard-code effect
  sizes from single studies; calibrate to a stated target and report sensitivity.
- Self-report instruments are not behaviour; mapping a trait score to an action policy is a modelling choice, not a finding.
- Bandura 1986 (social cognitive theory book) is listed as unverified; use bandura1977.
- Ego depletion and similar effects with known replication problems are deliberately not used as mechanisms.

## What NOT to claim
- That simulated trait change reproduces human development; only that its rate is set to a stated target.
- That race, ethnicity or culture determine ability or behaviour (project principle); traits come from genome and experience.
- That a model with satisficing or bias "has human psychology".
