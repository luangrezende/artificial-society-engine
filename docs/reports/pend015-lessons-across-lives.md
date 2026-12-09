# Lessons across lives (PEND-015)

Date: 2026-12-04 · Baseline cognition (no LLM) · CPU only · tool: `tools/brain_sweep.py` (paired seeds, 95% CI).

## Question
PEND-012 showed that a network cannot learn from its own death and that individual learning lowers survival against
frozen networks. Do lessons that travel through other people or through inheritance remove that cost?
Acceptance set in PEND-015: learning shows no statistically established survival cost against frozen networks.

## What was built (ADR 0012, `src/brain/mind.cpp`, `src/brain/genome.cpp`)
1. **Learning from the death of someone one knew** (`brain.vicarious`). When a person dies of hunger or thirst, everyone
   who has a relationship with them trains their own network once on the dead person's last situation and choice. They
   judge it with their own motive weights (`take_perspective`) and value it as their own loss: the survival penalty
   in their utility plus the reward rate they would give up over the discount horizon (`forfeited_value`).
2. **Parents teaching children** (`brain.teaching`). On each choice a child makes, every living parent values that
   same choice from the parent's point of view, and the child's network moves toward that valuation. What a parent
   learned, including from other people's deaths, reaches the next generation without any weights being inherited.
3. **Heritable trust in learning** (`Genome::learning_trust`, 0–1, mean 0.5). The learned value counts
   `brain.influence × trust / 0.5` against instinct. Trust is inherited with mutation like every other gene, so if
   relying on learning costs lives, lineages that rely on it less should come to dominate (the Baldwin effect, Hinton &
   Nowlan 1987).
- Counters: `metrics.mind.brain.vicarious_updates`, `taught_updates`; gene means for founders, the born and the
  living: `metrics.mind.genome`. Frozen networks receive no social updates, so the control stays a control.
- Tests: `Mind.PeopleWhoKnewTheDeadLearnTheLessonTheDeadCannotUse` (a friend learns, a stranger does not, `vicarious
  = 0` turns it off), `Mind.ChildrenMoveTowardTheirParentsValuationButFrozenOnesDoNot`,
  `Brain.InheritedTrustDecidesHowMuchTheLearnedValueCounts`.

## Results
GENESIS, 40 days, 60 paired seeds (`pend015-final`), reference frozen:
| Variant | Alive | Need deaths | Person-days | Δ alive | Δ need deaths |
|---|---|---|---|---|---|
| frozen | 6.07 ± 1.22 | 5.92 ± 0.68 | 245.4 ± 34.8 | — | — |
| individual learning (no social channels) | 3.57 ± 0.96 | 7.68 ± 0.73 | 203.0 ± 35.8 | −2.50 ± 1.10 | +1.77 ± 0.59 |
| learning + lessons across lives | 3.22 ± 0.96 | 8.00 ± 0.68 | 197.6 ± 33.1 | −2.85 ± 1.05 | +2.08 ± 0.57 |
| instincts only | 2.65 ± 0.84 | 8.17 ± 0.56 | 162.0 ± 31.8 | −3.42 ± 1.03 | +2.25 ± 0.68 |

Social channels against individual learning alone (paired): alive −0.35 ± 0.75, need deaths +0.32 ± 0.57,
person-days −5.4 ± 17.9. **No measurable effect.** The channels were active: about 25 lessons from deaths and ~1,000
taught steps per run (`pend015-social`, where each channel alone and a stronger vicarious rate also made no
difference).

Established village, 120 days, 40 paired seeds (`pend015-selection-village`): learning collapses the population
against frozen networks (alive 41.7 → 3.7 individual, 3.1 social; Δ need deaths +8.7 and +9.4). Social vs individual:
alive −0.68 ± 1.98.

Selection on `learning_trust` (born minus founders, mean over seeds): village +0.011 ± 0.011 with learning, +0.008 ±
0.008 with frozen networks (where the gene does nothing); GENESIS +0.016 ± 0.020. **No selection detected.**

## Removing the bias at its source (`pend015-heads`, GENESIS 40 days, 60 paired seeds)
`brain.action_heads` gives each action type its own output on the shared hidden features, so an action's value can
depend on the situation instead of being one bonus added at the input (unit test
`Brain.ActionHeadsLearnWhenAnActionPaysNotJustThatItPays`).
| Variant | Δ alive vs frozen | Δ need deaths | Main shift in actions |
|---|---|---|---|
| frozen with heads | −0.08 ± 1.46 | −0.25 ± 0.65 | none (heads change nothing while frozen) |
| learning + lessons, shared output | −2.85 ± 1.05 | +2.08 ± 0.57 | drink up, explore down |
| learning + lessons, action heads | −4.87 ± 1.03 | +3.23 ± 0.64 | sleep 0.18 → 0.22, talk 0.04 → 0.08, explore 0.14 → 0.03 |
| same, influence 0.5 | −5.73 ± 1.18 | +3.63 ± 0.71 | sleep 0.26 |
| action heads, survival reward only | −3.22 ± 1.06 | +1.25 ± 0.67 | drink 0.24 |

