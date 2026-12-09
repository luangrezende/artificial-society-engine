import json
import statistics
import sys
from pathlib import Path

root = Path(sys.argv[1])
arms = {"treatment": "16e-housing-kinds", "control": "16f-housing-control"}
seeds = [1, 2, 3, 4, 5]
rows = {}
for arm, name in arms.items():
    for seed in seeds:
        s = json.loads((root / "runs" / name / f"seed-{seed}" / "summary.json").read_text(encoding="utf-8"))
        m = s["metrics"]
        mo = m["modern"]
        h = mo["housing"]
        day59 = [d for d in h["days"] if d["day"] == 59]
        days = [d["day"] for d in h["days"]]
        rows[(arm, seed)] = {
            "crowding": h["crowding_mean_10_59"],
            "over": h["over_capacity_mean_10_59"],
            "homeless_mean": h["homeless_mean_10_59"],
            "window": h["days_10_59"],
            "first_day": min(days),
            "last_day": max(days),
            "samples": len(days),
            "homes_day59": day59[0]["homes"] if day59 else None,
            "capacity_day59": day59[0]["capacity"] if day59 else None,
            "residents_day59": day59[0]["residents"] if day59 else None,
            "homes_end": h["homes"],
            "apartments": h["homes"]["apartment"],
            "blocks_built": h["blocks_built"],
            "flats": h["flats"],
            "flats_let": h["flats_let"],
            "leases": h["leases_signed"],
            "evictions": h["evictions"],
            "rent_paid": h["rent_paid"],
            "mean_rent": h["mean_rent"],
            "seekers_peak": h["home_seekers_peak"],
            "alive": m["alive"],
            "births": m["counters"]["births"],
            "deaths": m["counters"]["deaths"],
            "departures": mo["departures"],
            "homeless_end": h["homeless_adults"],
            "conservation_ok": s["conservation_ok"],
            "money_ok": mo["money_ok"],
            "state_hash": s["state_hash"],
        }

def ms(xs):
    return f"{statistics.mean(xs):.3f} ± {statistics.stdev(xs):.3f}"

out = {"per_seed": {f"{a}-{s}": r for (a, s), r in rows.items()}}
print("seed | treatment crowding (over + homeless) | control crowding (over + homeless) | treatment lower")
wins = 0
for seed in seeds:
    t, c = rows[("treatment", seed)], rows[("control", seed)]
    lower = t["crowding"] < c["crowding"]
    wins += lower
    print(f"{seed} | {t['crowding']:.3f} ({t['over']:.3f} + {t['homeless_mean']:.3f}) | {c['crowding']:.3f} ({c['over']:.3f} + {c['homeless_mean']:.3f}) | {lower}")
summary = {}
for arm in arms:
    get = lambda k: [rows[(arm, s)][k] for s in seeds]
    summary[arm] = {k: ms(get(k)) for k in ("crowding", "over", "homeless_mean", "alive", "births", "departures", "homeless_end", "leases", "evictions", "apartments")}
    print(arm, json.dumps(summary[arm], ensure_ascii=False))
    for seed in seeds:
        r = rows[(arm, seed)]
        print(f"  seed {seed}: days {r['first_day']}-{r['last_day']} ({r['samples']}), window {r['window']}, homes@59 {r['homes_day59']} cap {r['capacity_day59']} res {r['residents_day59']}, "
              f"apartments {r['apartments']}, flats {r['flats']} let {r['flats_let']}, leases {r['leases']}, evictions {r['evictions']}, rent_paid {r['rent_paid']}, "
              f"alive {r['alive']}, births {r['births']}, deaths {r['deaths']}, departures {r['departures']}, homeless_end {r['homeless_end']}, "
              f"seekers_peak {r['seekers_peak']}, conservation {r['conservation_ok']}, money {r['money_ok']}, hash {r['state_hash']}")
out["mean_sd"] = summary
out["treatment_lower_in"] = wins
out["established"] = wins == len(seeds)
print(f"treatment lower in {wins} of {len(seeds)} seeds -> {'established' if wins == len(seeds) else 'not established'}")
if len(sys.argv) > 2:
    Path(sys.argv[2]).write_text(json.dumps(out, indent=2, ensure_ascii=False), encoding="utf-8")
