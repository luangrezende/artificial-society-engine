"""Discovery Experiment for the First Ten lab (ADR 0016).

Runs `ase genesis-lab` for every arm x seed, then reports mean +- sd over seeds and paired differences against the
learning arm. Arms: learning, frozen (no belief, model or network learning), recipe (true properties and a known
hut design), nosocial (learning without telling, teaching or demonstrating).

usage: python -I tools/genesis_experiment.py --exe build/genesis/apps/ase/ase.exe --out runs/genesis/discovery
       [--seeds 1,2,3,4,5] [--days 30] [--people 10] [--arms learning,frozen,recipe,nosocial] [--summarize-only]
"""

import argparse
import json
import math
import pathlib
import subprocess
import sys

ARMS = {
    "learning": ["arm=learning"],
    "frozen": ["arm=frozen"],
    "recipe": ["arm=recipe"],
    "nosocial": ["arm=learning", "social=false"],
}
METRICS = [
    "rain_sheltered_share",
    "home_rain_cover",
    "home_built_roof",
    "mean_wet",
    "mean_warmth",
    "health",
    "belief_error_all",
    "belief_pairs_known",
    "stability_loss",
    "brain_drift",
    "discoveries",
]


def run(exe, arm, seed, days, people, out):
    out.mkdir(parents=True, exist_ok=True)
    cmd = [exe, "genesis-lab", "--seed", str(seed), "--days", str(days), "--population", str(people), "--out", str(out), "--quiet"]
    for s in ARMS[arm]:
        cmd += ["--set", s]
    subprocess.run(cmd, check=True)


def stats(xs):
    n = len(xs)
    if n == 0:
        return {"n": 0}
    m = sum(xs) / n
    sd = math.sqrt(sum((x - m) ** 2 for x in xs) / (n - 1)) if n > 1 else 0.0
    return {"n": n, "mean": m, "sd": sd}


# Two-sided 95 % Student t quantiles for 1..30 degrees of freedom (index = df).
T975 = [0.0, 12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228, 2.201, 2.179, 2.160, 2.145,
        2.131, 2.120, 2.110, 2.101, 2.093, 2.086, 2.080, 2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042]


def paired(a, b):
    d = [x - y for x, y in zip(a, b)]
    s = stats(d)
    if s["n"] > 1:
        half = T975[s["n"] - 1] if s["n"] - 1 < len(T975) else 1.96
        s["ci95"] = [s["mean"] - half * s["sd"] / math.sqrt(s["n"]), s["mean"] + half * s["sd"] / math.sqrt(s["n"])]
        s["established"] = s["ci95"][0] > 0 or s["ci95"][1] < 0
    return s


def per_run(summary):
    row = dict(summary["means"])
    row["alive"] = summary["alive"]
    row["elements_standing"] = summary["elements_standing"]
    for k, v in summary["discoveries_by_kind"].items():
        row["disc_" + k] = v
    people = summary["people"]
    row["told"] = sum(p["counters"]["told"] for p in people)
    row["taught"] = sum(p["counters"]["taught"] for p in people)
    row["personality_shift"] = sum(
        sum(abs(p["personality"][t] - p["temperament"][t]) for t in p["temperament"]) for p in people) / len(people)
    # How different the people became: spread of what they know.
    known = [p["belief_pairs_known"] for p in people]
    row["known_spread"] = stats(known)["sd"] if len(known) > 1 else 0.0
    return row


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--seeds", default="1,2,3,4,5")
    ap.add_argument("--days", type=int, default=30)
    ap.add_argument("--people", type=int, default=10)
    ap.add_argument("--arms", default="learning,frozen,recipe,nosocial")
    ap.add_argument("--summarize-only", action="store_true")
    a = ap.parse_args()
    seeds = [int(s) for s in a.seeds.split(",")]
    arms = a.arms.split(",")
    root = pathlib.Path(a.out)
    rows = {}
    for arm in arms:
        rows[arm] = []
        for seed in seeds:
            d = root / arm / f"seed-{seed}"
            if not a.summarize_only:
                run(str(pathlib.Path(a.exe).resolve()), arm, seed, a.days, a.people, d)
            with open(d / "summary.json", encoding="utf-8") as f:
                rows[arm].append(per_run(json.load(f)))
    keys = sorted(rows[arms[0]][0].keys())
    report = {"days": a.days, "people": a.people, "seeds": seeds, "arms": {}, "paired_vs_learning": {}}
    for arm in arms:
        report["arms"][arm] = {k: stats([r[k] for r in rows[arm]]) for k in keys}
    if "learning" in rows:
        for arm in arms:
            if arm == "learning":
                continue
            report["paired_vs_learning"][arm] = {
                k: paired([r[k] for r in rows["learning"]], [r[k] for r in rows[arm]]) for k in keys}
    with open(root / "experiment.json", "w", encoding="utf-8") as f:
        json.dump(report, f, indent=1)
    print(f"{'metric':24s}" + "".join(f"{arm:>22s}" for arm in arms))
    for k in keys:
        line = f"{k:24s}"
        for arm in arms:
            s = report["arms"][arm][k]
            line += f"{s['mean']:>14.3f} +- {s['sd']:<5.3f}"
        print(line)
    print("\npaired learning - arm (mean, 95% CI, established):")
    for arm, ds in report["paired_vs_learning"].items():
        for k in METRICS + ["disc_cover", "disc_bridge", "disc_fire", "told", "known_spread", "personality_shift"]:
            if k in ds and "ci95" in ds[k]:
                s = ds[k]
                print(f"  {arm:9s} {k:22s} {s['mean']:+.3f} [{s['ci95'][0]:+.3f}, {s['ci95'][1]:+.3f}] {'yes' if s['established'] else 'no'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
