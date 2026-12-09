"""Aggregates runs/<experiment>/seed-*/summary.json into one markdown table (mean ± sd over seeds) and a JSON file.

Usage: python -I tools/summarize_runs.py [--runs runs] [--out docs/reports/experiments-data.json] [--filter 0*]
Only reads files the engine wrote; nothing is estimated.
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import statistics
import sys
from pathlib import Path

COLUMNS = [
    ("alive", lambda m: m["alive"]),
    ("deaths", lambda m: m["counters"]["deaths"]),
    ("hunger", lambda m: m["wellbeing"]["mean_hunger"]),
    ("thirst", lambda m: m["wellbeing"]["mean_thirst"]),
    ("health", lambda m: m["wellbeing"]["mean_health"]),
    ("happiness", lambda m: m["wellbeing"]["mean_happiness"]),
    ("gini", lambda m: m["wellbeing"]["gini_carried"]),
    ("talks", lambda m: m["counters"]["talks"]),
    ("info_shared", lambda m: m["counters"]["info_shared"]),
    ("trades_ok", lambda m: m["counters"]["trades_accepted"]),
    ("gifts", lambda m: m["counters"]["gifts"]),
    ("help_given", lambda m: m["counters"]["help_given"]),
    ("groups", lambda m: m["counters"]["groups_formed"]),
    ("houses_built", lambda m: m["counters"]["buildings_built"]),
    ("friendships", lambda m: m["friendships"]),
    ("llm", lambda m: m["cognition"]["llm"]),
    ("utility", lambda m: m["cognition"]["utility"]),
    ("fallback", lambda m: m["cognition"]["fallback"]),
    (
        "valid",
        lambda m: m["cognition"]["valid_rate"] if m["cognition"]["llm"] else None,
    ),
    (
        "lat_p50",
        lambda m: (
            m["cognition"]["latency_ms"]["p50"]
            if m["cognition"]["latency_ms"]["count"]
            else None
        ),
    ),
    (
        "lat_p95",
        lambda m: (
            m["cognition"]["latency_ms"]["p95"]
            if m["cognition"]["latency_ms"]["count"]
            else None
        ),
    ),
    ("wall_s", lambda m: m["perf"]["wall_s"]),
]


def fmt(values: list[float | None]) -> str:
    xs = [x for x in values if x is not None]
    if not xs:
        return "-"
    mean = statistics.fmean(xs)
    if len(xs) == 1:
        return f"{mean:.3g}"
    return f"{mean:.3g} ± {statistics.stdev(xs):.2g}"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=Path, default=Path("runs"))
    ap.add_argument("--out", type=Path)
    ap.add_argument("--filter", default="*")
    a = ap.parse_args()

    table: dict[str, dict] = {}
    for exp in sorted(
        p for p in a.runs.iterdir() if p.is_dir() and fnmatch.fnmatch(p.name, a.filter)
    ):
        seeds = sorted(exp.glob("seed-*/summary.json"))
        if not seeds:
            continue
        rows = []
        for f in seeds:
            d = json.loads(f.read_text(encoding="utf-8"))
            rows.append(
                {
                    "seed": d["config"]["seed"],
                    "conservation_ok": d["conservation_ok"],
                    "days": d["metrics"]["day"],
                    **{name: get(d["metrics"]) for name, get in COLUMNS},
                }
            )
        table[exp.name] = {"seeds": rows}

    header = (
        "| experiment | seeds | days | conserved | "
        + " | ".join(n for n, _ in COLUMNS)
        + " |"
    )
    print(header)
    print("|" + "---|" * (header.count("|") - 1))
    for name, e in table.items():
        rows = e["seeds"]
        cells = [fmt([r[c] for r in rows]) for c, _ in COLUMNS]
        conserved = "yes" if all(r["conservation_ok"] for r in rows) else "NO"
        print(
            f"| {name} | {len(rows)} | {rows[0]['days']} | {conserved} | "
            + " | ".join(cells)
            + " |"
        )
    if a.out:
        a.out.parent.mkdir(parents=True, exist_ok=True)
        a.out.write_text(json.dumps(table, indent=2), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
