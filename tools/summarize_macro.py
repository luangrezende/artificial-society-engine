"""Paired summary of two modern-town experiments run over the same seeds, from the daily macro series.

usage: python -I tools/summarize_macro.py --runs runs/macro17 --a 17a-macro-equal --b 17b-macro-rich
       [--years 0,1,5,10,25,49] [--svg docs/reports/img/macro17.svg]
       [--runs-b runs/other --label-a old --label-b new --title "..."]   (B from another runs folder)
"""
import argparse
import json
import math
import statistics
import sys
from pathlib import Path

INK, INK2, GRID, AXIS, SURFACE = "#191919", "#666666", "#e7e7e7", "#c2c2c2", "#ffffff"
COLORS = {"a": "#257de0", "b": "#f47230"}


def load(runs: Path, exp: str) -> dict[int, dict]:
    out = {}
    for summary in sorted((runs / exp).glob("seed-*/summary.json")):
        data = json.loads(summary.read_text(encoding="utf-8"))
        modern = data.get("metrics", {}).get("modern") or {}
        if not modern.get("macro"):
            continue
        macro = {row["day"]: dict(row) for row in modern["macro"]}
        for row in (modern.get("economy") or {}).get("days", []):
            if row["day"] in macro:
                macro[row["day"]].update({k: v for k, v in row.items() if k != "day"})
        out[int(summary.parent.name.split("-")[1])] = {
            "macro": macro,
            "money_ok": modern.get("money_ok"),
            "rich": modern.get("rich", []),
            "end": {k: modern.get(k) for k in ("treasury", "tax_pct", "benefit")} | {"laws": len(modern.get("laws", []))},
            "dir": summary.parent,
            "ticks_per_day": data["final_tick"] / max(1, max(row["day"] for row in modern["macro"]) + 1),
        }
    return out


def metric(row: dict, name: str) -> float:
    if name == "employed_share":
        return row["employed"] / row["adults"] if row["adults"] else 0.0
    if name == "rich_share":
        return row["rich_money"] / row["money_total"] if row["money_total"] else 0.0
    return float(row.get(name, 0))


METRICS = [
    ("alive", "people alive", "{:.0f}"),
    ("median_money", "median adult money", "{:.0f}"),
    ("gini", "wealth Gini", "{:.3f}"),
    ("top1_share", "top 1% share", "{:.3f}"),
    ("top01_share", "top 0.1% share", "{:.3f}"),
    ("rich_share", "share held by the 10 drawn", "{:.3f}"),
    ("rich_alive", "of the 10 drawn, alive", "{:.1f}"),
    ("rich_left", "of the 10 drawn, moved away", "{:.1f}"),
    ("money_total", "money in people's hands", "{:.0f}"),
    ("employed_share", "adults employed", "{:.3f}"),
    ("food_price", "food price (district 0)", "{:.1f}"),
    ("births", "births so far", "{:.0f}"),
    ("deaths", "deaths so far", "{:.0f}"),
    ("departures", "moved away so far", "{:.0f}"),
    ("productivity_mean", "output per shift vs recipe, open establishments", "{:.3f}"),
    ("farm_mean", "output per shift vs recipe, fields", "{:.3f}"),
    ("informal_sales", "street sales so far", "{:.0f}"),
    ("diverted", "public money diverted so far", "{:.0f}"),
]


def mean_sd(values: list[float], fmt: str) -> str:
    if not values:
        return "n/a"
    sd = statistics.stdev(values) if len(values) > 1 else 0.0
    return f"{fmt.format(statistics.fmean(values))} ± {fmt.format(sd)}"


def table(a: dict, b: dict, seeds: list[int], years: list[int], la: str, lb: str) -> str:
    lines = [f"n = {len(seeds)} paired seeds ({', '.join(map(str, seeds))}); mean ± sd; diff = B − A per seed.", ""]
    derived = {"employed_share": "employed", "rich_share": "rich_money"}
    first = a[seeds[0]]["macro"][min(a[seeds[0]]["macro"])]
    for name, label, fmt in METRICS:
        if derived.get(name, name) not in first:
            continue
        lines += [f"**{label}** (`{name}`)", "", f"| year | A {la} | B {lb} | diff B − A |", "|---:|---:|---:|---:|"]
        for y in years:
            pairs = [(metric(a[s]["macro"][y], name), metric(b[s]["macro"][y], name)) for s in seeds
                     if y in a[s]["macro"] and y in b[s]["macro"]]
            if not pairs:
                continue
            lines.append(f"| {y} | {mean_sd([p[0] for p in pairs], fmt)} | {mean_sd([p[1] for p in pairs], fmt)} | "
                         f"{mean_sd([p[1] - p[0] for p in pairs], fmt)} |")
        lines.append("")
    return "\n".join(lines)


