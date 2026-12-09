"""Server vs native llama.cpp on identical decision jobs (PEND-004).

prep   : renders the 96 decision prompts through the server's chat template and writes one GBNF grammar per job,
         so both sides decode the same tokens under the same grammar.
server : sends the jobs to llama-server's /completion with that grammar and the same samplers as native_bench.
score  : validates a native_bench output file with bench.py's validator.
"""

import argparse
import json
import random
import statistics
import sys
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import bench  # noqa: E402

REASON_MAX = 80


def lit(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def key(name: str) -> str:
    return lit('"' + name + '"')


def value_rule(spec: dict) -> str:
    if "enum" in spec:
        if spec.get("type") == "integer":
            return "(" + " | ".join(lit(str(v)) for v in spec["enum"]) + ")"
        return "(" + " | ".join(lit('"' + v + '"') for v in spec["enum"]) + ")"
    if spec.get("type") == "integer":
        lo, hi = spec["minimum"], spec["maximum"]
        return "(" + " | ".join(lit(str(v)) for v in range(lo, hi + 1)) + ")"
    raise ValueError(spec)


def gbnf(schema: dict) -> str:
    """Grammar for bench.schema_for's shape: anyOf objects, properties in schema order, all required."""
    rules = ["ws ::= [ \\n]{0,2}", 'reason ::= "\\"" char{0,%d} "\\""' % REASON_MAX,
             'char ::= [^"\\\\\\x00-\\x1F] | "\\\\" ["\\\\/bfnrt]']
    alts = []
    for i, v in enumerate(schema["anyOf"]):
        parts = []
        for name, spec in v["properties"].items():
            if name == "action":
                val = lit('"' + spec["const"] + '"')
            elif name == "reason":
                val = "reason"
            else:
                val = value_rule(spec)
            parts.append(f"{key(name)} ws \":\" ws {val}")
        rules.append(f"v{i} ::= \"{{\" ws " + " ws \",\" ws ".join(parts) + " ws \"}\"")
        alts.append(f"v{i}")
    return "\n".join(["root ::= " + " | ".join(alts)] + rules) + "\n"


def post(url: str, body: dict, timeout: float = 300) -> dict:
    req = urllib.request.Request(url, json.dumps(body).encode(), {"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read())


def prep(a) -> int:
    rng = random.Random(a.seed)
    jobs = [bench.make_observation(rng, i) for i in range(a.requests + 1)]
    out = []
    for i, (prompt, ctx) in enumerate(jobs):
        msgs = [{"role": "system", "content": bench.SYSTEM}, {"role": "user", "content": prompt}]
        r = post(a.url + "/apply-template", {"messages": msgs, "chat_template_kwargs": {"enable_thinking": False}})
        out.append({"i": i, "prompt": r["prompt"], "grammar": gbnf(bench.schema_for(ctx, True)), "ctx": ctx})
    Path(a.jobs).write_text("\n".join(json.dumps(j, default=sorted) for j in out) + "\n", encoding="utf-8")
    with open(a.jobs + ".bin", "wb") as f:
        for j in out:
            for s in (j["prompt"], j["grammar"]):
                b = s.encode("utf-8")
                f.write(f"{len(b)}\n".encode() + b)
    print(f"{len(out)} jobs (first is warm-up) -> {a.jobs}")
    return 0


def load_jobs(path: str) -> list[dict]:
    return [json.loads(line) for line in Path(path).read_text(encoding="utf-8").splitlines() if line.strip()]


def summarize(kind: str, texts: dict[int, str], gen: dict[int, int], prm: dict[int, int], wall: float,
              jobs: list[dict], extra: dict) -> dict:
    ok = [bench.validate(texts[i], jobs[i]["ctx"])[0] for i in texts]
    return {
        "backend": kind, "requests": len(texts), "wall_s": round(wall, 2),
        "decisions_per_s": round(len(texts) / wall, 2),
        "aggregate_gen_tok_s": round(sum(gen.values()) / wall, 1),
        "aggregate_prompt_tok_s": round(sum(prm.values()) / wall, 1),
        "avg_gen_tokens": round(statistics.mean(gen.values()), 1),
        "valid_rate": round(sum(ok) / max(1, len(ok)), 3),
        "sample": [texts[i] for i in sorted(texts)[:3]], **extra,
    }


def server(a) -> int:
    jobs = load_jobs(a.jobs)

    def one(j: dict) -> tuple[int, str, int, int]:
        r = post(a.url + "/completion", {
            "prompt": j["prompt"], "grammar": j["grammar"], "n_predict": 96, "temperature": 0.7, "top_k": 40,
            "samplers": ["top_k", "temperature"], "seed": 1000 + j["i"], "cache_prompt": True})
        return j["i"], r["content"], r["timings"]["predicted_n"], r["timings"]["prompt_n"]

    one(jobs[0])
    texts, gen, prm = {}, {}, {}
    t0 = time.perf_counter()
    with ThreadPoolExecutor(a.concurrency) as ex:
        for f in as_completed([ex.submit(one, j) for j in jobs[1:]]):
            i, t, g, p = f.result()
            texts[i], gen[i], prm[i] = t, g, p
    s = summarize("llama-server", texts, gen, prm, time.perf_counter() - t0, jobs,
                  {"slots": a.concurrency, "label": a.label})
    print(json.dumps(s, indent=1))
    Path(a.out).write_text(json.dumps(s, indent=1))
    return 0


def score(a) -> int:
    jobs = load_jobs(a.jobs)
    run = json.loads(Path(a.native).read_text(encoding="utf-8"))
    texts = {r["i"]: r["text"] for r in run["results"] if r["i"] > 0}
    gen = {r["i"]: r["gen"] for r in run["results"] if r["i"] > 0}
    prm = {r["i"]: r["prompt"] for r in run["results"] if r["i"] > 0}
    s = summarize("native", texts, gen, prm, run["wall_s"], jobs,
                  {k: v for k, v in run.items() if k not in ("results", "wall_s")} | {"label": a.label})
    print(json.dumps(s, indent=1))
    Path(a.out).write_text(json.dumps(s, indent=1))
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["prep", "server", "score"])
    ap.add_argument("--url", default="http://127.0.0.1:8093")
    ap.add_argument("--jobs", required=True)
    ap.add_argument("--requests", type=int, default=96)
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--concurrency", type=int, default=16)
    ap.add_argument("--native")
    ap.add_argument("--out")
    ap.add_argument("--label", default="")
    a = ap.parse_args()
    return {"prep": prep, "server": server, "score": score}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
