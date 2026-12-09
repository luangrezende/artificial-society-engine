# ADR 0004 — Per-observation `anyOf` schema for decisions

Status: accepted · Date: 2026-12-04 · Evidence: `docs/reports/phase0-environment.md`

## Decision
For every request the engine builds a JSON schema with one `anyOf` variant per currently available action.
Each variant fixes `action` with `const`, lists only that action's arguments as required, restricts targets to
the people in sight, places to labels the agent knows (`P1..Pn`), groups to groups it can see, resources and
amounts to what it holds or can obtain, and puts `reason` (≤ 80 chars) last. Property order is preserved
(`ordered_json`) because grammar-based decoders emit fields in schema order.

## Evidence
Same 48 prompts on `gemma4:e4b`: static schema 66.7 % valid, static + enums 70.8 %, per-action `anyOf` 100 %,
with lower latency (p50 356 ms vs 462 ms).

## Consequences
The schema is an affordance list, not a policy: it never picks an action. The parser still checks everything
(unknown labels, unseen targets, unavailable actions), so a backend that ignores the schema cannot break rules.

## Amendment — the prompt lists the actions
Status: accepted · Evidence: [`docs/reports/proof-of-life.md`](../reports/proof-of-life.md), test
`ObservationTest.PromptListsEveryAllowedActionForTheModel`

The schema is enforced as a grammar and never shown to the model. In the first ten-agent run with a real model the
prompt did not name the actions, so the model could only discover them token by token: 83 % of decisions were
`move_to`, and thirsty agents at the well kept moving to the well. The prompt now ends with the same affordances as
the schema, one line per action with what it does and its arguments. Places at distance zero are marked
"(you are here)" and excluded from `move_to`; the world also rejects a move to the current tile.
