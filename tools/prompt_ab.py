"""Paired A/B of two decision-prompt variants of the same config: validity, behaviour and out-of-world words.

usage: python -I tools/prompt_ab.py <control_variant_dir> <treatment_variant_dir> [out.json] [question]
Each dir holds seed-N/{summary.json,history.db}. Reads only.
"""
import collections
import json
import re
import sqlite3
import statistics as st
import sys
from pathlib import Path

# Same lists as contamination_terms in src/psyche/reflection.cpp.
PREFIXES = ["simula", "computer", "computador", "comput", "program", "software", "algorithm", "algoritm", "artific", "neural",
            "machine", "maquina", "máquina", "virtual", "pixel", "server", "servidor", "hardware", "developer", "desenvolvedor",
            "matrix", "robot", "robô", "android", "digital", "videogame", "chatbot", "llm", "gpu", "cpu", "npc", "json"]
EXACT = {"ai", "ia", "code", "codes", "código", "codigo", "game", "games", "jogo", "jogos", "player", "players", "engine",
         "engines", "agent", "agents", "prompt", "prompts", "tick", "ticks", "screen", "tela", "c++", "ollama", "gemma"}
SOCIAL = {"give", "ask_help", "propose_trade", "accept_trade", "reject_trade", "share_info", "talk", "teach", "join_group"}
TRANSFER = {"give", "ask_help", "propose_trade", "accept_trade"}


def contaminated(text):
    out = set()
    for t in re.findall(r"[\w+]+", text.lower()):
        if t in EXACT or any(t.startswith(p) for p in PREFIXES):
            out.add(t)
    return out


def seed_stats(d):
    s = json.loads((d / "summary.json").read_text(encoding="utf-8"))
    c = sqlite3.connect(f"file:{(d / 'history.db').as_posix()}?mode=ro", uri=True)
    rows = c.execute("select valid, why, decision, raw from decisions where source = 'llm'").fetchall()
    fb = c.execute("select count(*) from decisions where source = 'fallback'").fetchone()[0]
    died = "agent died before the decision arrived"
    counted = [r for r in rows if not (r[0] == 0 and r[1] == died)]
    actions = collections.Counter()
    terms = collections.Counter()
    reason_hits = raw_hits = 0
    for valid, why, dec, raw in counted:
        try:
            j = json.loads(dec)
        except Exception:
            j = {}
        actions[j.get("action", "?")] += 1
        r = contaminated(j.get("reason", ""))
        reason_hits += bool(r)
        rr = contaminated(raw or "")
        # "json" is the requested answer format, not a thought about the world
        rr.discard("json")
        raw_hits += bool(rr)
        terms.update(rr)
    n = len(counted)
    m = s["metrics"]["cognition"]
    return {
        "seed": int(d.name.split("-")[1]),
        "final_tick": s["final_tick"],
        "llm_decisions": n,
        "valid_rate_llm": sum(r[0] for r in counted) / n if n else None,
        "valid_rate_summary": m.get("valid_rate"),
        "fallback": fb,
        "parse_failures": m.get("parse_failures"),
        "alive": s["metrics"]["alive"],
        "social_share": sum(v for k, v in actions.items() if k in SOCIAL) / n if n else None,
        "transfer_share": sum(v for k, v in actions.items() if k in TRANSFER) / n if n else None,
        "reasons_with_out_of_world_terms": reason_hits,
        "answers_with_out_of_world_terms": raw_hits,
        "out_of_world_terms": dict(terms.most_common(10)),
        "actions": dict(actions.most_common()),
    }


def main():
    ctrl, treat = Path(sys.argv[1]), Path(sys.argv[2])
    seeds = sorted({p.name for p in ctrl.glob("seed-*") if (p / "summary.json").exists()}
                   & {p.name for p in treat.glob("seed-*") if (p / "summary.json").exists()})
    pairs = []
    for sd in seeds:
        pairs.append({"control": seed_stats(ctrl / sd), "treatment": seed_stats(treat / sd)})
    keys = ["valid_rate_llm", "social_share", "transfer_share", "fallback", "alive", "reasons_with_out_of_world_terms",
            "answers_with_out_of_world_terms", "llm_decisions"]
    summary = {}
    for k in keys:
        diffs = [p["treatment"][k] - p["control"][k] for p in pairs if p["treatment"][k] is not None and p["control"][k] is not None]
        summary[k] = {
            "control_mean": st.mean(p["control"][k] for p in pairs) if pairs else None,
            "treatment_mean": st.mean(p["treatment"][k] for p in pairs) if pairs else None,
            "diff_mean": st.mean(diffs) if diffs else None,
            "diff_sd": st.stdev(diffs) if len(diffs) > 1 else None,
            "n": len(diffs),
        }
    out = {"question": sys.argv[4] if len(sys.argv) > 4 else "",
           "control": str(ctrl), "treatment": str(treat), "paired_seeds": seeds, "summary": summary, "pairs": pairs}
    text = json.dumps(out, indent=1, ensure_ascii=False)
    if len(sys.argv) > 3:
        Path(sys.argv[3]).write_text(text, encoding="utf-8")
    print(json.dumps({"paired_seeds": seeds, "summary": summary}, indent=1))


if __name__ == "__main__":
    main()
