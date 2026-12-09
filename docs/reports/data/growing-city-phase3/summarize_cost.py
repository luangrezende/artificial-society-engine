import json
import statistics
import sys
from pathlib import Path

root = Path(sys.argv[1])
seeds = [1, 2, 3, 4, 5]
SUB = ("actions", "cognition", "economy", "memory", "needs", "perception", "persistence")
load = {(r["arm"], r["seed"]): r for r in json.loads((root / "load.json").read_text(encoding="utf-8-sig"))}


def read(arm, seed):
    s = json.loads((root / f"{arm}-{seed}" / "summary.json").read_text(encoding="utf-8"))
    m = s["metrics"]
    macro = m["modern"]["macro"]
    alive = statistics.mean(d["alive"] for d in macro)
    perf = m["perf"]
    per_day = perf["tick_ms_mean"] * 1000.0 * 144.0 / alive
    c = m["modern"]["commerce"]
    return {
        "mean_alive": alive,
        "alive_end": m["alive"],
        "us_per_person_per_day": per_day,
        "tick_ms_mean": perf["tick_ms_mean"],
        "subsystem_us_per_person_per_day": {k: perf["subsystem_ms"][k] * 1000.0 * 144.0 / alive for k in SUB},
        "businesses_opened": sum(v["opened"] for v in c["kinds"].values()),
        "businesses_open_end": sum(v["open"] for v in c["kinds"].values()),
        "wall_s": perf["wall_s"],
        "conservation_ok": s["conservation_ok"],
        "money_ok": m["modern"]["money_ok"],
        "goods_ok": c["goods_ok"],
        "ase_exe_running_before": load[(arm, seed)]["ase_exe_running_before"],
        "cpu_pct_before": load[(arm, seed)]["cpu_pct_before"],
    }


rows = {(a, s): read(a, s) for a in ("on", "off") for s in seeds}
ratios = [rows[("on", s)]["us_per_person_per_day"] / rows[("off", s)]["us_per_person_per_day"] for s in seeds]
sub_ratio = {
    k: statistics.median(
        rows[("on", s)]["subsystem_us_per_person_per_day"][k] / rows[("off", s)]["subsystem_us_per_person_per_day"][k] for s in seeds
    )
    for k in SUB
    if all(rows[("off", s)]["subsystem_us_per_person_per_day"][k] > 0 for s in seeds)
}
out = {
    "design": "ase run --config experiments/16g-commerce.json --population 250 --days 40 --mode baseline --no-log --seed N, on vs --set modern.commerce=false, in series, order alternated by pair; us per person per day = tick_ms_mean x 144 / mean alive over the daily macro series",
    "per_run": {f"{a}-{s}": r for (a, s), r in rows.items()},
    "ratio_on_over_off_per_pair": dict(zip(map(str, seeds), ratios)),
    "ratio_median": statistics.median(ratios),
    "ratio_min": min(ratios),
    "ratio_max": max(ratios),
    "ratio_mean": statistics.mean(ratios),
    "ratio_sd": statistics.stdev(ratios),
    "subsystem_median_ratio": sub_ratio,
    "all_flags_ok": all(r["conservation_ok"] and r["money_ok"] and r["goods_ok"] for r in rows.values()),
}
for s, r in zip(seeds, ratios):
    on, off = rows[("on", s)], rows[("off", s)]
    print(f"pair {s}: on {on['us_per_person_per_day']:.1f} (alive {on['mean_alive']:.0f}, open {on['businesses_open_end']}, load {on['ase_exe_running_before']} exe {on['cpu_pct_before']}%) off {off['us_per_person_per_day']:.1f} (alive {off['mean_alive']:.0f}, load {off['ase_exe_running_before']} exe {off['cpu_pct_before']}%) ratio {r:.3f}")
print("median", out["ratio_median"], "min", out["ratio_min"], "max", out["ratio_max"], "mean", out["ratio_mean"], "sd", out["ratio_sd"])
print("subsystem median ratio", json.dumps(sub_ratio))
print("flags", out["all_flags_ok"])
if len(sys.argv) > 2:
    Path(sys.argv[2]).write_text(json.dumps(out, indent=2), encoding="utf-8")
