"""Aggregates Reality Inquiry runs (runs/<dir>/<arm>/seed-*/summary.json) into mean, sd and n per arm.

Usage: python -I tools/summarize_inquiry.py --runs runs/inquiry --out docs/reports/data/reality-inquiry.json
Differences against the control arm are reported with Cohen's d and a normal-approximation 95% interval;
with n = 10 per arm they are screening statistics, not established findings.
"""
import argparse
import json
import math
import statistics
from pathlib import Path


def get(d, path, default=None):
    for k in path.split("."):
        if not isinstance(d, dict) or k not in d:
            return default
        d = d[k]
    return d


METRICS = {
    "alive": "metrics.alive",
    "mean_happiness": "metrics.wellbeing.mean_happiness",
    "mean_hunger": "metrics.wellbeing.mean_hunger",
    "deaths": "metrics.counters.deaths",
    "brain_drift_l2": "metrics.mind.brain.mean_drift_l2",
    "predictions": "metrics.psyche.world_model.predictions",
    "brier": "metrics.psyche.world_model.brier",
    "brier_base_rate": "metrics.psyche.world_model.brier_base_rate",
    "model_divergence": "metrics.psyche.world_model.mean_pairwise_divergence",
    "ece": "metrics.psyche.metacognition.ece",
    "error_when_unknown": "metrics.psyche.metacognition.error_rate_when_unknown",
    "error_when_known": "metrics.psyche.metacognition.error_rate_when_known",
    "belief_revisions": "metrics.psyche.metacognition.belief_revisions",
    "strategy_reviews": "metrics.psyche.metacognition.strategy_reviews",
    "self_competence_error": "metrics.psyche.self_model.mean_abs_competence_error",
    "intrinsic_total": "metrics.psyche.curiosity.intrinsic_total",
    "interest_entropy_bits": "metrics.psyche.curiosity.interest_entropy_bits",
    "hypotheses_supported": "metrics.psyche.hypotheses.supported_n",
    "supported_log_loss_gain": "metrics.psyche.hypotheses.supported_mean_log_loss_gain_per_test",
    "tom_cooperation_accuracy": "metrics.psyche.theory_of_mind.cooperation_accuracy",
    "tom_action_accuracy": "metrics.psyche.theory_of_mind.action_accuracy",
    "attributed_false_beliefs": "metrics.psyche.theory_of_mind.attributed_false_beliefs",
    "imagination_came_true": "metrics.psyche.imagination.came_true_rate",
    "attention_schema_accuracy": "metrics.psyche.workspace.attention_schema_accuracy",
    "reflections_attempted": "metrics.psyche.reflection.attempted",
    "reflections_accepted": "metrics.psyche.reflection.accepted",
    "reflections_contaminated": "metrics.psyche.reflection.contaminated",
    "question_novelty": "metrics.psyche.reflection.mean_question_novelty",
    "hypothesis_novelty": "metrics.psyche.reflection.mean_hypothesis_novelty",
    "aversive_flagged": "metrics.psyche.aversive.flagged",
}


def summarize(values):
    vals = [v for v in values if isinstance(v, (int, float)) and v >= 0]
    if not vals:
        return None
    sd = statistics.stdev(vals) if len(vals) > 1 else 0.0
    return {"mean": statistics.fmean(vals), "sd": sd, "n": len(vals)}


def versus(a, b):
    if not a or not b or a["n"] < 2 or b["n"] < 2:
        return None
    pooled = math.sqrt(((a["n"] - 1) * a["sd"] ** 2 + (b["n"] - 1) * b["sd"] ** 2) / (a["n"] + b["n"] - 2))
    diff = b["mean"] - a["mean"]
    se = math.sqrt(a["sd"] ** 2 / a["n"] + b["sd"] ** 2 / b["n"])
    return {"diff": diff, "ci95": [diff - 1.96 * se, diff + 1.96 * se], "cohen_d": diff / pooled if pooled > 0 else None}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", default="runs/inquiry")
    ap.add_argument("--out", default="docs/reports/data/reality-inquiry.json")
    ap.add_argument("--control", default="12a-inquiry-A-control")
    args = ap.parse_args()

    arms = {}
    for summary in sorted(Path(args.runs).glob("*/seed-*/summary.json")):
        arm = summary.parent.parent.name
        d = json.loads(summary.read_text(encoding="utf-8"))
        arms.setdefault(arm, []).append(d)

    report = {"runs_dir": args.runs, "control": args.control, "arms": {}}
    for arm, runs in arms.items():
        row = {"seeds": sorted(get(r, "config.seed") for r in runs), "conservation_ok": all(r.get("conservation_ok") for r in runs),
               "halted": [get(r, "metrics.halted") for r in runs if get(r, "metrics.halted")], "metrics": {}}
        for name, path in METRICS.items():
            s = summarize([get(r, path) for r in runs])
            if s:
                row["metrics"][name] = s
        topics, categories, inquiry = {}, {}, []
        for r in runs:
            for k, v in (get(r, "metrics.psyche.questions.by_topic") or {}).items():
                topics[k] = topics.get(k, 0) + v
            for k, v in (get(r, "metrics.psyche.questions.language_categories") or {}).items():
                categories[k] = categories.get(k, 0) + v
            for e in get(r, "metrics.psyche.reality_inquiry") or []:
                inquiry.append({"seed": get(r, "config.seed"), **e})
        row["question_topics_total"] = topics
        row["language_categories_total"] = categories
        row["reality_inquiry_events"] = inquiry
        report["arms"][arm] = row

    control = report["arms"].get(args.control)
    if control:
        for arm, row in report["arms"].items():
            if arm == args.control:
                continue
            row["vs_control"] = {k: versus(control["metrics"].get(k), row["metrics"].get(k)) for k in ("alive", "mean_happiness", "deaths", "brain_drift_l2", "question_novelty", "hypothesis_novelty", "reflections_accepted")}

    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")

    def fmt(m, k, digits=3):
        s = m.get(k)
        return "-" if not s else f"{s['mean']:.{digits}f} ± {s['sd']:.{digits}f} (n={s['n']})"

    print(f"{'arm':38} {'alive':>22} {'brier':>24} {'base-rate brier':>24} {'ece':>22}")
    for arm, row in report["arms"].items():
        m = row["metrics"]
        print(f"{arm:38} {fmt(m, 'alive', 1):>22} {fmt(m, 'brier'):>24} {fmt(m, 'brier_base_rate'):>24} {fmt(m, 'ece'):>22}")
    print(f"written {args.out}")


if __name__ == "__main__":
    main()
