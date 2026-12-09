"""Long-run observation of the First Ten lab (PEND-151, ADR 0016).

Runs `ase genesis-lab` for every arm x seed over a long span and reads the `daily` rows of each summary: what stands
at the end of every day and the cumulative counters. Reports, per window of days, mean +- sd over seeds (n = seeds),
paired differences against the learning arm, and the change inside each arm from the first month to the last window.

usage: python -I tools/genesis_longrun.py --exe build/genesis/apps/ase/ase.exe --out runs/genesis/longrun
       [--seeds 1,2,3,4,5] [--days 360] [--people 10] [--arms learning,frozen,nosocial] [--jobs 5]
       [--svg docs/reports/img/genesis-longrun.svg] [--summarize-only]
"""

import argparse
import concurrent.futures
import json
import math
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from genesis_experiment import ARMS, paired, stats  # noqa: E402

WINDOWS = [(1, 30), (31, 90), (91, 180), (181, 360)]
STATE = ["alive", "elements_standing", "home_rain_cover", "home_built_roof", "home_canopy_only", "health",
         "belief_error_all", "belief_pairs_known", "mean_trust"]
FLOW = ["rain_sheltered_share", "mean_wet", "mean_warmth", "cold_share", "placements_per_day", "collapse_ratio",
        "told_per_day", "taught_per_day", "experiments_per_day", "new_discoveries", "new_misconceptions"]


def run(exe, arm, seed, days, people, out):
    summary = out / "summary.json"
    if summary.exists():
        try:
            daily = json.loads(summary.read_text(encoding="utf-8")).get("daily", [])
            if len(daily) == days and "died" in daily[0]:
                return
        except json.JSONDecodeError:
            pass
    out.mkdir(parents=True, exist_ok=True)
    cmd = [exe, "genesis-lab", "--seed", str(seed), "--days", str(days), "--population", str(people), "--out", str(out), "--quiet"]
    for s in ARMS[arm]:
        cmd += ["--set", s]
    subprocess.run(cmd, check=True)


def window(daily, first, last):
    """State at the end of the window and what happened during it (counters by difference)."""
    if len(daily) < last:
        return None
    end = daily[last - 1]
    start = daily[first - 2] if first >= 2 else None
    c1 = end["counters"]
    c0 = start["counters"] if start else {k: 0.0 for k in c1}
    d = {k: c1[k] - c0[k] for k in c1}
    span = last - first + 1
    row = {k: end[k] for k in STATE}
    row["rain_sheltered_share"] = d["rain_ticks_sheltered"] / d["rain_ticks"] if d["rain_ticks"] else None
    row["mean_wet"] = d["wet_sum"] / d["lived_ticks"] if d["lived_ticks"] else None
    row["mean_warmth"] = d["warmth_sum"] / d["lived_ticks"] if d["lived_ticks"] else None
    row["cold_share"] = d["cold_ticks"] / d["lived_ticks"] if d["lived_ticks"] else None
    row["placements_per_day"] = d["placements"] / span
    row["collapse_ratio"] = d["collapses_own"] / d["placements"] if d["placements"] else None
    row["told_per_day"] = d["told"] / span
    row["taught_per_day"] = d["taught"] / span
    row["experiments_per_day"] = d["experiments"] / span
    row["new_discoveries"] = end["discoveries"] - (start["discoveries"] if start else 0)
    row["new_misconceptions"] = end["misconceptions"] - (start["misconceptions"] if start else 0)
    return row


def summarize(out, arms, seeds, days):
    windows = [(a, min(b, days)) for a, b in WINDOWS if a <= days]
    runs = {}
    for arm in arms:
        for seed in seeds:
            s = json.loads((out / arm / f"seed-{seed}" / "summary.json").read_text(encoding="utf-8"))
            runs[(arm, seed)] = s
    result = {"days": days, "seeds": seeds, "arms": arms, "windows": [f"{a}-{b}" for a, b in windows], "by_window": {},
              "vs_learning": {}, "late_minus_first_month": {}, "final": {}}
    rows = {(arm, seed, w): window(runs[(arm, seed)]["daily"], *w) for arm in arms for seed in seeds for w in windows}
    for w in windows:
        key = f"{w[0]}-{w[1]}"
        result["by_window"][key] = {}
        result["vs_learning"][key] = {}
        for arm in arms:
            result["by_window"][key][arm] = {}
            for m in STATE + FLOW:
                xs = [rows[(arm, s, w)][m] for s in seeds if rows[(arm, s, w)][m] is not None]
                result["by_window"][key][arm][m] = stats(xs)
            if arm != "learning" and "learning" in arms:
                result["vs_learning"][key][arm] = {}
                for m in STATE + FLOW:
                    pairs = [(rows[("learning", s, w)][m], rows[(arm, s, w)][m]) for s in seeds]
                    pairs = [p for p in pairs if p[0] is not None and p[1] is not None]
                    result["vs_learning"][key][arm][m] = paired([p[0] for p in pairs], [p[1] for p in pairs])
    first, last = windows[0], windows[-1]
    for arm in arms:
        result["late_minus_first_month"][arm] = {}
        for m in STATE + FLOW:
            pairs = [(rows[(arm, s, last)][m], rows[(arm, s, first)][m]) for s in seeds]
            pairs = [p for p in pairs if p[0] is not None and p[1] is not None]
            result["late_minus_first_month"][arm][m] = paired([p[0] for p in pairs], [p[1] for p in pairs])
        deaths = [runs[(arm, s)]["config"]["people"] - runs[(arm, s)]["alive"] for s in seeds]
        result["final"][arm] = {
            "deaths": stats(deaths),
            "elements_standing": stats([runs[(arm, s)]["elements_standing"] for s in seeds]),
            "discoveries": stats([len(runs[(arm, s)]["discoveries"]) for s in seeds]),
            "wall_seconds": stats([runs[(arm, s)]["wall_seconds"] for s in seeds]),
            "state_hash": {str(s): runs[(arm, s)]["state_hash"] for s in seeds},
        }
    result["deaths"] = death_report(runs, arms, seeds)
    result["curves"] = curves(runs, arms, seeds, days)
    return result


