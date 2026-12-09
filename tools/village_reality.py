"""Compare modern-village runs with real-world targets, decade by decade.

Usage: python -I tools/village_reality.py RUN_DIR [RUN_DIR ...] [--targets docs/calibration/brasil-ibge.json]
                                           [--from-year Y] [--years N] [--step 10] [--json out.json]
       python -I tools/village_reality.py --compact RUN_DIR [...]   (writes village.json; history.db is then not needed)

Rates that need many people (life expectancy, infant mortality, fertility) pool every run's person-years, so a
handful of 10-person villages still gives one estimate; shares and inequality are the mean over living villages.
"""
import argparse
import json
import sqlite3
import statistics as st
import sys
from pathlib import Path

TICKS_PER_DAY = 144
AGE_GROUPS = [(0, 1), (1, 5)] + [(a, a + 5) for a in range(5, 85, 5)] + [(85, 200)]
ARRIVED = "came from outside to live with them"
KEPT = ("faith", "jobs", "wealth_gini", "culture")
WORK = {"brickmaker", "builder", "doctor", "farmer", "quarrier", "remote_worker", "sawyer", "shopkeeper", "teacher"}


def load_run(d):
    d = Path(d)
    summary = json.loads((d / "summary.json").read_text(encoding="utf-8"))
    tpy = TICKS_PER_DAY * float(summary["config"].get("life", {}).get("days_per_year", 1.0))
    final = summary["final_tick"]
    people = []
    for p in json.loads((d / "people.json").read_text(encoding="utf-8")):
        left = p.get("left_at")
        end = p["died_at"] if p["died_at"] is not None else left if left is not None else final
        born = p["born_at"] if p["born_at"] is not None else end - p["age_years"] * tpy
        people.append({"id": p["id"], "sex": p["sex"], "born": born / tpy, "died": None if p["died_at"] is None else p["died_at"] / tpy,
                       "left": None if left is None else left / tpy, "mother": p["mother"]})
    log = read_log(d)
    samples = [(t / tpy, js) for t, js in log["samples"]]
    causes = {int(a): note for a, note in log["causes"].items()}
    arrived = {b: t / tpy for t, b in log["arrived"]}
    pairs = [(t / tpy, a, b) for t, a, b in log["pairs"]]
    for p in people:
        p["entered"] = arrived.get(p["id"], p["born"])
    return {"dir": str(d), "final": final / tpy, "people": people, "samples": samples, "causes": causes,
            "arrivals": sorted(arrived.values()), "pairs": pairs}


def read_log(d):
    compact = d / "village.json"
    if compact.exists():
        return json.loads(compact.read_text(encoding="utf-8"))
    db = sqlite3.connect(d / "history.db")
    log = {"samples": [(t, {"modern": {k: js["modern"][k] for k in KEPT if k in js["modern"]}})
                       for t, js in ((t, json.loads(j)) for t, j in db.execute("select tick, json from metrics order by tick"))
                       if "modern" in js],
           "causes": {a: note for a, note in db.execute("select a, note from events where kind = 'death'")},
           "arrived": list(db.execute("select tick, b from events where kind = 'pair_bond' and note = ?", (ARRIVED,))),
           "pairs": list(db.execute("select tick, a, b from events where kind = 'pair_bond'"))}
    db.close()
    return log


def gone(p):
    """When the person stopped living in the village: death, or moving away (censored, not a death)."""
    ends = [t for t in (p["died"], p["left"]) if t is not None]
    return min(ends) if ends else None


def exposure(p, y0, y1, a0, a1):
    lo = max(y0, p["born"] + a0, p["entered"])
    hi = min(y1, p["born"] + a1, gone(p) if gone(p) is not None else y1)
    return max(0.0, hi - lo)


def life_table(runs, y0, y1):
    expo = [0.0] * len(AGE_GROUPS)
    dead = [0] * len(AGE_GROUPS)
    for r, w0, w1 in runs:
        for p in r["people"]:
            for i, (a0, a1) in enumerate(AGE_GROUPS):
                expo[i] += exposure(p, w0, w1, a0, a1)
            if p["died"] is not None and w0 <= p["died"] < w1:
                age = p["died"] - p["born"]
                for i, (a0, a1) in enumerate(AGE_GROUPS):
                    if a0 <= age < a1:
                        dead[i] += 1
                        break
    if sum(dead) == 0:
        return None
    lx, e = 1.0, 0.0
    for i, (a0, a1) in enumerate(AGE_GROUPS):
        n = a1 - a0
        m = dead[i] / expo[i] if expo[i] > 0 else (1.0 if i == len(AGE_GROUPS) - 1 else 0.0)
        if i == len(AGE_GROUPS) - 1 or (expo[i] == 0 and all(x == 0 for x in expo[i:])):
            e += lx / m if m > 0 else 0.0
            break
        ax = 0.1 if a0 == 0 else n / 2
        q = min(1.0, n * m / (1 + (n - ax) * m))
        e += n * lx * (1 - q) + ax * lx * q
        lx *= 1 - q
    return e


