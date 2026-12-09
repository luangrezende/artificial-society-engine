# ADR 0001 — Native monolith with hand-written SoA stores instead of Flecs (for now)

Status: accepted (v0.1) · Date: 2026-12-04

## Context
The engine must simulate 1,000 agents now and be shaped for 10^6 later, headless, reproducible, with snapshots.
Flecs was listed as preferred. The v0.1 component set is small and fixed: position, needs, emotions, personality,
inventory, skills, home, action state.

## Decision
- One static library (`ase_engine`) plus one executable (`ase`). No services, no internal HTTP except to the local
  inference server.
- Agents live in a structure of arrays (`Population`): one contiguous vector per hot field, indexed by `AgentId`.
  Cold data (names, decision traces) lives in separate vectors. Memories, relationships and groups are separate
  sparse stores keyed by agent.
- Every system iterates agents in id order, so a tick is deterministic and trivially serializable.

## Why not Flecs yet
- With a fixed schema, SoA vectors give the same cache behaviour as archetype storage, with zero dependency and a
  snapshot format that is a straight `memcpy` per field.
- Determinism and versioned snapshots are simpler to guarantee in code we own.
- Flecs' strengths (dynamic composition, queries over many archetypes, relationships, pipelines) start to pay
  when entity kinds multiply (animals, items, buildings as actors). Re-evaluated at 10^5–10^6 on 2026-12-05 and still not adopted (ADR 0007).

## Consequences
Adding a component means adding a vector, its snapshot field and its hash field. A test (`Snapshot.RoundTrip`)
catches a forgotten field only if it affects the state hash, so new fields must be added to `state_hash()` too.
