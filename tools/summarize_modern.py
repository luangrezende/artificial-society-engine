"""Paired summary of modern-village runs: control and treatment arms over the same seeds.

usage: python -I tools/summarize_modern.py --runs runs/pend079 --control 16a-modern-baseline --treatment 16b-modern-hybrid
       [--start <dir with start-s<seed>/summary.json>] [--json out.json]
"""
import argparse
import json
import math
import sqlite3
import statistics
from collections import Counter
from pathlib import Path

MODERN_ACTIONS = ["work", "buy", "sell", "call", "vote", "vote_law", "run_for_office", "propose_law", "worship", "study",
                  "see_doctor", "leisure"]
COUNTERS = ["shifts", "shifts_unpaid", "purchases", "sales", "items_bought", "calls", "ballots", "law_ballots", "candidacies",
            "laws_proposed", "laws_passed", "worship", "study", "doctor_visits", "leisure", "jobs_taken"]
GATES = [f"gate_{g}" for g in ["ok", "pregnant", "no_partner", "lives_apart", "hungry", "no_food_at_home", "house_full", "enough_children"]]
T975 = {1: 12.706, 2: 4.303, 3: 3.182, 4: 2.776, 5: 2.571, 6: 2.447, 7: 2.365, 8: 2.306, 9: 2.262}


def culture_spread(culture):
    return statistics.fmean(v["sd"] for v in culture.values())


def run_row(seed_dir, start=None):
    j = json.loads((seed_dir / "summary.json").read_text(encoding="utf-8"))
    m = j["metrics"]["modern"]
    cog = j["metrics"]["cognition"]
    row = {
        "seed": int(seed_dir.name.split("-")[-1]),
        "alive": j["metrics"]["alive"],
        "births": j["metrics"]["counters"]["births"],
        "deaths": j["metrics"]["counters"]["deaths"],
        "talks": j["metrics"]["counters"]["talks"],
        "happiness": j["metrics"]["wellbeing"]["mean_happiness"],
        "conservation_ok": j["conservation_ok"],
        "money_ok": m["money_ok"],
        "gini": m["wealth_gini"],
        "treasury": m["treasury"],
        "tax_pct": m["tax_pct"],
        "benefit": m["benefit"],
        "elections": len(m["elections"]),
        "mayor_changes": sum(1 for e in m["elections"] if e["winner"] != e["incumbent"] and e["winner"] >= 0),
        "culture_spread": culture_spread(m["culture"]),
        "llm_decisions": cog.get("llm", 0),
        "valid_rate": cog.get("valid_rate", 1.0),
        "state_hash": j["state_hash"],
    }
    for k in COUNTERS:
        row[k] = m["counters"][k]
    disease = m.get("disease")
    if disease is not None:
        row["disease_cases"] = disease["cases"]
        row["disease_treated"] = disease["treated"]
        row["disease_deaths"] = disease["deaths"]
        row["conversions"] = m["conversions"]
        row["faith_lost"] = m["faith_lost"]
        believers = {name: n for name, n in m["faith"].items() if name != "none"}
        row["religions_alive"] = sum(1 for n in believers.values() if n > 0)
        row["largest_religion_share"] = max(believers.values(), default=0) / max(1, j["metrics"]["alive"])
        row["no_religion"] = m["faith"].get("none", 0)
    for gate, days in j["metrics"].get("conception_gate", {}).items():
        row[f"gate_{gate}"] = days
    if start is not None:
        s = json.loads(start.read_text(encoding="utf-8"))["metrics"]["modern"]
        row["culture_spread_change"] = row["culture_spread"] - culture_spread(s["culture"])
    db = seed_dir / "history.db"
    chosen = Counter()
    if db.exists():
        con = sqlite3.connect(f"file:{db.as_posix()}?mode=ro", uri=True)
        for source, decision in con.execute("select source, decision from decisions"):
            try:
                action = json.loads(decision).get("action")
            except (TypeError, ValueError):
                continue
            chosen[(source, action)] += 1
        con.close()
    row["chosen"] = {f"{s}:{a}": n for (s, a), n in chosen.items()}
    return row