**A more capable network costs more lives**, because it pursues the agent's own values (comfort, company) better, and
those are not survival. Even when it learns survival rewards only, it does not beat the instincts within a lifetime.
Heads stay available (`brain.action_heads`, default off).

## The body weighs more (owner decision, `pend015-body`, `pend015-body-heads`, `pend015-influence-village`)
`motivation.body_weight` adds the survival reward (hunger, thirst, death) a second time, with the same weight for
everyone, on top of the eight personal motives (`lived_utility`, test
`Motivation.TheBodyCountsTheSameForEveryoneOnTopOfPersonalValues`). It feeds both what the network learns and the
satisfaction of a finished action. GENESIS, 40 days, 60 paired seeds, reference frozen:
| Variant | Δ alive | Δ need deaths | Births | Drink share | Explore share |
|---|---|---|---|---|---|
| frozen, body weight 4 | +0.18 ± 0.28 | −0.07 ± 0.13 | 3.42 | 0.155 | 0.139 |
| learning + lessons, body weight 0 | −2.85 ± 1.05 | +2.08 ± 0.57 | 2.03 | 0.194 | 0.055 |
| body weight 1 | −3.62 ± 1.17 | +2.07 ± 0.70 | 1.35 | 0.224 | 0.048 |
| body weight 2 | −4.08 ± 1.04 | +2.25 ± 0.67 | 0.95 | 0.252 | 0.041 |
| body weight 4 | −4.55 ± 1.15 | +2.37 ± 0.66 | 0.48 | 0.312 | 0.032 |
| body weight 8 | −4.87 ± 1.14 | +2.33 ± 0.77 | 0.05 | 0.403 | 0.022 |
| action heads, body weight 2 | −5.87 ± 1.21 | +3.88 ± 0.68 | 0.23 | 0.266 | 0.019 |
| action heads, body weight 8 | −5.88 ± 1.19 | +3.78 ± 0.64 | 0.03 | 0.378 | — |
| influence 0.1, body weight 4 | −2.92 ± 1.17 | +1.30 ± 0.68 | 1.35 | 0.233 | 0.061 |
| influence 0.1, body weight 0 | −1.38 ± 1.40 | +0.68 ± 0.77 | 2.52 | 0.176 | 0.093 |

**A heavier body makes it worse, monotonically, with either output.** The survival-action share rises (0.70 → 0.79),
but what grows is the context-free bias PEND-012 found: drinking pays, so with survival weighted higher the network
drinks more (drink 0.19 → 0.40), explores less and almost stops having children (births 2.0 → 0.05), while need deaths
do not fall. A stronger survival signal reaches the same learner and amplifies its bias. The frozen control confirms
the weight itself is harmless when nothing is learned. Default `motivation.body_weight` stays 0.

Lower influence is the only setting near frozen in GENESIS (influence 0.1: Δ alive −1.38 ± 1.40, not established). In
the established village over 120 days (40 paired seeds) the cost is established even at 0.05:
| Variant | Δ alive | Δ need deaths | Δ person-days |
|---|---|---|---|
| influence 0.1 | −22.88 ± 8.64 | +3.85 ± 2.53 | −1496 ± 524 |
| influence 0.05 | −10.28 ± 8.12 | +3.95 ± 2.28 | −667 ± 450 |

## Acceptance: not met
Individual learning still costs survival against frozen networks (−2.5 to −2.9 alive in GENESIS), and neither lessons
across lives nor a heavier body changes that. The cost shrinks with the learned influence but stays established in the
village at the smallest influence tried.

## Why
- **What travels between people is the learned value, with its bias.** PEND-012 found that networks learn personal
  utility and context-free action biases (drink pays, exploring does not). Vicarious lessons and teaching spread
  those same values; they add data, not a different signal. A death lesson mostly lowers the value of being hungry,
  which shifts every option alike and barely changes choices.
- **Selection has no time to act.** Populations that learn shrink within one generation (19–20 births in 120 days
  in the village, ~2 in GENESIS), and trust changes survival only a little per person, so differences in trust are
  not passed on enough to move the mean.

## What the measurements say now
Before the body weight, the reading was that the network learns the wrong thing (personal utility). The body-weight
sweep rules that out as the main cause: with survival weighted up to 8× the network survives worse. What limits it is
how it learns within one life: from ~1,000–2,500 transitions it picks up which action pays on average faster than when
it pays, and any value it adds to the hand-tuned instincts is mostly that bias. More signal, more capacity (heads),
more data from others and more weight on the body all strengthen the same bias.

## Closure
The owner accepted the negative result (`docs/DECISIONS.md`, 2026-12-04): learning within one life costs
survival against hand-tuned instincts, and that is reported, not tuned away. PEND-015 is closed.

## Limits
Ten founders, Baseline cognition, hand-written instincts already tuned for survival. Vicarious learning uses the dead
person's true situation encoding (an observer would see less), so it is an upper bound on what witnessing can teach.
