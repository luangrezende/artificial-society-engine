# What the literature does not let us claim

Applies to every document, report, paper draft and UI text of this project.

## No consciousness score
- The indicator framework (butlin2023, butlin2025) produces credences from theories, not a measurement. It gives no
  threshold, no weighting between theories and no validated score. Do not compute, display or report a "consciousness
  score", "awareness level" or similar number.
- Indicator checklists are design tables. "Mechanism X present" means a component with that function exists; it is not
  evidence that experience exists.
- Computational functionalism is a working hypothesis of those papers, not a result, and is disputed (searle1980,
  nagel1974, chalmers1995).

## Theories are unresolved
- The first large adversarial test of two leading theories found that results challenge key tenets of both (cogitate2025).
  The challenge extends to other theories sharing those predictions, so no single theory is a safe foundation.
- Therefore mechanisms are justified by their function (calibration, attention bottleneck, learning progress), not by
  "this is how consciousness works".

## Behavioural evidence is weak for inner states
- Fluent or human-like behaviour is not evidence of inner states. Systems can be trained to mimic behaviour while working
  differently. Butlin 2023 builds on this rationale; the exact statement in Butlin 2025 (TiCS) was not verified because the
  abstract was inaccessible, so cite the 2023 report for it.
- A believability rating (park2023 uses human raters) measures how plausible behaviour looks, not what produced it.

## Pretrained LLM knowledge contaminates results
- LLM-routed agents carry pretraining knowledge. park2023 reports agents drawing on world knowledge and embellishing.
  Any result in Hybrid or Pure LLM mode must be labelled as LLM-driven and checked for knowledge that the agent could not
  have learned inside the world (for example names, history, norms).
- A mock backend never counts as LLM-driven evidence (project rule).
- The per-agent network never sees text, so it is not exposed to this contamination; memory and statistics are not neural
  learning and must be reported separately (ADR 0012).

## Psychology effect sizes are not constants
- Single human studies often replicate with smaller effects (osc2015). Personality-change rates, bias sizes and theory-of-mind
  ages are targets to calibrate against, never values to copy into the model as truth.
- Human data are mostly self-report, Western and lab-based.

## Computational models show sufficiency, not truth
- ACT-R, Soar, LIDA, DreamerV3, ToMnet and generative agents show that a mechanism can produce a behaviour in their
  setting. They do not show that humans use it or that it scales to our setting.
- Emergence claims at scale (altera2024sid, piao2025, yang2024oasis) are preprints whose evaluations were not read here;
  none is used as validation.

## Welfare and ethics
- The possibility of morally relevant states in AI systems is taken seriously by some authors (long2024) and rejected by
  others. This project treats it as an open question: log aversive-state exposure, avoid gratuitous negative states, and do
  not claim either way. See `literature-review/philosophy.md` and the `aversive_state_monitoring` entry.

## Scope of verification
- Metadata (title, authors, venue, year, DOI or id) was checked against Crossref, arXiv, PubMed or catalogs on 2026-12-04.
- Content summaries come mostly from abstracts or secondary descriptions. Where the full text was read (Butlin 2023
  indicators table, Park 2023 evaluation) the record says so. Unverified criticisms are marked "not verified here".
- Statements marked "general knowledge" in `criticisms` should be confirmed against a primary source before they are cited
  in a paper.