def death_report(runs, arms, seeds):
    """Every death with its day and what was wearing the body down when it died, plus totals per arm."""
    out = {}
    for arm in arms:
        rows = []
        for s in seeds:
            for day in runs[(arm, s)]["daily"]:
                for d in day["died"]:
                    causes = [k for k in ("cold", "hunger", "thirst") if d[k]]
                    rows.append({"seed": s, "day": day["day"], "name": d["name"], "causes": causes,
                                 "air_c_mean": day["air_c_mean"], "bush_food_stock": day["bush_food_stock"]})
        by_cause = {}
        for r in rows:
            key = "+".join(r["causes"]) or "none"
            by_cause[key] = by_cause.get(key, 0) + 1
        out[arm] = {"total": len(rows), "by_cause": by_cause, "list": rows}
    return out


def curves(runs, arms, seeds, days):
    """Mean over seeds of a few daily series; sheltered-in-rain over a trailing 7-day window."""
    out = {}
    for arm in arms:
        series = {"home_built_roof": [], "home_rain_cover": [], "belief_error_all": [], "discoveries": [],
                  "rain_sheltered_7d": [], "alive": [], "bush_food_stock": [], "air_c_mean": []}
        for d in range(days):
            for key in ("home_built_roof", "home_rain_cover", "belief_error_all", "discoveries", "alive", "bush_food_stock",
                        "air_c_mean"):
                series[key].append(sum(runs[(arm, s)]["daily"][d][key] for s in seeds) / len(seeds))
            shares = []
            for s in seeds:
                daily = runs[(arm, s)]["daily"]
                c1 = daily[d]["counters"]
                c0 = daily[d - 7]["counters"] if d >= 7 else {k: 0.0 for k in c1}
                rain = c1["rain_ticks"] - c0["rain_ticks"]
                if rain:
                    shares.append((c1["rain_ticks_sheltered"] - c0["rain_ticks_sheltered"]) / rain)
            series["rain_sheltered_7d"].append(sum(shares) / len(shares) if shares else None)
        out[arm] = series
    return out


COLORS = {"learning": "#257de0", "frozen": "#f47230", "nosocial": "#00b894", "recipe": "#f2a600"}
PANELS = [("home_built_roof", "Sleeping spot under a built roof (share of people)", 0.0, 1.0),
          ("home_rain_cover", "Rain kept off at the sleeping spot (engine)", 0.0, 1.0),
          ("rain_sheltered_7d", "Rain hours spent sheltered (trailing 7 days)", 0.0, 1.0),
          ("belief_error_all", "Mean |belief - truth| over all pairs", None, None),
          ("discoveries", "Verified discoveries (cumulative, whole lab)", 0.0, None),
          ("alive", "People alive", 0.0, None),
          ("bush_food_stock", "Food still on bushes (pieces, whole map)", 0.0, None),
          ("air_c_mean", "Air temperature, daily mean (C; same weather in every arm)", None, None)]
SHARED = {"air_c_mean"}


def nice_step(span):
    raw = span / 4
    mag = 10 ** math.floor(math.log10(raw)) if raw > 0 else 1
    for k in (1, 2, 2.5, 5, 10):
        if raw <= k * mag:
            return k * mag
    return 10 * mag


