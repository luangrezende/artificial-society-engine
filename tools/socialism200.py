"""Paired summary of the 200-year socialism experiment: each arm against the control, seed by seed.

python -I tools/socialism200.py --runs runs/socialism200/full [--control 18a-control] [--years 25,50,100,150,199]
                                [--svg-dir docs/reports/img/socialism200]
Prints markdown: gates, the year-by-year paired differences (mean and 95 % interval, n seeds) for the main measures,
and the end-of-run regime counters. A difference whose interval excludes 0 is marked "established".
"""
import argparse
import json
import math
import statistics
import sys
from pathlib import Path

T95 = {1: 12.706, 2: 4.303, 3: 3.182, 4: 2.776, 5: 2.571, 6: 2.447, 7: 2.365, 8: 2.306, 9: 2.262, 10: 2.228}


def load(root: Path):
    arms = {}
    for arm in sorted(p for p in root.iterdir() if p.is_dir()):
        seeds = {}
        for s in sorted(arm.glob("seed-*")):
            f = s / "summary.json"
            if f.exists():
                seeds[int(s.name.split("-")[1])] = json.loads(f.read_text(encoding="utf-8"))
        if seeds:
            arms[arm.name] = seeds
    return arms


def at_year(series, year, key):
    rows = [r for r in series if r.get("day") is not None and r["day"] <= year]
    return rows[-1].get(key) if rows else None


def measures(j, year):
    m = j["metrics"]["modern"]
    macro = m["macro"]
    eco = m["economy"].get("days", [])
    housing = m["housing"].get("days", [])
    adults = at_year(macro, year, "adults") or 0
    employed = at_year(macro, year, "employed") or 0
    def cum(rows, key):
        return sum(r.get(key, 0) for r in rows if r.get("day", 0) <= year)
    return {
        "alive": at_year(macro, year, "alive"),
        "employed share": employed / adults if adults else None,
        "median money": at_year(macro, year, "median_money"),
        "wealth Gini": at_year(macro, year, "gini"),
        "top 1% share": at_year(macro, year, "top1_share"),
        "food price": at_year(macro, year, "food_price"),
        "births (to date)": at_year(macro, year, "births"),
        "deaths (to date)": at_year(macro, year, "deaths"),
        "departures (to date)": at_year(macro, year, "departures"),
        "homeless": at_year(housing, year, "homeless"),
        "street sales (to date)": cum(eco, "informal_sales"),
        "diverted (to date)": max((r.get("diverted", 0) for r in eco if r.get("day", 0) <= year), default=0),
    }


def interval(diffs):
    n = len(diffs)
    mean = statistics.fmean(diffs)
    if n < 2:
        return mean, None
    sd = statistics.stdev(diffs)
    return mean, T95.get(n - 1, 1.96) * sd / math.sqrt(n)


def fmt(x):
    if x is None:
        return "–"
    if abs(x) >= 100:
        return f"{x:,.0f}".replace(",", " ")
    return f"{x:.3f}"


def paired_table(arms, control, arm, years):
    a, b = arms[control], arms[arm]
    seeds = sorted(set(a) & set(b))
    lines = [f"**{arm} − {control}** (n = {len(seeds)} paired seeds: {', '.join(map(str, seeds))})", "",
             "| measure | " + " | ".join(f"year {y}" for y in years) + " |", "|---|" + "---:|" * len(years)]
    keys = list(measures(a[seeds[0]], years[0]).keys())
    for k in keys:
        cells = []
        for y in years:
            diffs = []
            for s in seeds:
                va, vb = measures(a[s], y)[k], measures(b[s], y)[k]
                if va is not None and vb is not None:
                    diffs.append(vb - va)
            if not diffs:
                cells.append("–")
                continue
            mean, half = interval(diffs)
            mark = " *" if half is not None and abs(mean) > half else ""
            cells.append(f"{fmt(mean)} ± {fmt(half) if half is not None else '?'}{mark}")
        lines.append(f"| {k} | " + " | ".join(cells) + " |")
    lines.append("")
    lines.append("± is the 95 % interval of the paired difference; * = established (interval excludes 0).")
    return "\n".join(lines)


def gates(arms):
    lines = ["| arm | runs | money ledger | conservation | need deaths (mean) | years run |", "|---|---:|---:|---:|---:|---:|"]
    for arm, seeds in arms.items():
        money = sum(1 for j in seeds.values() if j["metrics"]["modern"].get("money_ok"))
        cons = sum(1 for j in seeds.values() if j.get("conservation_ok", j.get("conservation", {}).get("ok", False)))
        need = statistics.fmean(j["metrics"]["mind"]["survival"]["need_deaths"] for j in seeds.values())
        days = min(j["metrics"]["day"] for j in seeds.values())
        lines.append(f"| {arm} | {len(seeds)} | {money}/{len(seeds)} | {cons}/{len(seeds)} | {need:.1f} | {days} |")
    return "\n".join(lines)


