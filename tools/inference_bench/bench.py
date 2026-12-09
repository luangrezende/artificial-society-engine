"""Decision-inference benchmark for the Artificial Society Engine.

Sends agent-decision prompts (same shape the engine builds) to a local backend
and measures latency percentiles, token throughput and decision validity.

Backends:
  ollama        native /api/chat with JSON-schema `format`
  llama-server  /v1/chat/completions with `response_format` json_schema

Stdlib only, so it runs before any C++ toolchain exists.
"""

from __future__ import annotations

import argparse
import json
import random
import statistics
import sys
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ACTIONS = [
    "move_to",
    "explore",
    "gather",
    "eat",
    "drink",
    "rest",
    "sleep",
    "talk",
    "share_info",
    "propose_trade",
    "accept_trade",
    "reject_trade",
    "give",
    "form_group",
    "join_group",
    "leave_group",
    "build",
    "idle",
]
RESOURCES = ["food", "water", "wood", "stone", "fiber"]

SCHEMA = {
    "type": "object",
    "properties": {
        "action": {"type": "string", "enum": ACTIONS},
        "target": {"type": "integer"},
        "place": {"type": "string"},
        "resource": {"type": "string", "enum": RESOURCES},
        "amount": {"type": "integer", "minimum": 0, "maximum": 20},
        "reason": {"type": "string", "maxLength": 80},
    },
    "required": ["action", "reason"],
}

SYSTEM = (
    "You choose the next action of one villager in a simulated village. "
    "Pick only from the listed actions, targets and places. Reply with one JSON object."
)

NAMES = [
    "Ana",
    "Bruno",
    "Carla",
    "Davi",
    "Elisa",
    "Fabio",
    "Gina",
    "Hugo",
    "Iris",
    "Joao",
]


def make_observation(rng: random.Random, i: int) -> tuple[str, dict]:
    hunger, thirst, fatigue, lonely = (rng.randint(0, 100) for _ in range(4))
    food, water, wood = rng.randint(0, 3), rng.randint(0, 3), rng.randint(0, 8)
    near = rng.sample(range(1, 1000), rng.randint(0, 3))
    hour = rng.randint(0, 23)
    pending = rng.random() < 0.25 and near
    lines = [
        (
            f"You: {NAMES[i % len(NAMES)]} (#{i}), {rng.randint(18, 70)}y. "
            f"Traits 0-100: openness {rng.randint(0, 100)}, conscientiousness {rng.randint(0, 100)}, "
            f"extraversion {rng.randint(0, 100)}, agreeableness {rng.randint(0, 100)}, neuroticism {rng.randint(0, 100)}."
        ),
        f"Time: day 3 {hour:02d}:00, {'night' if hour < 6 or hour > 20 else 'day'}, 22C.",
        f"Needs 0=fine 100=critical: hunger {hunger}, thirst {thirst}, fatigue {fatigue}, loneliness {lonely}.",
        f"Inventory: food {food}, water {water}, wood {wood}.",
        "Nearby: "
        + (
            ", ".join(
                f"#{n} {NAMES[n % 10]} ({rng.choice(['friend', 'stranger', 'acquaintance'])})"
                for n in near
            )
            or "nobody"
        ),
        "Known places: river (dist 6), berry_bushes (dist 14), storehouse (dist 3), home (dist 5).",
        "Memories: [day 2] berry_bushes had food. [day 3] Bruno shared water with you.",
    ]
    if pending:
        lines.append(f"Pending: #{near[0]} offers 2 food for 3 wood.")
    lines.append("Actions: " + ", ".join(ACTIONS) + ".")
    lines.append(
        "Fields: action, target (agent # from Nearby), place (from Known places), resource, amount, reason (short)."
    )
    ctx = {
        "near": set(near),
        "places": {"river", "berry_bushes", "storehouse", "home"},
        "pending": bool(pending),
        "needs": {
            "hunger": hunger,
            "thirst": thirst,
            "fatigue": fatigue,
            "loneliness": lonely,
        },
        "inventory": {"food": food, "water": water, "wood": wood},
    }
    return "\n".join(lines), ctx


ARGS = {
    "move_to": ["place"],
    "gather": ["resource"],
    "talk": ["target"],
    "share_info": ["target"],
    "propose_trade": [
        "target",
        "offer_resource",
        "offer_amount",
        "request_resource",
        "request_amount",
    ],
    "give": ["target", "resource", "amount"],
}


