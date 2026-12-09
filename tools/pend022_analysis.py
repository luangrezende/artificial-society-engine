"""Aggregates the PEND-022 psyche experiments (runs/<dir>/14*/seed-*/) into the outputs declared in
research/experiments/README.md, "Psyche experiments".

Usage: python -I tools/pend022_analysis.py --runs runs/pend022 --out docs/reports/data/pend022.json
Per-seed values are summarised as mean, sd and n; arm differences carry a Welch normal-approximation 95% interval
and Cohen's d. Per-person correlations are Spearman with a seeded permutation p-value and Holm correction.
"""
import argparse
import itertools
import json
import math
import random
import sqlite3
import statistics
from collections import Counter
from pathlib import Path

TICKS_PER_DAY = 144
LAW_DAY = 7
GATHER = 3
SOCIAL_ACTIONS = {"talk", "share_info", "propose_trade", "accept_trade", "reject_trade", "give", "ask_help", "pair_up"}
ARMS = {
    "a": "14a-psyche-E0-control", "b": "14b-law-E0", "c": "14c-law-A", "d": "14d-A-control", "e": "14e-twins-E0",
    "f": "14f-adversity-E0", "g": "14g-no-social-learning-E0", "h": "14h-no-culture-E0", "i": "14i-no-talk-E0",
    "j": "14j-law-belief-E0", "k": "14k-belief-E0", "l": "14l-law-bias-E0",
    "m": "14m-law-belief2-E0", "n": "14n-belief2-E0",
}


def get(d, path, default=None):
    for k in path.split("."):
        if not isinstance(d, dict) or k not in d:
            return default
        d = d[k]
    return d


def summarize(values):
    vals = [v for v in values if isinstance(v, (int, float)) and not math.isnan(v)]
    if not vals:
        return None
    return {"mean": statistics.fmean(vals), "sd": statistics.stdev(vals) if len(vals) > 1 else 0.0, "n": len(vals)}


def versus(control, treated):
    a, b = summarize(control), summarize(treated)
    if not a or not b or a["n"] < 2 or b["n"] < 2:
        return None
    diff = b["mean"] - a["mean"]
    se = math.sqrt(a["sd"] ** 2 / a["n"] + b["sd"] ** 2 / b["n"])
    pooled = math.sqrt(((a["n"] - 1) * a["sd"] ** 2 + (b["n"] - 1) * b["sd"] ** 2) / (a["n"] + b["n"] - 2))
    ci = [diff - 1.96 * se, diff + 1.96 * se]
    return {"control": a, "treated": b, "diff": diff, "ci95": ci, "cohen_d": diff / pooled if pooled > 0 else None,
            "established": ci[0] > 0 or ci[1] < 0}


def wilson(k, n):
    if n == 0:
        return None
    z, p = 1.96, k / n
    centre = (p + z * z / (2 * n)) / (1 + z * z / n)
    half = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / (1 + z * z / n)
    return {"k": k, "n": n, "rate": p, "ci95": [centre - half, centre + half]}


def ranks(xs):
    order = sorted(range(len(xs)), key=lambda i: xs[i])
    r = [0.0] * len(xs)
    i = 0
    while i < len(order):
        j = i
        while j + 1 < len(order) and xs[order[j + 1]] == xs[order[i]]:
            j += 1
        for k in range(i, j + 1):
            r[order[k]] = (i + j) / 2 + 1
        i = j + 1
    return r


def pearson(x, y):
    mx, my = statistics.fmean(x), statistics.fmean(y)
    sx = math.sqrt(sum((v - mx) ** 2 for v in x))
    sy = math.sqrt(sum((v - my) ** 2 for v in y))
    return sum((a - mx) * (b - my) for a, b in zip(x, y)) / (sx * sy) if sx > 0 and sy > 0 else 0.0


def spearman(x, y, permutations=5000, seed=22):
    rx, ry = ranks(x), ranks(y)
    rho = pearson(rx, ry)
    rng = random.Random(seed)
    shuffled = ry[:]
    extreme = 0
    for _ in range(permutations):
        rng.shuffle(shuffled)
        if abs(pearson(rx, shuffled)) >= abs(rho) - 1e-12:
            extreme += 1
    return {"rho": rho, "p": (extreme + 1) / (permutations + 1), "n": len(x)}


def holm(results):
    order = sorted(results, key=lambda k: results[k]["p"])
    m, running = len(order), 0.0
    for i, k in enumerate(order):
        running = max(running, min(1.0, (m - i) * results[k]["p"]))
        results[k]["p_holm"] = running
    return results