def regime_end(arms):
    lines = ["| arm | treasury | fund | cooperatives | guarantee shifts (unpaid) | town blocks / flats let | laws passed | street trade legal | band | cap |",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for arm, seeds in arms.items():
        mods = [j["metrics"]["modern"] for j in seeds.values()]

        def mean(*path, mods=mods):
            vals = []
            for m in mods:
                v = m
                for k in path:
                    v = v[k]
                vals.append(float(v))
            return statistics.fmean(vals)

        lines.append("| {} | {} | {} | {} | {} ({}) | {} / {} | {:.1f} | {:.0%} | {:.1f} | {} |".format(
            arm, fmt(mean("treasury")), fmt(mean("regime", "fund", "balance")),
            fmt(mean("regime", "cooperatives", "count")), fmt(mean("regime", "job_guarantee", "shifts")),
            fmt(mean("regime", "job_guarantee", "unpaid")), fmt(mean("regime", "social_housing", "commissioned")),
            fmt(mean("regime", "social_housing", "leases")), mean("regime", "laws", "passed"),
            mean("regime", "laws", "informal_legal"), mean("regime", "laws", "pay_band"),
            fmt(mean("regime", "laws", "inheritance_cap"))))
    return "\n".join(lines)


def svg_chart(arms, names, key, title, out: Path):
    w, h, pad = 640, 300, 44
    series = {}
    for arm in names:
        per_day = {}
        for j in arms[arm].values():
            for r in j["metrics"]["modern"]["macro"]:
                v = r.get(key)
                if key == "employed_share":
                    v = r["employed"] / r["adults"] if r.get("adults") else None
                if v is not None:
                    per_day.setdefault(r["day"], []).append(v)
        series[arm] = sorted((d, statistics.fmean(v)) for d, v in per_day.items())
    xs = [d for s in series.values() for d, _ in s]
    ys = [v for s in series.values() for _, v in s]
    if not xs:
        return
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    y1 = y1 if y1 > y0 else y0 + 1
    sx = lambda x: pad + (x - x0) / max(1, x1 - x0) * (w - 2 * pad)
    sy = lambda y: h - pad - (y - y0) / (y1 - y0) * (h - 2 * pad)
    colors = ["#2a6fdb", "#d1495b", "#5c946e", "#8c6bb1"]
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" font-family="sans-serif" font-size="12">',
             f'<text x="{pad}" y="20" font-size="14">{title}</text>',
             f'<line x1="{pad}" y1="{h - pad}" x2="{w - pad}" y2="{h - pad}" stroke="#999"/>',
             f'<text x="{pad}" y="{h - pad + 16}">{x0}</text><text x="{w - pad - 20}" y="{h - pad + 16}">{x1}</text>',
             f'<text x="4" y="{sy(y1) + 4}">{fmt(y1)}</text><text x="4" y="{sy(y0) + 4}">{fmt(y0)}</text>']
    for i, (arm, pts) in enumerate(series.items()):
        c = colors[i % len(colors)]
        path = " ".join(f"{sx(d):.1f},{sy(v):.1f}" for d, v in pts)
        parts.append(f'<polyline fill="none" stroke="{c}" stroke-width="2" points="{path}"/>')
        parts.append(f'<text x="{w - pad - 150}" y="{40 + 16 * i}" fill="{c}">{arm} (mean of {len(arms[arm])})</text>')
    parts.append("</svg>")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(parts), encoding="utf-8")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", required=True)
    ap.add_argument("--control", default="18a-control")
    ap.add_argument("--years", default="25,50,100,150,199")
    ap.add_argument("--svg-dir")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    arms = load(Path(a.runs))
    years = [int(y) for y in a.years.split(",")]
    print("## Gates\n")
    print(gates(arms))
    print("\n## Regime at the end (mean over seeds)\n")
    print(regime_end(arms))
    if a.control in arms:
        for arm in arms:
            if arm != a.control:
                print("\n## " + arm + "\n")
                print(paired_table(arms, a.control, arm, years))
    if a.svg_dir and a.control in arms:
        main_arms = [x for x in (a.control, "18b-socialism", "18c-socialism-locked") if x in arms]
        for key, title in (("gini", "Wealth Gini"), ("median_money", "Median adult money"), ("alive", "People alive"),
                           ("employed_share", "Employed share of adults"), ("food_price", "Food price")):
            svg_chart(arms, main_arms, key, title, Path(a.svg_dir) / f"{key}.svg")


if __name__ == "__main__":
    main()