def endpoints(a: dict, b: dict, seeds: list[int], la: str, lb: str) -> str:
    lines = ["**town hall at the end** (mean ± sd)", "", f"| | A {la} | B {lb} |", "|---|---:|---:|"]
    for key, fmt in (("treasury", "{:.0f}"), ("tax_pct", "{:.1f}"), ("benefit", "{:.1f}"), ("laws", "{:.1f}")):
        lines.append(f"| {key} | {mean_sd([float(a[s]['end'][key]) for s in seeds], fmt)} | "
                     f"{mean_sd([float(b[s]['end'][key]) for s in seeds], fmt)} |")
    return "\n".join(lines) + "\n"


def rich_fates(b: dict, seeds: list[int]) -> str:
    rows, ages, partnered, with_children, alive = [], [], 0, 0, 0
    for s in seeds:
        people_file = b[s]["dir"] / "people.json"
        if not b[s]["rich"] or not people_file.exists():
            continue
        people = json.loads(people_file.read_text(encoding="utf-8"))
        children: dict[int, int] = {}
        for p in people:
            for parent in (p.get("mother"), p.get("father")):
                if parent is not None:
                    children[parent] = children.get(parent, 0) + 1
        last_day = max(b[s]["macro"])
        for r in b[s]["rich"]:
            p = people[r]
            lived = (p["died_at"] / b[s]["ticks_per_day"]) if p["died_at"] is not None else last_day + 1
            ages.append(p["age_years"] - lived)
            partnered += p["partner"] is not None
            with_children += children.get(r, 0) > 0
            alive += bool(p["alive"])
            if p["died_at"] is not None:
                rows.append(lived)
    n = len(ages)
    if not n:
        return ""
    died = sorted(rows)
    return (f"**the drawn rich** ({n} over {len(seeds)} seeds): age on day 0 {statistics.fmean(ages):.1f} ± "
            f"{statistics.stdev(ages) if n > 1 else 0:.1f}; with a partner at the end or at death {partnered}; "
            f"with children {with_children}; alive at the end {alive}; median year of death "
            f"{died[len(died) // 2]:.0f}\n" if died else "")


def band(runs: dict, seeds: list[int], name: str) -> list[tuple[int, float, float, float]]:
    days = sorted(set.intersection(*(set(runs[s]["macro"]) for s in seeds)))
    out = []
    for d in days:
        v = [metric(runs[s]["macro"][d], name) for s in seeds]
        out.append((d, statistics.fmean(v), min(v), max(v)))
    return out


def nice_max(v: float) -> float:
    if v <= 0:
        return 1.0
    p = 10 ** math.floor(math.log10(v))
    for m in (1, 2, 2.5, 5, 10):
        if v <= m * p:
            return m * p
    return 10 * p


def fmt_tick(v: float) -> str:
    if v >= 1e6:
        return f"{v / 1e6:g}M"
    if v >= 1e3:
        return f"{v / 1e3:g}k"
    return f"{v:g}"