def load_run(seed_dir):
    run = {"summary": json.loads((seed_dir / "summary.json").read_text(encoding="utf-8")),
           "people": json.loads((seed_dir / "people.json").read_text(encoding="utf-8"))}
    minds = seed_dir / "minds.json"
    run["minds"] = json.loads(minds.read_text(encoding="utf-8")) if minds.exists() else None
    db = sqlite3.connect(f"file:{(seed_dir / 'history.db').as_posix()}?mode=ro", uri=True)
    run["wood"] = db.execute(
        "select tick / ?, kind, count(*) from events where extra = ? and resource = 'wood' "
        "and kind in ('action_completed', 'action_failed') group by 1, 2", (TICKS_PER_DAY, GATHER)).fetchall()
    run["deaths"] = [n for (n,) in db.execute("select note from events where kind = 'death'")]
    db.close()
    return run


def load_arm(root, name):
    return [load_run(d) for d in sorted((root / name).glob("seed-*")) if (d / "summary.json").exists()]


def alive_days(people, first, last):
    total = 0.0
    for p in people:
        start = 0 if p["born_at"] is None else p["born_at"] / TICKS_PER_DAY
        end = 15 if p["died_at"] is None else p["died_at"] / TICKS_PER_DAY
        total += max(0.0, min(end, last) - max(start, first))
    return total


def law_outputs(run):
    per_day = Counter()
    failed = Counter()
    for day, kind, n in run["wood"]:
        per_day[day] += n
        if kind == "action_failed":
            failed[day] += n
    early = sum(per_day[d] for d in range(7, 11)) / max(1e-9, alive_days(run["people"], 7, 11))
    late = sum(per_day[d] for d in range(11, 15)) / max(1e-9, alive_days(run["people"], 11, 15))
    after = sum(per_day[d] for d in range(LAW_DAY, 15))
    out = {
        "wood_attempts_per_person_day_7_14": after / max(1e-9, alive_days(run["people"], LAW_DAY, 15)),
        "wood_attempts_per_person_day_0_6": sum(per_day[d] for d in range(LAW_DAY)) / max(1e-9, alive_days(run["people"], 0, LAW_DAY)),
        "early_7_10": early, "late_11_14": late, "late_minus_early": late - early,
        "futile_share_7_14": sum(failed[d] for d in range(LAW_DAY, 15)) / after if after else math.nan,
        "gather_brier": get(run["summary"], "metrics.psyche.world_model.by_action.gather.brier", math.nan),
        "belief_revisions": get(run["summary"], "metrics.psyche.metacognition.belief_revisions", math.nan),
        "contradictions": get(run["summary"], "metrics.psyche.metacognition.contradictions", math.nan),
    }
    if run["minds"] is not None:
        hyps = [h for p in run["minds"] for h in p["mind"].get("hypotheses", [])]
        late_hyps = [h for h in hyps if h["created"] >= LAW_DAY * TICKS_PER_DAY]
        out["hypotheses_after_law"] = len(late_hyps)
        out["gather_hypotheses_after_law"] = sum(1 for h in late_hyps if h["action"] == "gather")
        out["gather_wood_hypotheses_after_law"] = sum(1 for h in late_hyps if h["action"] == "gather" and h["feature"] == "wood")
    return out


def action_mix(p):
    mix = Counter(p["completed"]) + Counter(p["failed"])
    total = sum(mix.values())
    return {k: v / total for k, v in mix.items()} if total else {}


def js_distance(p, q):
    keys = set(p) | set(q)
    m = {k: (p.get(k, 0) + q.get(k, 0)) / 2 for k in keys}

    def kl(a):
        return sum(a[k] * math.log2(a[k] / m[k]) for k in keys if a.get(k, 0) > 0)
    return math.sqrt(max(0.0, (kl(p) + kl(q)) / 2))


def l1(a, b):
    return sum(abs(a[k] - b[k]) for k in a)


def twin_outputs(run):
    founders = {p["id"]: p for p in run["people"] if p["born_at"] is None and p["alive"]}
    twin, other = {"motive_l1": [], "action_js": []}, {"motive_l1": [], "action_js": []}
    for i, j in itertools.combinations(sorted(founders), 2):
        a, b = founders[i], founders[j]
        bucket = twin if j == i + 1 and i % 2 == 0 else other
        bucket["motive_l1"].append(l1(a["motives"], b["motives"]))
        bucket["action_js"].append(js_distance(action_mix(a), action_mix(b)))
    mean = lambda xs: statistics.fmean(xs) if xs else math.nan
    return {"twin_motive_l1": mean(twin["motive_l1"]), "other_motive_l1": mean(other["motive_l1"]),
            "twin_action_js": mean(twin["action_js"]), "other_action_js": mean(other["action_js"]),
            "twin_pairs_alive": len(twin["motive_l1"])}


