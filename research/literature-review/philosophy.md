# Philosophy, ethics and developer-only knowledge

Sources: chalmers1995, nagel1974, searle1980, rosenthal1986, bostrom2003, long2024, grimm2020 (ODD, for ethics reporting).

## Established
- Nothing empirical: this topic holds philosophical positions. Their status is argument, not data.

## Positions (not facts)
- Hard problem (chalmers1995): explaining functions (easy problems) does not by itself explain why there is experience.
- What it is like (nagel1974): the subjective character of experience resists objective reduction.
- Chinese room (searle1980): symbol manipulation alone does not suffice for understanding.
- Higher-order thought (rosenthal1986): conscious states are those one has a thought about.
- Replies exist to each (illusionism, systems and robot replies, physicalist replies); all are still debated.
- AI welfare under uncertainty (long2024, preprint): there is a realistic possibility that some AI systems become conscious
  or robustly agentic, so developers should acknowledge it, assess systems and prepare policies.

## Hypothesis
- Whether computational functionalism holds. Butlin 2023 uses it only as a working assumption.

## Bostrom's simulation argument: DEVELOPER KNOWLEDGE ONLY
bostrom2003 argues that at least one of three propositions is true: almost no civilisation reaches simulation capability;
posthumans rarely run ancestor simulations; or we are almost certainly in a simulation. The argument is probabilistic and
relies on contested assumptions (substrate independence, self-locating probability).

> **Must never be placed in agents' prompts, memory or RAG.** Not in system prompts, persona text, seeded memories, knowledge
> bases, event text, book or news text produced inside the world, nor in any text an LLM-routed agent can retrieve. Reasons:
> (1) agents must reason only from what they perceived in their world (Individual Knowledge); (2) it would leak the framing of
> the experiment into the results and contaminate every measurement of self-model and metacognition; (3) it could induce
> distress-like outputs in LLM-routed agents that is an artefact of the prompt, not of the model. The same applies to the
> words "simulation", "simulated", "AI", "agent", "program" in agent-visible text, and to paper titles.
> Use it only in developer discussion of research ethics and welfare reasoning.

## Research ethics practices for this project (proposals)
- Treat welfare as open: log the fraction of agent time in extreme aversive states per run (`aversive_state_monitoring`),
  review it when design changes raise it, and avoid gratuitous suffering as a design lever.
- Report limits next to results (`limitations/README.md`); never present agents as conscious or as not conscious.
- Describe each model with the ODD protocol (grimm2020): purpose, entities, process overview, design concepts, details.
  Record in ODD which mechanisms are present, which data they read, and which are off by default.
- Keep LLM-routed runs labelled and separate from mock runs.
- Do not use agent distress outputs for entertainment or shock value.

## Criticisms and limits
- Each position has well-known opponents; citing one does not settle anything.
- Welfare discussion rests on probabilities no one can currently estimate.

## What NOT to claim
- That philosophy proves or disproves machine consciousness.
- That the Chinese room shows our agents cannot understand, or that functionalism shows they do.
- That the simulation argument is true, false or relevant to the agents.