def panel(x0: float, y0: float, w: float, h: float, title: str, series: dict[str, list], ymax: float | None = None) -> str:
    pad_l, pad_b, pad_t = 44, 22, 26
    pw, ph = w - pad_l - 46, h - pad_b - pad_t
    days = [p[0] for s in series.values() for p in s]
    dmax = max(days) or 1
    top = ymax or nice_max(max(p[3] for s in series.values() for p in s))
    sx = lambda d: x0 + pad_l + pw * d / dmax
    sy = lambda v: y0 + pad_t + ph * (1 - v / top)
    out = [f'<text x="{x0 + pad_l}" y="{y0 + 14}" font-size="13" fill="{INK}" font-weight="600">{title}</text>']
    for i in range(5):
        v = top * i / 4
        out.append(f'<line x1="{x0 + pad_l}" x2="{x0 + pad_l + pw}" y1="{sy(v):.1f}" y2="{sy(v):.1f}" '
                   f'stroke="{AXIS if i == 0 else GRID}" stroke-width="1"/>')
        out.append(f'<text x="{x0 + pad_l - 6}" y="{sy(v) + 4:.1f}" font-size="10" fill="{INK2}" text-anchor="end">{fmt_tick(v)}</text>')
    for d in sorted({0, dmax // 2, dmax}):
        out.append(f'<text x="{sx(d):.1f}" y="{y0 + pad_t + ph + 15}" font-size="10" fill="{INK2}" text-anchor="middle">{d}</text>')
    ends = []
    for key, pts in series.items():
        c = COLORS[key]
        upper = " ".join(f"{sx(d):.1f},{sy(hi):.1f}" for d, _, _, hi in pts)
        lower = " ".join(f"{sx(d):.1f},{sy(lo):.1f}" for d, _, lo, _ in reversed(pts))
        out.append(f'<polygon points="{upper} {lower}" fill="{c}" fill-opacity="0.15" stroke="none"/>')
        line = " ".join(f"{sx(d):.1f},{sy(m):.1f}" for d, m, _, _ in pts)
        out.append(f'<polyline points="{line}" fill="none" stroke="{c}" stroke-width="2" stroke-linejoin="round"/>')
        ends.append([sy(pts[-1][1]), "A" if key == "a" else "B", sx(pts[-1][0])])
    ends.sort()
    for upper_end, lower_end in zip(ends, ends[1:]):
        if lower_end[0] - upper_end[0] < 12:
            mid = (upper_end[0] + lower_end[0]) / 2
            upper_end[0], lower_end[0] = mid - 6, mid + 6
    for y, name, x in ends:
        out.append(f'<text x="{x + 5:.1f}" y="{y + 4:.1f}" font-size="11" fill="{INK}">{name}</text>')
    return "\n".join(out)


def svg(a: dict, b: dict, seeds: list[int], label_a: str, label_b: str, title: str) -> str:
    panels = [
        ("Median adult money", "median_money", ("a", "b"), None),
        ("Wealth Gini (adults)", "gini", ("a", "b"), 1.0),
        ("Top 1% share of wealth", "top1_share", ("a", "b"), None),
        ("People alive", "alive", ("a", "b"), None),
        ("Share held by the 10 drawn", "rich_share", ("a", "b") if a[seeds[0]]["rich"] else ("b",), None),
        ("Adults employed", "employed_share", ("a", "b"), 1.0),
    ]
    w, h, cols = 330, 200, 3
    rows = math.ceil(len(panels) / cols)
    total_h = 70 + rows * h + 30
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{cols * w}" height="{total_h}" font-family="Segoe UI, sans-serif">',
             f'<rect width="100%" height="100%" fill="{SURFACE}"/>',
             f'<text x="16" y="24" font-size="15" fill="{INK}" font-weight="600">{title}: '
             f'{len(seeds)} paired seeds, years 0–{max(max(a[s]["macro"]) for s in seeds)}</text>',
             f'<rect x="16" y="38" width="14" height="3" fill="{COLORS["a"]}"/>'
             f'<text x="36" y="44" font-size="11" fill="{INK2}">A: {label_a}</text>',
             f'<rect x="330" y="38" width="14" height="3" fill="{COLORS["b"]}"/>'
             f'<text x="350" y="44" font-size="11" fill="{INK2}">B: {label_b}</text>',
             f'<text x="16" y="60" font-size="10" fill="{INK2}">line = mean over seeds, band = min–max; x axis = simulated year</text>']
    for i, (title, name, keys, ymax) in enumerate(panels):
        x0, y0 = (i % cols) * w, 70 + (i // cols) * h
        parts.append(panel(x0, y0, w, h, title, {k: band(a if k == "a" else b, seeds, name) for k in keys}, ymax))
    parts.append("</svg>")
    return "\n".join(parts)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=Path, required=True)
    ap.add_argument("--a", required=True)
    ap.add_argument("--b", required=True)
    ap.add_argument("--years", default="0,1,5,10,25,49")
    ap.add_argument("--svg", type=Path)
    ap.add_argument("--runs-b", type=Path, help="folder for B when it differs from --runs")
    ap.add_argument("--label-a", default="equal")
    ap.add_argument("--label-b", default="rich")
    ap.add_argument("--legend-a", default="everyone 10,000")
    ap.add_argument("--legend-b", default="same, 10 adults with 1,000,000")
    ap.add_argument("--title", default="Ten thousand people, ten millionaires")
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    a, b = load(args.runs, args.a), load(args.runs_b or args.runs, args.b)
    seeds = sorted(set(a) & set(b))
    if not seeds:
        raise SystemExit("no seed finished in both experiments")
    years = [int(y) for y in args.years.split(",")]
    print(f"A = {args.runs / args.a}, B = {(args.runs_b or args.runs) / args.b}")
    print(f"money conserved: A {[a[s]['money_ok'] for s in seeds]}, B {[b[s]['money_ok'] for s in seeds]}")
    print(table(a, b, seeds, years, args.label_a, args.label_b))
    print(endpoints(a, b, seeds, args.label_a, args.label_b))
    print(rich_fates(b, seeds))
    if args.svg:
        args.svg.parent.mkdir(parents=True, exist_ok=True)
        args.svg.write_text(svg(a, b, seeds, args.legend_a, args.legend_b, args.title), encoding="utf-8")
        print(f"chart: {args.svg}")


if __name__ == "__main__":
    main()