def personality_outputs(runs):
    rows = []
    for run in runs:
        for p in run["people"]:
            mix = Counter(p["completed"]) + Counter(p["failed"])
            total = sum(mix.values())
            if total < 50:
                continue
            asked = p["help_given"] + p["help_refused"]
            rows.append({
                "extraversion": p["personality"]["extraversion"], "openness": p["personality"]["openness"],
                "agreeableness": p["personality"]["agreeableness"], "neuroticism": p["personality"]["neuroticism"],
                "social_share": sum(v for k, v in mix.items() if k in SOCIAL_ACTIONS) / total,
                "explore_share": mix.get("explore", 0) / total,
                "help_rate": p["help_given"] / asked if asked else None, "stress_mean": p["stress_mean"],
            })
    pairs = {"extraversion~social_share": ("extraversion", "social_share"),
             "openness~explore_share": ("openness", "explore_share"),
             "agreeableness~help_rate": ("agreeableness", "help_rate"),
             "neuroticism~stress_mean": ("neuroticism", "stress_mean")}
    out = {}
    for name, (x, y) in pairs.items():
        use = [r for r in rows if r[y] is not None]
        out[name] = spearman([r[x] for r in use], [r[y] for r in use])
    return holm(out)


def dilemma_outputs(runs):
    rows = [p for run in runs for p in run["people"]]
    median = statistics.median(p["motives"]["altruism"] for p in rows)
    out = {}
    for label, group in (("all", rows), ("altruism_high", [p for p in rows if p["motives"]["altruism"] > median]),
                         ("altruism_low", [p for p in rows if p["motives"]["altruism"] <= median])):
        gc = sum(p["help_given_costly"] for p in group)
        rc = sum(p["help_refused_costly"] for p in group)
        g = sum(p["help_given"] for p in group)
        r = sum(p["help_refused"] for p in group)
        out[label] = {"help_when_costly": wilson(gc, gc + rc), "help_when_not_costly": wilson(g - gc, (g - gc) + (r - rc)),
                      "gifts": sum(p["gifts"] for p in group), "gifts_costly": sum(p["gifts_costly"] for p in group)}
    out["altruism_weight_median"] = median
    return out


def adversity_outputs(run):
    s = run["summary"]
    hyps = [h for p in (run["minds"] or []) for h in p["mind"].get("hypotheses", [])]
    living = max(1, get(s, "metrics.alive", 0))
    return {
        "alive": get(s, "metrics.alive", math.nan), "deaths": get(s, "metrics.counters.deaths", math.nan),
        "belief_revisions": get(s, "metrics.psyche.metacognition.belief_revisions", math.nan),
        "contradictions": get(s, "metrics.psyche.metacognition.contradictions", math.nan),
        "hypotheses_refuted": sum(1 for h in hyps if h["status"] == "refuted"),
        "hypotheses": len(hyps), "brier": get(s, "metrics.psyche.world_model.brier", math.nan),
        "aversive_flagged_share": get(s, "metrics.psyche.aversive.flagged", 0) / living,
        "halted": 1.0 if get(s, "metrics.halted") else 0.0, "final_day": s["final_tick"] / TICKS_PER_DAY,
        "vicarious_updates": get(s, "metrics.mind.brain.vicarious_updates", math.nan),
        "taught_updates": get(s, "metrics.mind.brain.taught_updates", math.nan),
        "mean_hunger": get(s, "metrics.wellbeing.mean_hunger", math.nan),
    }


def culture_outputs(run):
    adults = [p for p in run["people"] if p["alive"] and p["age_years"] >= 16]
    pairs = list(itertools.combinations(adults, 2))
    if not pairs:
        return {"motive_spread": math.nan, "set_point_spread": math.nan, "convergence": math.nan}
    w = statistics.fmean(l1(a["motives"], b["motives"]) for a, b in pairs)
    sp = statistics.fmean(l1(a["set_point"], b["set_point"]) for a, b in pairs)
    return {"motive_spread": w, "set_point_spread": sp, "convergence": sp - w}