def schema_for(ctx: dict, dynamic: bool) -> dict:
    if not dynamic:
        return SCHEMA
    arg_types = {
        "place": {"type": "string", "enum": sorted(ctx["places"])},
        "target": {"type": "integer", "enum": sorted(ctx["near"])},
        "resource": {"type": "string", "enum": RESOURCES},
        "amount": {"type": "integer", "minimum": 1, "maximum": 10},
        "offer_resource": {"type": "string", "enum": RESOURCES},
        "offer_amount": {"type": "integer", "minimum": 1, "maximum": 10},
        "request_resource": {"type": "string", "enum": RESOURCES},
        "request_amount": {"type": "integer", "minimum": 1, "maximum": 10},
    }
    variants = []
    for act in ACTIONS:
        args = ARGS.get(act, [])
        if "target" in args and not ctx["near"]:
            continue
        if act in ("accept_trade", "reject_trade") and not ctx["pending"]:
            continue
        props = {"action": {"const": act}}
        props.update({k: arg_types[k] for k in args})
        props["reason"] = {"type": "string", "maxLength": 80}
        variants.append(
            {
                "type": "object",
                "properties": props,
                "required": ["action", *args, "reason"],
                "additionalProperties": False,
            }
        )
    return {"anyOf": variants}


def coherence(raw: str, ctx: dict) -> str:
    """Judges only observations with a pressing need (>= 70): does the action address the worst one?"""
    need, level = max(ctx["needs"].items(), key=lambda kv: kv[1])
    if level < 70:
        return "no_pressing_need"
    try:
        d = json.loads(raw)
    except json.JSONDecodeError:
        return "incoherent"
    a, res, place = d.get("action"), d.get("resource"), d.get("place")
    inv = ctx["inventory"]
    if (a == "eat" and inv["food"] == 0) or (a == "drink" and inv["water"] == 0):
        return "infeasible"
    ok = {
        "hunger": a == "eat"
        or (a == "gather" and res == "food")
        or (a == "move_to" and place in ("berry_bushes", "storehouse"))
        or a == "accept_trade",
        "thirst": a == "drink"
        or (a == "gather" and res == "water")
        or (a == "move_to" and place in ("river", "storehouse")),
        "fatigue": a in ("rest", "sleep") or (a == "move_to" and place == "home"),
        "loneliness": a
        in ("talk", "share_info", "form_group", "join_group", "propose_trade", "give"),
    }[need]
    return "coherent" if ok else "incoherent"


def validate(raw: str, ctx: dict) -> tuple[bool, str]:
    try:
        d = json.loads(raw)
    except json.JSONDecodeError:
        return False, "json"
    a = d.get("action")
    if a not in ACTIONS:
        return False, "action"
    if (
        a in ("talk", "share_info", "propose_trade", "give")
        and d.get("target") not in ctx["near"]
    ):
        return False, "target"
    if a in ("accept_trade", "reject_trade") and not ctx["pending"]:
        return False, "no_pending"
    if a == "move_to" and d.get("place") not in ctx["places"]:
        return False, "place"
    return True, "ok"


