# ADR 0006 — 10-minute ticks, event-driven cognition, explicit saturation policies

Status: accepted · Date: 2026-12-04

## Decision
- One tick = 10 simulated minutes (144 per day). Subsystems run at their own rates: needs and actions every tick;
  perception hourly per agent (staggered over the hour); resource regrowth and metrics hourly; memory
  consolidation, message budgets and ageing daily.
- Cognition is event-driven: an agent asks for a decision only when its action ends or fails, a proposal arrives,
  a critical need interrupts sleep/rest, or (Hybrid) it meets a stranger, learns something or has not reflected for
  4 hours. An agent waiting for a decision does nothing; its needs keep advancing.
- Saturation policies (config `cognition.saturation`):
  - `barrier`: the tick does not advance until every decision requested in it is applied. Used for Pure LLM
    experiments so model latency cannot change outcomes.
  - `slow_time`: requests beyond the queue capacity wait in an overflow list; while the queue is ≥ 80 % full the
    simulation holds time. Stall time is reported.
  - `fallback`: when the queue is full the request is answered by the utility policy and counted as `fallback`.