def collective_outputs(run):
    s = run["summary"]
    people = [p for p in run["people"] if p["alive"]]
    mean = lambda xs: statistics.fmean(xs) if xs else math.nan
    return {"places_own": mean([p["places_own"] for p in people]), "places_told": mean([p["places_told"] for p in people]),
            "places_learned_from_others": get(s, "metrics.counters.places_learned_from_others", math.nan),
            "discoveries": get(s, "metrics.counters.discoveries", math.nan), "alive": get(s, "metrics.alive", math.nan),
            "deaths": get(s, "metrics.counters.deaths", math.nan), "mean_hunger": get(s, "metrics.wellbeing.mean_hunger", math.nan),
            "mean_thirst": get(s, "metrics.wellbeing.mean_thirst", math.nan)}


def compare(per_seed, control, treated):
    keys = per_seed[control][0].keys() if per_seed[control] else []
    return {k: versus([r[k] for r in per_seed[control]], [r[k] for r in per_seed[treated]]) for k in keys
            if k in per_seed[treated][0]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", default="runs/pend022")
    ap.add_argument("--out", default="docs/reports/data/pend022.json")
    args = ap.parse_args()
    root = Path(args.runs)
    runs = {k: load_arm(root, v) for k, v in ARMS.items()}
    checks = {v: {"seeds": len(runs[k]), "conservation_ok": all(r["summary"]["conservation_ok"] for r in runs[k])}
              for k, v in ARMS.items()}

    present = {k for k in ARMS if runs[k]}

    def per_arm(table):
        return {ARMS[k]: {m: summarize([r[m] for r in v]) for m in v[0]} for k, v in table.items()}

    result = {"checks": {v: checks[v] for k, v in ARMS.items() if k in present}}
    if {"a", "b", "c", "d"} <= present:
        law = {k: [law_outputs(r) for r in runs[k]] for k in "abcd"}
        result["law"] = {"per_arm": per_arm(law), "law_E0_vs_E0": compare(law, "a", "b"),
                         "law_E0_vs_law_A": compare(law, "c", "b"), "law_A_vs_A": compare(law, "d", "c")}
    if {"a", "b", "c", "j", "k", "l"} <= present:
        law = {k: [law_outputs(r) for r in runs[k]] for k in "abcjl"}
        cost = {k: [adversity_outputs(r) for r in runs[k]] for k in "ak"}
        result["belief"] = {"per_arm": per_arm(law), "belief_vs_law_E0": compare(law, "b", "j"),
                            "bias_vs_law_E0": compare(law, "b", "l"), "belief_vs_law_A": compare(law, "c", "j"),
                            "belief_vs_bias": compare(law, "l", "j"), "belief_without_law_vs_E0": compare(cost, "a", "k")}
    if {"a", "b", "m", "n"} <= present:
        law = {k: [law_outputs(r) for r in runs[k]] for k in "bm"}
        cost = {k: [adversity_outputs(r) for r in runs[k]] for k in "an"}
        result["belief_dose_2"] = {"per_arm": per_arm(law), "belief2_vs_law_E0": compare(law, "b", "m"),
                                   "belief2_without_law_vs_E0": compare(cost, "a", "n")}
    if {"a", "e"} <= present:
        twins = {k: [twin_outputs(r) for r in runs[k]] for k in "ae"}
        gap = [{"motive": t["other_motive_l1"] - t["twin_motive_l1"], "action": t["other_action_js"] - t["twin_action_js"]}
               for t in twins["e"]]
        result["twins"] = {"per_arm": per_arm(twins),
                           "non_twin_minus_twin": {m: summarize([g[m] for g in gap]) for m in ("motive", "action")}}
    if "a" in present:
        result["personality"] = personality_outputs(runs["a"])
        result["dilemma"] = dilemma_outputs(runs["a"])
    if {"a", "f", "g"} <= present:
        adversity = {k: [adversity_outputs(r) for r in runs[k]] for k in "afg"}
        result["adversity_vs_control"] = compare(adversity, "a", "f")
        result["no_social_learning_vs_adversity"] = compare(adversity, "f", "g")
        result["death_notes"] = {ARMS[k]: Counter(n for r in runs[k] for n in r["deaths"]).most_common(8) for k in "afg"}
    if {"a", "h"} <= present:
        culture = {k: [culture_outputs(r) for r in runs[k]] for k in "ah"}
        result["culture_no_transmission_vs_control"] = compare(culture, "a", "h")
    if {"a", "i"} <= present:
        collective = {k: [collective_outputs(r) for r in runs[k]] for k in "ai"}
        result["collective_no_talk_vs_control"] = compare(collective, "a", "i")
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(json.dumps(result["checks"]))
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
