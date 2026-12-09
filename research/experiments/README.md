# Experiments (ODD-style protocols)

Run with `powershell -Command "& scripts\run_experiments.ps1 -Seeds 1,2,…,10 -Filter '12*' -RunsDir runs\inquiry2"`;
aggregate with `python -I tools\summarize_inquiry.py --runs runs\inquiry2`.

## Reality Inquiry (configs `experiments/12*.json`)
- **Purpose**: see whether individual cognition changes prediction, self-knowledge and questioning, and whether
  questions about origin, death or the nature of the world appear without being taught.
- **Entities and state**: agents (needs, memory, network, psyche), world tiles and resources (ADR 0001, 0012, 0013).
- **Process**: 10-minute ticks; decisions by instincts + per-agent network; psyche hooks before/after decisions,
  on events and daily; optional LLM reflection daily (budgeted).
- **Design concepts**: emergence (no topic is rewarded or seeded), learning (network, world model, calibration),
  sensing (own radius only), interaction (trade, help, talk, information), stochasticity (seeded), observation
  (`summary.json`, `minds.json`).
- **Initialization**: GENESIS, 10 founders, 64×64, seeds 1–10 (mechanisms) and 1–3 (language).
- **Arms**: A control, B curiosity, C metacognition, D self/world/other models, E0 integrated without language,
  E integrated with `gemma4:e4b`, F with `gemma4:12b` (prior-knowledge control). G (law change) in the PEND-022 series below.
- **Outputs**: Brier vs base rate, ECE, error when unknown vs known, competence error, hypotheses, ToM accuracy,
  question topics, language categories, novelty, contamination, survival; mean ± sd, Cohen's d and 95% CI vs A.

## Prompt echo A/B (configs `experiments/13*.json`)
- **Question**: does giving the reflection facts instead of ready-made sentences stop the language model from echoing
  the prompt, without contamination or invented citations?
- **Arms**: E (`gemma4:e4b`) and F (`gemma4:12b`) × `psyche.reflection_prompt` = `phrased` / `facts`; seeds 1–5;
  everything else as Reality Inquiry E.
- **Outputs**: question and hypothesis novelty against the prompt's own lines, stock-phrase share, distinct
  questions, rejections by reason, contamination.

## Psyche experiments (configs `experiments/14*.json`, PEND-022)
Common to every arm: GENESIS, 10 founders, 64×64, 15 days, seeds 1–10, baseline cognition (no LLM), per-agent
network learning; psyche arms are Reality Inquiry E0. Each run also writes `people.json` (per person: sex, age,
kin, personality, genome, motive weights and set points, emotions, mean hourly stress, known places own/told,
completed and failed actions, help and gifts split by cost). A help or gift is *costly* when the giver's own
hunger (food) or thirst (water) is already ≥ 60. Run with `-Filter '14*' -RunsDir runs\pend022 -Exe
build\psyche\apps\ase\ase.exe`; aggregate with `python -I tools\pend022_analysis.py --runs runs\pend022`.
Statistics: mean ± sd over seeds (n = seeds), Welch 95% CI of the difference and Cohen's d; per-person
correlations are Spearman with Holm correction over the family of the experiment. With n = 10 a difference whose
CI crosses 0 is "not established".

- **G — law change** (14b E0 + law, 14c A + law, 14d A control, 14a E0 control). From day 7 gathering wood always
  fails, without any message (`world.law_change_day`, `law_change_resource`); the tile keeps its stock, so only the
  outcome changes. Question: do people stop futile attempts, and does the psyche notice and revise faster than
  the network alone? Outputs: wood gathers attempted per person-day after day 7 and their trend (days 7–10 vs
  11–14); hypotheses about gathering wood created after day 7; belief revisions and contradictions; gather Brier.
- **Beliefs reach the choice** (PEND-038; 14j E0 + law + `psyche.belief_weight` 1, 14k E0 + belief weight without
  the law, 14l E0 + law + `bias_scale` 1 as the control that only strengthens the world model's push; compared with
  14a/14b/14c of the same binary in `runs\pend038`). Question: once people explain the law, does acting on the
  explanation cut futile attempts, and at what cost when nothing changes? Outputs: as G, plus survival, deaths,
  Brier and hunger of 14k vs 14a. Exploratory dose: 14m and 14n repeat 14j and 14k with weight 2.
- **Twins** (14e vs 14a). Founders come in pairs sharing sex, age, personality, genome and motives; networks
  start from different seeds (initial weights are not inherited, ADR 0012). Question: how much do identical
  starts diverge through experience? Outputs: L1 distance of final motive weights and Jensen–Shannon distance of
  action mix, twin pairs vs non-twin pairs of the same run; start distance is 0 for twins by construction.
- **Personality** (14a, per person). Pre-declared Spearman correlations: extraversion ↔ social share of actions
  (talk, share info, trade, help, give, pair up), openness ↔ explore share, agreeableness ↔ help given rate,
  neuroticism ↔ mean stress. Holm over the four.
- **Moral dilemma** (14a, per request answered). P(help | costly) vs P(help | not costly), and both split by the
  answerer's altruism weight (above vs below the median). Nothing scripts the choice: the answer comes from the
  same utility and network as any other.
- **Belief revision under adversity** (14f vs 14a). Scarce resources; the run stops if half the living are in
  aversive states (`aversive_stop_fraction` 0.5, ethics monitor). Outputs: belief revisions and contradictions
  per person, hypotheses rejected, Brier, survival, aversive alarms, halts.
- **Social learning** (14g vs 14f). Same scarce world without lessons from the death of someone one knew or
  from parents (`brain.vicarious` 0, `brain.teaching` 0). Outputs: survival, deaths by cause, network updates.
- **Cultural transmission** (14h vs 14a). Conversation and upbringing never move motive weights
  (`motivation.social_rate` 0, `upbringing_rate` 0). Output: mean pairwise L1 distance of final motive weights
  minus the same for set points (convergence), living adults.
- **Collective intelligence** (14i vs 14a). Nobody can send a message (`communication` limited, 0 per day): no
  talk, information, trade or help request. Outputs: known places own vs told, discoveries, survival, food
  and water stock per person.

Not yet planned in detail: purpose, independent discovery, neural learning beyond series 11.
