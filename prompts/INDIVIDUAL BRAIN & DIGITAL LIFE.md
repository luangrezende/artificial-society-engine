# Individual Brain & Digital Life — owner brief (summary)

Received 2026-12-04 as a change to the Civilization Engine brief. This is a faithful summary of the requirements;
the decisions taken from it are in `docs/DECISIONS.md` and ADR 0012.

## Fundamental change
Reorganise the engine bottom-up around the individual. The civilization must come from individuals who develop
through what they live, not from rules about societies.

## Requirements
1. **Own neural network per agent**: independent weights, reproducible initialisation from the seed, batched
   processing without sharing weights; evaluate sizes of about 1k, 10k and 100k parameters (memory and time).
2. **Cognitive architecture**: compare options; prioritise **B — shared LLM + individual networks** (language and
   high-level reasoning in the LLM, fast trainable policy per agent).
3. **Digital genetics**: separate inherited predispositions (temperament, plasticity, learning rate, exploration,
   reward sensitivity) from what is acquired. Inheritance with mutation. Race or culture are never determinants.
   Memories, skills and learned weights are not inherited.
4. **Development by life stage**: plasticity and learning change with age (child, adult, elder).
5. **Emergent personality**: personality follows from temperament plus experience, with history.
6. **Multidimensional rewards per individual**: each outcome has several reward dimensions; each person weights
   them by their own motives, which change with experience, conversation and upbringing within bounds.
7. **Real neural learning**: proven by parameter change over time, against frozen networks; memory is not learning.
8. **GENESIS scenario**: a small founding group with nothing built, plus a control scenario.
9. **Experiments**: fixed seeds, control groups, stated questions, no scripted outcomes, no invented results.
10. **Individual observability**: inspect a person's genome, motives, rewards and network over time.

## Phase order
1 trainable brain → 2 ten individuals learning to survive → 3 memory, personality and rewards → 4 a hundred
individuals → 5–8 social learning, groups, culture, generations → 9 massive scale.

## Closing instruction
Audit the existing implementation, adapt the architecture and start executing.