def fertility(runs):
    expo, births, ages = {}, {}, []
    for r, w0, w1 in runs:
        by_id = {p["id"]: p for p in r["people"]}
        for p in r["people"]:
            if p["sex"] == "female":
                for a0 in range(10, 55, 5):
                    expo[a0] = expo.get(a0, 0.0) + exposure(p, w0, w1, a0, a0 + 5)
            m = by_id.get(p["mother"])
            if m is not None and w0 <= p["born"] < w1:
                age = p["born"] - m["born"]
                ages.append(age)
                a0 = max(10, min(50, int(age // 5) * 5))
                births[a0] = births.get(a0, 0) + 1
    tfr = sum(5 * births.get(a, 0) / expo[a] for a in expo if expo[a] > 0)
    return tfr, (st.mean(ages) if ages else None)


def infant_mortality(runs):
    births = deaths = 0
    for r, w0, w1 in runs:
        for p in r["people"]:
            births += w0 <= p["born"] < w1
            if p["died"] is not None and w0 <= p["died"] < w1 and p["died"] - p["born"] < 1:
                deaths += 1
    return 1000 * deaths / births if births else None


def sample_at(r, y):
    best = None
    for t, js in r["samples"]:
        if t <= y + 1e-9 and "modern" in js:
            best = js
    return best


def village_state(r, y):
    alive = [p for p in r["people"] if p["entered"] <= y and (gone(p) is None or gone(p) > y)]
    out = {"alive": len(alive)}
    if not alive:
        return out
    ages = sorted(y - p["born"] for p in alive)
    out["median_age"] = st.median(ages)
    out["share_0_14"] = sum(a < 15 for a in ages) / len(ages)
    out["share_65_plus"] = sum(a >= 65 for a in ages) / len(ages)
    js = sample_at(r, y)
    modern = (js or {}).get("modern") or {}
    faith = modern.get("faith") or {}
    total = sum(faith.values())
    if total:
        out["faith"] = {k: v / total for k, v in faith.items()}
    jobs = modern.get("jobs") or {}
    working = sum(v for k, v in jobs.items() if k in WORK)
    if working + jobs.get("unemployed", 0):
        out["unemployment"] = jobs.get("unemployed", 0) / (working + jobs.get("unemployed", 0))
    if "wealth_gini" in modern:
        out["gini"] = modern["wealth_gini"]
    culture = modern.get("culture") or {}
    if culture:
        out["culture_sd"] = st.mean(v["sd"] for v in culture.values())
    return out


def mean_sd(xs):
    xs = [x for x in xs if x is not None]
    if not xs:
        return None, None, 0
    return st.mean(xs), (st.stdev(xs) if len(xs) > 1 else 0.0), len(xs)


def window(runs, y0, y1):
    win = [(r, y0, min(y1, r["final"])) for r in runs]
    tfr, mother = fertility(win)
    states = [village_state(r, min(y1, r["final"])) for r in runs]
    living = [s for s in states if s["alive"] >= 5]
    row = {"from": y0, "to": y1, "villages": len(runs), "living": len(living),
           "alive": mean_sd([s["alive"] for s in states]),
           "life_expectancy": life_table(win, y0, y1), "infant_mortality": infant_mortality(win),
           "fertility": tfr, "mother_age": mother}
    for k in ("median_age", "share_0_14", "share_65_plus", "unemployment", "gini", "culture_sd"):
        row[k] = mean_sd([s.get(k) for s in living])
    faiths = {}
    for s in living:
        for k, v in s.get("faith", {}).items():
            faiths.setdefault(k, []).append(v)
    row["faith"] = {k: mean_sd(v) for k, v in faiths.items()}
    deaths = {}
    for r, w0, w1 in win:
        for p in r["people"]:
            if p["died"] is not None and w0 <= p["died"] < w1:
                c = r["causes"].get(p["id"], "?")
                deaths[c] = deaths.get(c, 0) + 1
    row["death_causes"] = deaths
    row["arrivals"] = sum(w0 <= t < w1 for r, w0, w1 in win for t in r["arrivals"])
    row["departures"] = sum(p["left"] is not None and w0 <= p["left"] < w1 for r, w0, w1 in win for p in r["people"])
    same = formed = 0
    for r, w0, w1 in win:
        sex = {p["id"]: p["sex"] for p in r["people"]}
        for t, a, b in r["pairs"]:
            if w0 <= t < w1:
                formed += 1
                same += sex.get(a) == sex.get(b)
    row["same_sex_pairs"] = same / formed if formed else None
    return row


def fmt(v, pct=False, nd=1):
    if v is None:
        return "—"
    if isinstance(v, tuple):
        m, s, n = v
        if m is None:
            return "—"
        return f"{fmt(m, pct, nd)} ± {fmt(s, pct, nd)}"
    return f"{100 * v:.{nd}f}%" if pct else f"{v:.{nd}f}"


def report(rows, targets):
    t = targets["targets"]
    last = rows[-1]
    lines = [f"Aldeias: {last['villages']} · vivas (≥ 5 pessoas) no fim: {last['living']}", "",
             "| Indicador | Vila (último período) | Real | Fonte |", "|---|---|---|---|"]
    spec = [("life_expectancy", "Expectativa de vida (anos)", False), ("infant_mortality", "Mortalidade infantil (por mil)", False),
            ("fertility", "Fecundidade (filhos por mulher)", False), ("mother_age", "Idade média da mãe", False),
            ("median_age", "Idade mediana", False), ("share_0_14", "0–14 anos", True), ("share_65_plus", "65 anos ou mais", True),
            ("same_sex_pairs", "Casais do mesmo sexo (formados no período)", True), ("unemployment", "Desemprego", True), ("gini", "Gini (vila: riqueza; real: renda)", False)]
    for key, label, pct in spec:
        real = t[key]["value"]
        lines.append(f"| {label} | {fmt(last[key], pct, 2 if key in ('fertility', 'gini') else 1)} | "
                     f"{fmt(real, pct, 2 if key in ('fertility', 'gini') else 1)} | {t[key]['source']} |")
    for k, real in t["faith"]["value"].items():
        lines.append(f"| Fé: {k} | {fmt(last['faith'].get(k), True)} | {fmt(real, True)} | {t['faith']['source']} |")
    lines += ["", "| Período | Pessoas no fim | Chegadas | Saídas | Casais do mesmo sexo | e0 | Mort. inf. | TFR | Mediana | 0–14 | 65+ | Desemprego | Gini | dp cultural | Mortes por causa |",
              "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for r in rows:
        causes = ", ".join(f"{k} {v}" for k, v in sorted(r["death_causes"].items(), key=lambda kv: -kv[1]))
        lines.append(f"| {r['from']:.0f}–{r['to']:.0f} | {fmt(r['alive'])} | {r['arrivals']} | {r['departures']} | {fmt(r['same_sex_pairs'], True, 0)} | {fmt(r['life_expectancy'])} | {fmt(r['infant_mortality'])} | "
                     f"{fmt(r['fertility'], nd=2)} | {fmt(r['median_age'])} | {fmt(r['share_0_14'], True, 0)} | {fmt(r['share_65_plus'], True, 0)} | "
                     f"{fmt(r['unemployment'], True, 0)} | {fmt(r['gini'], nd=2)} | {fmt(r['culture_sd'], nd=3)} | {causes} |")
    return "\n".join(lines)


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("runs", nargs="+")
    ap.add_argument("--targets", default=str(Path(__file__).resolve().parent.parent / "docs" / "calibration" / "brasil-ibge.json"))
    ap.add_argument("--from-year", type=float)
    ap.add_argument("--years", type=float)
    ap.add_argument("--step", type=float, default=10)
    ap.add_argument("--json")
    ap.add_argument("--compact", action="store_true")
    a = ap.parse_args()
    if a.compact:
        for d in a.runs:
            (Path(d) / "village.json").write_text(json.dumps(read_log(Path(d))), encoding="utf-8")
        return
    runs = [load_run(d) for d in a.runs]
    y0 = a.from_year if a.from_year is not None else min(r["samples"][0][0] for r in runs)
    y_end = y0 + a.years if a.years else max(r["final"] for r in runs)
    rows, y = [], y0
    while y < y_end - 1e-9:
        rows.append(window(runs, y, min(y + a.step, y_end)))
        y += a.step
    print(report(rows, json.loads(Path(a.targets).read_text(encoding="utf-8"))))
    if a.json:
        Path(a.json).write_text(json.dumps(rows, indent=1, default=str), encoding="utf-8")


if __name__ == "__main__":
    main()
