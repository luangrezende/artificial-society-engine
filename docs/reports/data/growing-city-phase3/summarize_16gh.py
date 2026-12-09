import json
import sqlite3
import statistics
import sys
from pathlib import Path

DAY = 144
root = Path(sys.argv[1])
arms = {"commerce": "16g-commerce", "control": "16h-commerce-control"}
seeds = [1, 2, 3, 4, 5]
KINDS = ("bakery", "restaurant", "shop")


def history(run, sql, args=()):
    con = sqlite3.connect(f"file:{(run / 'history.db').as_posix()}?mode=ro", uri=True)
    try:
        return con.execute(sql, args).fetchall()
    finally:
        con.close()


def per_run(arm, seed):
    run = root / "runs" / arms[arm] / f"seed-{seed}"
    s = json.loads((run / "summary.json").read_text(encoding="utf-8"))
    m = s["metrics"]
    mo = m["modern"]
    c = mo["commerce"]
    macro = [d for d in mo["macro"] if 10 <= d["day"] <= 59]
    r = {
        "gini_mean_10_59": statistics.mean(d["gini"] for d in macro),
        "gini_days": len(macro),
        "top10_share_end": c["top10_share"],
        "money_total_day59": mo["macro"][-1]["money_total"],
        "median_money_day59": mo["macro"][-1]["median_money"],
        "imports": mo["counters"]["imports"],
        "alive": m["alive"],
        "births": m["counters"]["births"],
        "deaths": m["counters"]["deaths"],
        "departures": mo["departures"],
        "conservation_ok": s["conservation_ok"],
        "money_ok": mo["money_ok"],
        "goods_ok": c["goods_ok"],
        "state_hash": s["state_hash"],
        "tick_ms_mean": m["perf"]["tick_ms_mean"],
        "lot_extensions_owed_end": mo["housing"]["lot_extensions_owed"],
        "lot_refusals_recent_end": mo["housing"]["lot_refusals_recent"],
        "street_extended_events": history(run, "select count(*) from events where kind='action_completed' and note like '%extended the street%'")[0][0],
        "home_lot_refusals": history(run, "select count(*) from events where kind in ('action_failed','decision_invalid') and note like 'no free lot beside a street within reach%'")[0][0],
    }
    if arm != "commerce":
        return r
    people = json.loads((run / "people.json").read_text(encoding="utf-8"))
    traits = {p["id"]: p["personality"] for p in people}
    opened = history(run, "select tick, a, note from events where kind='establishment_opened' and note in ('bakery','restaurant','shop') order by tick")
    closed = [b for b in c["businesses"] if b["closed_day"] >= 0]
    kinds = {}
    for k in KINDS:
        days = [b["days_open"] for b in closed if b["kind"] == k]
        first = [t // DAY for t, _, n in opened if n == k]
        kinds[k] = {
            "opened": c["kinds"][k]["opened"],
            "closed": c["kinds"][k]["closed"],
            "open_at_end": c["kinds"][k]["open"],
            "first_opening_day": min(first) if first else None,
            "days_open_of_closed": days,
            "sales_units": sum(b["sold"] for b in c["businesses"] if b["kind"] == k),
        }
    opener_ids = [a for _, a, _ in opened if a in traits]
    mean = lambda xs: statistics.mean(xs) if xs else None
    over = [
        {"kind": b["kind"], "good": g, "stock": st, "target": b["target"][g]}
        for b in c["businesses"]
        if b["closed_day"] < 0
        for g, st in b["stock"].items()
        if st > b["target"][g]
    ]
    open_restaurants = [b for b in c["businesses"] if b["kind"] == "restaurant" and b["closed_day"] < 0]
    meals = history(run, "select tick/144, count(*) from events where kind='action_completed' and note like 'ate a meal at the restaurant%' group by tick/144")
    r.update(
        {
            "kinds": kinds,
            "openers": {
                "n": len(opener_ids),
                "ambition_mean": mean([traits[a]["ambition"] / 100 for a in opener_ids]),
                "extraversion_mean": mean([traits[a]["extraversion"] / 100 for a in opener_ids]),
            },
            "adults_end": {"n": c["adults"]["count"], "ambition_mean": c["adults"]["ambition_mean"], "extraversion_mean": c["adults"]["extraversion_mean"]},
            "closed_without_owner": sum(b["owner"] == -1 for b in closed),
            "closed_total": len(closed),
            "goods": c["goods"],
            "stock_above_target": over,
            "open_businesses_end": sum(b["closed_day"] < 0 for b in c["businesses"]),
            "open_restaurants_end": [{"sold": b["sold"], "days_open": b["days_open"], "served_yesterday": b["served_yesterday"], "workers": b["workers"], "cash": b["cash"]} for b in open_restaurants],
            "restaurants_that_sold_nothing": sum(b["sold"] == 0 for b in c["businesses"] if b["kind"] == "restaurant"),
            "meal_days_with_a_sale": len(meals),
            "meals_sold_per_day_mean": mean([n for _, n in meals]),
            "commerce_lot_refusals": history(run, "select count(*) from events where kind in ('action_failed','decision_invalid') and note like 'no free lot beside a street near the market%'")[0][0],
        }
    )
    return r


def ms(xs):
    xs = [x for x in xs if x is not None]
    return {"mean": statistics.mean(xs), "sd": statistics.stdev(xs) if len(xs) > 1 else 0.0, "n": len(xs)}


rows = {(a, sd): per_run(a, sd) for a in arms for sd in seeds}
signs = {}
for sd in seeds:
    g, h = rows[("commerce", sd)]["gini_mean_10_59"], rows[("control", sd)]["gini_mean_10_59"]
    signs[sd] = "higher" if g > h else "lower" if g < h else "equal"
higher = sum(v == "higher" for v in signs.values())
lower = sum(v == "lower" for v in signs.values())
verdict = "commerce concentrates money" if higher == len(seeds) else "commerce spreads money" if lower == len(seeds) else "not established"
fields = ("gini_mean_10_59", "top10_share_end", "money_total_day59", "median_money_day59", "imports", "alive", "births", "deaths", "departures", "tick_ms_mean", "street_extended_events", "home_lot_refusals", "lot_extensions_owed_end")
out = {
    "criterion": "gini_mean_10_59 higher in 16g than in 16h in each of 5 seeds: commerce concentrates money; lower in each: commerce spreads money; otherwise not established",
    "per_seed": {f"{a}-{sd}": r for (a, sd), r in rows.items()},
    "gini_sign_per_seed_16g_vs_16h": signs,
    "seeds_higher": higher,
    "seeds_lower": lower,
    "verdict": verdict,
    "mean_sd_n5": {a: {f: ms([rows[(a, sd)][f] for sd in seeds]) for f in fields} for a in arms},
    "all_conservation_ok": all(r["conservation_ok"] and r["money_ok"] and r["goods_ok"] for r in rows.values()),
}
c16 = [rows[("commerce", sd)] for sd in seeds]
out["commerce_arm"] = {
    "opened_per_kind": {k: ms([r["kinds"][k]["opened"] for r in c16]) for k in KINDS},
    "closed_per_kind": {k: ms([r["kinds"][k]["closed"] for r in c16]) for k in KINDS},
    "days_open_of_closed_pooled": {k: sorted(d for r in c16 for d in r["kinds"][k]["days_open_of_closed"]) for k in KINDS},
    "first_opening_day": {k: [r["kinds"][k]["first_opening_day"] for r in c16] for k in KINDS},
    "openers_ambition": ms([r["openers"]["ambition_mean"] for r in c16]),
    "adults_ambition": ms([r["adults_end"]["ambition_mean"] for r in c16]),
    "openers_extraversion": ms([r["openers"]["extraversion_mean"] for r in c16]),
    "adults_extraversion": ms([r["adults_end"]["extraversion_mean"] for r in c16]),
    "openers_n": [r["openers"]["n"] for r in c16],
    "commerce_lot_refusals": [r["commerce_lot_refusals"] for r in c16],
    "restaurants_that_sold_nothing": [r["restaurants_that_sold_nothing"] for r in c16],
    "closed_without_owner": [[r["closed_without_owner"], r["closed_total"]] for r in c16],
    "stock_above_target_count": [len(r["stock_above_target"]) for r in c16],
    "open_businesses_end": [r["open_businesses_end"] for r in c16],
}
print("seed | gini_mean_10_59 16g | 16h | 16g vs 16h")
for sd in seeds:
    print(f"{sd} | {rows[('commerce', sd)]['gini_mean_10_59']:.4f} | {rows[('control', sd)]['gini_mean_10_59']:.4f} | {signs[sd]}")
print("verdict:", verdict, f"(higher in {higher}, lower in {lower} of {len(seeds)})")
print(json.dumps(out["mean_sd_n5"], indent=1))
print(json.dumps(out["commerce_arm"], indent=1))
print("conservation/money/goods all ok:", out["all_conservation_ok"])
if len(sys.argv) > 2:
    Path(sys.argv[2]).write_text(json.dumps(out, indent=2), encoding="utf-8")