def mean_sd(values):
    values = [float(v) for v in values]
    if not values:
        return float("nan"), float("nan")
    return statistics.fmean(values), statistics.stdev(values) if len(values) > 1 else 0.0


def paired(control, treatment, key):
    seeds = sorted(set(control) & set(treatment))
    diffs = [treatment[s][key] - control[s][key] for s in seeds]
    mu, sd = mean_sd(diffs)
    n = len(diffs)
    half = T975.get(n - 1, 1.96) * sd / math.sqrt(n) if n > 1 else float("nan")
    return {"n": n, "mean": mu, "sd": sd, "ci95": [mu - half, mu + half], "established": n > 1 and (mu - half > 0 or mu + half < 0)}


def arm(runs, name, start_dir):
    rows = {}
    for seed_dir in sorted((runs / name).glob("seed-*")):
        if not (seed_dir / "summary.json").exists():
            continue
        seed = int(seed_dir.name.split("-")[-1])
        start = start_dir / f"start-s{seed}" / "summary.json" if start_dir else None
        rows[seed] = run_row(seed_dir, start if start and start.exists() else None)
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", required=True)
    ap.add_argument("--control", required=True)
    ap.add_argument("--treatment", required=True)
    ap.add_argument("--start")
    ap.add_argument("--json")
    a = ap.parse_args()
    runs = Path(a.runs)
    start_dir = Path(a.start) if a.start else None
    control = arm(runs, a.control, start_dir)
    treatment = arm(runs, a.treatment, start_dir)
    keys = ["alive", "births", "deaths", "talks", "happiness", "gini", "treasury", "tax_pct", "benefit", "elections", "mayor_changes", "culture_spread"] + COUNTERS
    rows = list(control.values()) + list(treatment.values())
    for optional in ["culture_spread_change", "disease_cases", "disease_treated", "disease_deaths", "conversions", "faith_lost",
                     "religions_alive", "largest_religion_share", "no_religion"] + GATES:
        if rows and all(optional in r for r in rows):
            keys.append(optional)
    out = {"control": a.control, "treatment": a.treatment, "seeds": sorted(set(control) & set(treatment)), "metrics": {}}
    print(f"{'metric':<22}{'control mean ± sd':>22}{'treatment mean ± sd':>24}{'paired diff [95% CI]':>34}")
    for k in keys:
        c = mean_sd(r[k] for r in control.values())
        t = mean_sd(r[k] for r in treatment.values())
        d = paired(control, treatment, k)
        out["metrics"][k] = {"control": c, "treatment": t, "paired": d}
        mark = " *" if d["established"] else ""
        print(f"{k:<22}{c[0]:>12.3f} ± {c[1]:<8.3f}{t[0]:>13.3f} ± {t[1]:<8.3f}"
              f"{d['mean']:>12.3f} [{d['ci95'][0]:.3f}, {d['ci95'][1]:.3f}]{mark}")
    checks = {name: all(r["conservation_ok"] and r["money_ok"] for r in rows.values()) for name, rows in
              ((a.control, control), (a.treatment, treatment))}
    print("conservation and money ledger:", checks)
    llm = [r["llm_decisions"] for r in treatment.values()]
    valid = [r["valid_rate"] for r in treatment.values()]
    print(f"treatment LLM decisions per run {mean_sd(llm)[0]:.1f} ± {mean_sd(llm)[1]:.1f}; valid rate {mean_sd(valid)[0]:.4f}")
    llm_modern = Counter()
    for r in treatment.values():
        for key, n in r["chosen"].items():
            source, action = key.split(":", 1)
            if source == "llm":
                llm_modern[action] += n
    print("actions chosen by the LLM (all seeds):", dict(llm_modern.most_common()))
    out["checks"] = checks
    out["llm_actions"] = dict(llm_modern)
    out["runs"] = {"control": control, "treatment": treatment}
    if a.json:
        Path(a.json).write_text(json.dumps(out, indent=2, ensure_ascii=False), encoding="utf-8")


if __name__ == "__main__":
    main()