def svg(result, path):
    curves_ = result["curves"]
    arms = result["arms"]
    days = result["days"]
    pw, ph, gap_x, gap_y, left, top = 380, 170, 70, 80, 50, 70
    cols = 2
    rows_n = (len(PANELS) + cols - 1) // cols
    width = left + cols * pw + (cols - 1) * gap_x + 90
    height = top + rows_n * (ph + gap_y) + 10
    ink, soft, grid = "#191919", "#666666", "#e6e6e6"
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" '
             f'font-family="Segoe UI, Arial, sans-serif" font-size="12">',
             f'<rect width="{width}" height="{height}" fill="#ffffff"/>',
             f'<text x="{left}" y="28" font-size="16" fill="{ink}">Genesis lab over {days} days: mean of {len(result["seeds"])} seeds per arm</text>']
    lx = left
    for arm in arms:
        parts.append(f'<line x1="{lx}" y1="48" x2="{lx + 22}" y2="48" stroke="{COLORS[arm]}" stroke-width="2"/>')
        parts.append(f'<text x="{lx + 28}" y="52" fill="{ink}">{arm}</text>')
        lx += 110
    for i, (key, title, lo, hi) in enumerate(PANELS):
        x0 = left + (i % cols) * (pw + gap_x)
        y0 = top + (i // cols) * (ph + gap_y) + 30
        values = [v for arm in arms for v in curves_[arm][key] if v is not None]
        vmin = lo if lo is not None else min(values)
        vmax = hi if hi is not None else max(values)
        if vmax <= vmin:
            vmax = vmin + 1
        step = nice_step(vmax - vmin)
        if lo is None:
            vmin = step * math.floor(vmin / step)
        if hi is None:
            vmax = step * math.ceil(vmax / step)
        ticks = round((vmax - vmin) / step)
        parts.append(f'<text x="{x0}" y="{y0 - 12}" fill="{ink}">{title}</text>')
        for t in range(ticks + 1):
            v = vmin + step * t
            y = y0 + ph - ph * t / ticks
            parts.append(f'<line x1="{x0}" y1="{y:.1f}" x2="{x0 + pw}" y2="{y:.1f}" stroke="{grid}" stroke-width="1"/>')
            label = f"{round(v, 6):g}"
            parts.append(f'<text x="{x0 - 6}" y="{y + 4:.1f}" text-anchor="end" fill="{soft}" font-size="10">{label}</text>')
        for d in range(0, days + 1, 60 if days > 120 else 10):
            x = x0 + pw * d / days
            parts.append(f'<text x="{x:.1f}" y="{y0 + ph + 14}" text-anchor="middle" fill="{soft}" font-size="10">{d}</text>')
        parts.append(f'<text x="{x0 + pw}" y="{y0 + ph + 28}" text-anchor="end" fill="{soft}" font-size="10">day</text>')
        ends = []
        for arm in (arms[:1] if key in SHARED else arms):
            color = soft if key in SHARED else COLORS[arm]
            pts, seg = [], []
            for d, v in enumerate(curves_[arm][key]):
                if v is None:
                    if len(seg) > 1:
                        pts.append(seg)
                    seg = []
                    continue
                seg.append((x0 + pw * (d + 1) / days, y0 + ph - ph * (v - vmin) / (vmax - vmin)))
            if len(seg) > 1:
                pts.append(seg)
            for s in pts:
                d_attr = " ".join(f"{'M' if j == 0 else 'L'}{px:.1f},{py:.1f}" for j, (px, py) in enumerate(s))
                parts.append(f'<path d="{d_attr}" fill="none" stroke="{color}" stroke-width="2" stroke-linejoin="round">'
                             f'<title>{"all arms" if key in SHARED else arm}</title></path>')
            if pts and key not in SHARED:
                ends.append([pts[-1][-1][1], arm])
        ends.sort()
        for j in range(1, len(ends)):
            ends[j][0] = max(ends[j][0], ends[j - 1][0] + 13)
        for y, arm in ends:
            parts.append(f'<text x="{x0 + pw + 6}" y="{y + 4:.1f}" fill="{ink}" font-size="10">{arm}</text>')
    parts.append("</svg>")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(parts), encoding="utf-8")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="build/genesis/apps/ase/ase.exe")
    ap.add_argument("--out", default="runs/genesis/longrun")
    ap.add_argument("--seeds", default="1,2,3,4,5")
    ap.add_argument("--days", type=int, default=360)
    ap.add_argument("--people", type=int, default=10)
    ap.add_argument("--arms", default="learning,frozen,nosocial")
    ap.add_argument("--jobs", type=int, default=5)
    ap.add_argument("--svg")
    ap.add_argument("--summarize-only", action="store_true")
    a = ap.parse_args()
    out = pathlib.Path(a.out)
    seeds = [int(s) for s in a.seeds.split(",")]
    arms = a.arms.split(",")
    if not a.summarize_only:
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
            jobs = [pool.submit(run, a.exe, arm, seed, a.days, a.people, out / arm / f"seed-{seed}") for arm in arms for seed in seeds]
            for j in jobs:
                j.result()
    result = summarize(out, arms, seeds, a.days)
    (out / "longrun.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    if a.svg:
        svg(result, pathlib.Path(a.svg))
    last = result["windows"][-1]
    for arm in arms:
        w = result["by_window"][last][arm]
        print(f"{arm:9s} days {last}: roof {w['home_built_roof'].get('mean', 0):.2f} cover {w['home_rain_cover'].get('mean', 0):.2f} "
              f"sheltered {w['rain_sheltered_share'].get('mean', float('nan')):.2f} err {w['belief_error_all'].get('mean', 0):.3f} "
              f"alive {w['alive'].get('mean', 0):.1f}")


if __name__ == "__main__":
    main()
