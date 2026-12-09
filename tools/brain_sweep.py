"""Paired-seed sweep for brain experiments.

Every variant runs on the same seeds, so a seed gives the same world and founders in every variant and the
comparison is paired: per seed, variant minus reference. Reports mean, 95% CI of the paired difference and
action shares. Standard library only. A seed whose summary.json exists is reused, so after changing the engine
give the spec a new name or "out" folder.

    python -I tools/brain_sweep.py experiments/sweeps/pend012-baseline.json [--jobs 6] [--analyse-only]
"""
from __future__ import annotations

import argparse
import concurrent.futures as cf
import copy
import json
import math
import statistics
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_EXE = ROOT / "build" / "brain" / "apps" / "ase" / "ase.exe"

METRICS = {
    "alive": lambda m: m["alive"],
    "births": lambda m: m["counters"]["births"],
    "need_deaths": lambda m: m["mind"]["survival"]["need_deaths"],
    "founder_days": lambda m: m["mind"]["survival"]["founder_mean_days_lived"],
    "person_days": lambda m: m["mind"]["survival"]["person_days"],
    "drift": lambda m: m["mind"]["brain"].get("mean_drift_l2", 0.0),
}
SURVIVAL_ACTIONS = ("eat", "drink", "gather", "take", "rest", "sleep")


def set_path(cfg: dict, dotted: str, value) -> None:
    node = cfg
    *parents, leaf = dotted.split(".")
    for key in parents:
        node = node.setdefault(key, {})
    node[leaf] = value


def t975(n: int) -> float:
    z = 1.959964
    df = max(1, n - 1)
    return z + (z**3 + z) / (4 * df) + (5 * z**5 + 16 * z**3 + 3 * z) / (96 * df**2)


def ci(values: list[float]) -> tuple[float, float]:
    if len(values) < 2:
        return (values[0] if values else math.nan, math.nan)
    return statistics.fmean(values), t975(len(values)) * statistics.stdev(values) / math.sqrt(len(values))


def run_one(exe: Path, cfg_path: Path, seed: int, out: Path, days: int) -> str:
    if (out / "summary.json").exists():
        return "cached"
    cmd = [str(exe), "run", "--config", str(cfg_path), "--seed", str(seed), "--out", str(out), "--quiet"]
    if days > 0:
        cmd += ["--days", str(days)]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"{cfg_path.stem} seed {seed} exited {r.returncode}: {r.stderr[-400:]}")
    return "ran"


def load(out_dir: Path, variant: str, seeds: list[int]) -> dict[int, dict]:
    res = {}
    for seed in seeds:
        p = out_dir / variant / f"seed-{seed}" / "summary.json"
        if p.exists():
            s = json.loads(p.read_text(encoding="utf-8"))
            if not s.get("conservation_ok", False):
                raise RuntimeError(f"conservation failed: {p}")
            res[seed] = s["metrics"]
    return res


def action_shares(runs: dict[int, dict]) -> dict[str, float]:
    totals: dict[str, float] = {}
    for m in runs.values():
        for k, v in m["mind"].get("actions_begun", {}).items():
            totals[k] = totals.get(k, 0) + v
    n = sum(totals.values()) or 1
    return {k: v / n for k, v in sorted(totals.items(), key=lambda kv: -kv[1])}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("spec")
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--exe", default=str(DEFAULT_EXE))
    ap.add_argument("--analyse-only", action="store_true")
    args = ap.parse_args()

    spec_path = Path(args.spec)
    spec = json.loads(spec_path.read_text(encoding="utf-8"))
    base = json.loads((ROOT / spec["base"]).read_text(encoding="utf-8"))
    first, last = spec["seeds"]
    seeds = list(range(first, last + 1))
    days = int(spec.get("days", 0))
    out_dir = ROOT / spec.get("out", f"runs/sweeps/{spec_path.stem}")
    cfg_dir = out_dir / "configs"
    cfg_dir.mkdir(parents=True, exist_ok=True)

    jobs = []
    for name, overrides in spec["variants"].items():
        cfg = copy.deepcopy(base)
        cfg["name"] = name
        for k, v in overrides.items():
            set_path(cfg, k, v)
        p = cfg_dir / f"{name}.json"
        p.write_text(json.dumps(cfg, indent=2), encoding="utf-8")
        jobs += [(p, seed, out_dir / name / f"seed-{seed}") for seed in seeds]

    if not args.analyse_only:
        exe = Path(args.exe)
        with cf.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures = [pool.submit(run_one, exe, p, seed, out, days) for p, seed, out in jobs]
            for f in cf.as_completed(futures):
                f.result()

    ref = spec["reference"]
    data = {v: load(out_dir, v, seeds) for v in spec["variants"]}
    report = {"spec": spec, "n_seeds": len(seeds), "variants": {}}
    lines = [f"# {spec_path.stem}", "", spec.get("question", ""), "",
             f"{len(seeds)} paired seeds ({first}–{last}), {days or 'config'} days, reference `{ref}`. "
             "Diff = variant − reference per seed, mean ± 95% CI half-width.", "",
             "| Variant | " + " | ".join(METRICS) + " | " + " | ".join(f"Δ {k}" for k in ("alive", "need_deaths", "founder_days", "person_days")) + " | survival-action share |",
             "|---|" + "---|" * (len(METRICS) + 5)]
    for v, runs in data.items():
        common = sorted(set(runs) & set(data[ref]))
        row = {}
        for key, f in METRICS.items():
            row[key] = ci([float(f(runs[s])) for s in common])
        diffs = {}
        for key in ("alive", "need_deaths", "founder_days", "person_days"):
            f = METRICS[key]
            diffs[key] = ci([float(f(runs[s])) - float(f(data[ref][s])) for s in common])
        shares = action_shares(runs)
        surv = sum(shares.get(a, 0.0) for a in SURVIVAL_ACTIONS)
        report["variants"][v] = {"n": len(common), "metrics": row, "diff_vs_reference": diffs, "action_shares": shares,
                                 "survival_action_share": surv}
        cells = [f"{m:.2f} ± {h:.2f}" for m, h in row.values()]
        dcells = ["—" if v == ref else f"{m:+.2f} ± {h:.2f}" for m, h in diffs.values()]
        lines.append(f"| {v} | " + " | ".join(cells) + " | " + " | ".join(dcells) + f" | {surv:.3f} |")

    lines += ["", "Action shares (top 8):", ""]
    for v, r in report["variants"].items():
        top = ", ".join(f"{k} {p:.3f}" for k, p in list(r["action_shares"].items())[:8])
        lines.append(f"- {v}: {top}")
    (out_dir / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    (out_dir / "report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
