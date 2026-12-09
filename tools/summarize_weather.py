"""Paired summary of the weather experiment (19a control, 19b weather on): mean +- sd over seeds and the paired
difference with a 95% t interval. Usage: python -I tools/summarize_weather.py --runs runs/weather19 [--out file.json]"""

import argparse
import json
import math
import statistics
from pathlib import Path

T95 = {
    1: 12.706,
    2: 4.303,
    3: 3.182,
    4: 2.776,
    5: 2.571,
    6: 2.447,
    7: 2.365,
    8: 2.306,
    9: 2.262,
    10: 2.228,
}


def dig(d, *path, default=None):
    for p in path:
        if not isinstance(d, dict) or p not in d:
            return default
        d = d[p]
    return d


def measures(summary):
    m = summary["metrics"]
    c = m.get("counters", {})
    w = m.get("wellbeing", {})
    return {
        "alive": m.get("alive"),
        "deaths": c.get("deaths"),
        "births": c.get("births"),
        "mean_health": w.get("mean_health"),
        "mean_happiness": w.get("mean_happiness"),
        "mean_fatigue": w.get("mean_fatigue"),
        "illnesses": dig(m, "modern", "disease", "cases"),
        "illness_deaths": dig(m, "modern", "disease", "deaths"),
        "food_on_land": dig(m, "resources", "food", "land"),
        "food_stored": dig(m, "resources", "food", "stored"),
        "chills": dig(m, "weather", "chills", default=0),
        "rain_spells": dig(m, "weather", "spells", "rain", default=0),
        "snow_spells": dig(m, "weather", "spells", "snow", default=0),
    }


def load(arm_dir):
    out = {}
    for f in sorted(Path(arm_dir).glob("seed-*/summary.json")):
        out[int(f.parent.name.split("-")[1])] = measures(
            json.loads(f.read_text(encoding="utf-8"))
        )
    return out


def stat(values):
    vals = [v for v in values if v is not None]
    if not vals:
        return None
    sd = statistics.stdev(vals) if len(vals) > 1 else 0.0
    return {"mean": statistics.fmean(vals), "sd": sd, "n": len(vals)}


def paired(a, b):
    diffs = [b[s] - a[s] for s in a if s in b and a[s] is not None and b[s] is not None]
    if len(diffs) < 2:
        return None
    mean, sd = statistics.fmean(diffs), statistics.stdev(diffs)
    half = T95.get(len(diffs) - 1, 1.96) * sd / math.sqrt(len(diffs))
    return {
        "mean": mean,
        "ci95": [mean - half, mean + half],
        "n": len(diffs),
        "established": mean - half > 0 or mean + half < 0,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", required=True)
    ap.add_argument("--control", default="19a-weather-off")
    ap.add_argument("--treatment", default="19b-weather-on")
    ap.add_argument("--out")
    args = ap.parse_args()
    a, b = load(Path(args.runs) / args.control), load(Path(args.runs) / args.treatment)
    keys = next(iter(a.values())).keys()
    report = {
        "control": args.control,
        "treatment": args.treatment,
        "seeds": sorted(set(a) & set(b)),
        "measures": {},
    }
    for k in keys:
        ca = {s: v[k] for s, v in a.items()}
        cb = {s: v[k] for s, v in b.items()}
        report["measures"][k] = {
            "control": stat(ca.values()),
            "treatment": stat(cb.values()),
            "paired_difference": paired(ca, cb),
        }
    text = json.dumps(report, indent=2)
    if args.out:
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    for k, r in report["measures"].items():
        c, t, d = r["control"], r["treatment"], r["paired_difference"]
        fmt = lambda s: "N/D" if s is None else f"{s['mean']:.2f} +- {s['sd']:.2f}"
        diff = (
            "N/D"
            if d is None
            else f"{d['mean']:+.2f} [{d['ci95'][0]:+.2f}, {d['ci95'][1]:+.2f}]{' *' if d['established'] else ''}"
        )
        print(f"{k:16} control {fmt(c):>18}  weather {fmt(t):>18}  diff {diff}")


if __name__ == "__main__":
    main()