def call_ollama(
    url: str, model: str, prompt: str, max_tokens: int, keep_alive: str, schema: dict
) -> dict:
    body = {
        "model": model,
        "stream": False,
        "keep_alive": keep_alive,
        "think": False,
        "options": {"temperature": 0.7, "num_predict": max_tokens, "num_ctx": 2048},
        "messages": [
            {"role": "system", "content": SYSTEM},
            {"role": "user", "content": prompt},
        ],
    }
    if schema is not None:
        body["format"] = schema
    t0 = time.perf_counter()
    req = urllib.request.Request(
        url + "/api/chat",
        json.dumps(body).encode(),
        {"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=300) as r:
        out = json.loads(r.read())
    wall = time.perf_counter() - t0
    return {
        "wall": wall,
        "text": out["message"]["content"],
        "prompt_tokens": out.get("prompt_eval_count", 0),
        "gen_tokens": out.get("eval_count", 0),
        "prompt_s": out.get("prompt_eval_duration", 0) / 1e9,
        "gen_s": out.get("eval_duration", 0) / 1e9,
    }


def call_llama_server(
    url: str, model: str, prompt: str, max_tokens: int, _ka: str, schema: dict
) -> dict:
    body = {
        "model": model,
        "temperature": 0.7,
        "max_tokens": max_tokens,
        "cache_prompt": True,
        "chat_template_kwargs": {"enable_thinking": False},
        "messages": [
            {"role": "system", "content": SYSTEM},
            {"role": "user", "content": prompt},
        ],
    }
    if schema is not None:
        body["response_format"] = {
            "type": "json_schema",
            "json_schema": {"name": "decision", "schema": schema},
        }
    t0 = time.perf_counter()
    req = urllib.request.Request(
        url + "/v1/chat/completions",
        json.dumps(body).encode(),
        {"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=300) as r:
        out = json.loads(r.read())
    wall = time.perf_counter() - t0
    t = out.get("timings", {})
    u = out.get("usage", {})
    return {
        "wall": wall,
        "text": out["choices"][0]["message"]["content"],
        "prompt_tokens": u.get("prompt_tokens", 0),
        "gen_tokens": u.get("completion_tokens", 0),
        "prompt_s": t.get("prompt_ms", 0) / 1000,
        "gen_s": t.get("predicted_ms", 0) / 1000,
    }


def coherence_summary(results: list[dict]) -> dict:
    judged = [r["coherence"] for r in results if r["coherence"] != "no_pressing_need"]
    n = max(1, len(judged))
    return {
        "judged": len(judged),
        "coherent_rate": round(judged.count("coherent") / n, 3),
        "infeasible_rate": round(judged.count("infeasible") / n, 3),
    }


def pct(xs: list[float], p: float) -> float:
    if not xs:
        return float("nan")
    xs = sorted(xs)
    k = min(len(xs) - 1, max(0, round(p / 100 * (len(xs) - 1))))
    return xs[k]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--backend", choices=["ollama", "llama-server"], default="ollama")
    ap.add_argument("--url", default="http://127.0.0.1:11434")
    ap.add_argument("--model", required=True)
    ap.add_argument("--requests", type=int, default=64)
    ap.add_argument("--concurrency", type=int, default=2)
    ap.add_argument("--max-tokens", type=int, default=96)
    ap.add_argument("--keep-alive", default="60s")
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--out", type=Path)
    ap.add_argument(
        "--static-schema",
        action="store_true",
        help="one schema for all requests (no per-observation enums)",
    )
    ap.add_argument(
        "--no-schema",
        action="store_true",
        help="no grammar: measures decoding without constrained sampling",
    )
    a = ap.parse_args()

    call = call_ollama if a.backend == "ollama" else call_llama_server
    rng = random.Random(a.seed)
    jobs = [make_observation(rng, i) for i in range(a.requests)]

    dyn = not a.static_schema

    def schema_or_none(ctx):
        return None if a.no_schema else schema_for(ctx, dyn)

    call(
        a.url,
        a.model,
        jobs[0][0],
        a.max_tokens,
        a.keep_alive,
        schema_or_none(jobs[0][1]),
    )  # warm-up, excluded

    results, errors = [], 0
    t0 = time.perf_counter()
    with ThreadPoolExecutor(a.concurrency) as ex:
        futs = {
            ex.submit(
                call,
                a.url,
                a.model,
                p,
                a.max_tokens,
                a.keep_alive,
                schema_or_none(ctx),
            ): ctx
            for p, ctx in jobs
        }
        for f in as_completed(futs):
            try:
                r = f.result()
            except Exception as e:  # noqa: BLE001 - counted and reported
                errors += 1
                print("error:", e, file=sys.stderr)
                continue
            r["valid"], r["why"] = validate(r["text"], futs[f])
            r["coherence"] = coherence(r["text"], futs[f])
            results.append(r)
    wall = time.perf_counter() - t0

    lat = [r["wall"] * 1000 for r in results]
    gen = sum(r["gen_tokens"] for r in results)
    prm = sum(r["prompt_tokens"] for r in results)
    reasons: dict[str, int] = {}
    actions: dict[str, int] = {}
    for r in results:
        reasons[r["why"]] = reasons.get(r["why"], 0) + 1
        try:
            act = str(json.loads(r["text"]).get("action", "?"))
        except (ValueError, AttributeError):
            act = "<unparseable>"
        actions[act] = actions.get(act, 0) + 1
    summary = {
        "backend": a.backend,
        "model": a.model,
        "schema": "none" if a.no_schema else ("dynamic" if dyn else "static"),
        "requests": a.requests,
        "concurrency": a.concurrency,
        "errors": errors,
        "wall_s": round(wall, 2),
        "decisions_per_s": round(len(results) / wall, 2),
        "latency_ms": {
            "p50": round(pct(lat, 50)),
            "p95": round(pct(lat, 95)),
            "p99": round(pct(lat, 99)),
        },
        "aggregate_gen_tok_s": round(gen / wall, 1),
        "aggregate_prompt_tok_s": round(prm / wall, 1),
        "per_seq_gen_tok_s": round(
            statistics.mean(
                r["gen_tokens"] / r["gen_s"] for r in results if r["gen_s"] > 0
            ),
            1,
        ),
        "avg_prompt_tokens": round(prm / max(1, len(results))),
        "avg_gen_tokens": round(gen / max(1, len(results)), 1),
        "valid_rate": round(sum(r["valid"] for r in results) / max(1, len(results)), 3),
        "validation": reasons,
        "actions": dict(sorted(actions.items(), key=lambda kv: -kv[1])),
        "pressing_need": coherence_summary(results),
        "sample": [r["text"] for r in results[:3]],
    }
    print(json.dumps(summary, indent=2))
    if a.out:
        a.out.parent.mkdir(parents=True, exist_ok=True)
        a.out.write_text(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
