# Consciousness science and AI indicators

Sources: butlin2023, butlin2025, cogitate2025, baars1988, dehaene2011, mashour2020, lamme2006, rosenthal1986, graziano2022,
long2024. Purpose here: function-level mechanisms only. No claim about experience.

## Established
- The 2023 report (preprint) derives 14 indicator properties from six theory families (recurrent processing, global
  workspace, computational higher-order, attention schema, predictive processing, agency and embodiment) and concludes that
  no current AI system is conscious while seeing no obvious technical barrier to satisfying the indicators.
- The indicators come with a working hypothesis (computational functionalism), not a result.
- A preregistered adversarial collaboration (cogitate2025, Nature 2025; 256 participants; fMRI, MEG, iEEG) found results that
  match some predictions of global neuronal workspace and integrated information theories and substantially challenge key
  tenets of both: no ignition at stimulus offset and limited prefrontal representation (GNWT); no sustained posterior
  synchronisation (IIT).

## Theory
- Global workspace (baars1988; dehaene2011; mashour2020): parallel specialised processors, a limited-capacity workspace,
  broadcast to all modules. Cognitive version has a software implementation lineage (franklin2014lida).
- Recurrent processing (lamme2006): recurrence in perceptual loops is what matters, independent of global access.
- Higher-order theories (rosenthal1986): a state is conscious when represented by a higher-order state; computational
  variants require reliability monitoring of perceptual states.
- Attention schema (graziano2022): the brain models its own attention; that model underlies claims about awareness.

## Hypothesis
- That a system meeting the indicators has experience. Not tested and not testable with the current tools.
- That any single theory above is correct; Cogitate shows that two of them are partly wrong or incomplete.

## Cheap per-agent mechanisms (functions, not experience)
| Function | Implementation at thousands of agents | Evidence-matrix key |
|---|---|---|
| Attention bottleneck + broadcast | Modules (needs, social, threat, curiosity) emit salience; top-k go to a small shared struct read by decision and memory writer; O(modules) per decision | `global_workspace` |
| Attention schema | Tiny predictor of which module wins next; used to damp switching | `attention_schema` |
| Reliability monitoring | Confidence per observation channel and per belief | `metacognition_calibration` |
| Predictive input | Prediction-error-weighted updates in the observation encoder | `butlin_indicators/PP-1` |

All of these are validated by behavioural ablation (bottleneck on/off, k varied), cost per decision, and calibration. None is
validated by "looks conscious".

## Criticisms and limits
- Indicators are theory-dependent: a different theory gives a different list; rival theories may disagree on the same system.
- Cogitate challenges ignition and broadcast-based predictions, so the global-workspace indicators are not a safe core.
- Butlin 2025 (TiCS, peer-reviewed) shortens and extends the method; its abstract was not fetched, so the claims about it in
  this repo are limited to metadata and the secondary description in `sources.json`.
- Welfare literature (long2024) argues for precaution under uncertainty; it does not provide a test.

## What NOT to claim
- That agents are conscious, aware, sentient or suffering, or that they are not. The honest status is "unknown, not claimed".
- Any indicator count or score as a consciousness measure.
- That implementing a global workspace implements consciousness; only that it implements a bottleneck-and-broadcast function.
- That Cogitate refutes global workspace as a computational design pattern; it tested a neural theory in human perception.
