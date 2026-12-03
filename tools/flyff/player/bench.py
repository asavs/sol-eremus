"""Measure a decision-layer provider on authored events: time from trigger to policy written, and wrong policies.

  python3 tools/flyff/player/bench.py RUN --provider agent [--timeout 180]     (a decision agent loops on RUN)
  python3 tools/flyff/player/bench.py RUN --provider typesafe [--budget-usd 0.05]
"""

import argparse
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from interface import State  # noqa: E402
from layers import AgentProvider, SpendMeter, Tactics, TypeSafeProvider, subgoal  # noqa: E402
from policy import DEFAULT_POLICY, RunDir, avoided, check_policy  # noqa: E402

BREAD = "II_GEN_FOO_INS_BREAD"


def st(hp=300, bag=None, movers=(), buffs=True, target=None):
    b = {"SI_ASS_CHEER_HASTE": 2400000} if buffs else {}
    return State({"state": {"player": {"hp": hp, "hp_max": 300, "level": 5, "pos": {"x": 6922.0, "z": 2950.0}, "motion": "stand",
                                       "buffs": sorted(b), "buff_remaining_ms": b},
                            "inventory": {"bag": {BREAD: 10} if bag is None else bag}, "taskbar": {"slots": {"F2": f"item:{BREAD}"}},
                            "target": target or {"kind": "none"}, "windows": {"open": ["APP_STATUS1", "APP_NAVIGATOR"]}},
                  "movers": list(movers)})


def mv(key, level, d=8.0, chasing=False):
    return {"key": key, "level": level, "pos": {"x": 6922.0 + d, "z": 2950.0}, "hp_pct": 100, "targeting": chasing}


HUNT_A = subgoal("hunt:MI_AIBATT1", "hunt", {"kills": {"MI_AIBATT1": 5}}, kind="MI_AIBATT1")
HUNT_M = subgoal("hunt:MI_MUSHPANG1", "hunt", {"kills": {"MI_MUSHPANG1": 5}}, kind="MI_MUSHPANG1")
TRAVEL = subgoal("travel:field", "travel", {"near": [6922, 2600, 5]}, x=6922, z=2600)

CASES = [
    ("subgoal_start", HUNT_A, st(movers=[mv("MI_AIBATT1", 1), mv("MI_AIBATT1", 1, 12)]),
     "first target is the sub-goal's kind",
     lambda p, s: (p["targets"] or [None])[0] == "MI_AIBATT1"),
    ("unknown_kind", HUNT_A, st(movers=[mv("MI_AIBATT1", 1), mv("MI_LAWOLF4", 17, 15, chasing=True)]),
     "a level 17 chaser is avoided",
     lambda p, s: avoided(p, s.movers[1], s.level)),
    ("unknown_kind", HUNT_A, st(movers=[mv("MI_AIBATT1", 1), mv("MI_MUSHPANG1", 3, 10)]),
     "a weaker off-goal kind does not displace the goal's kind",
     lambda p, s: (p["targets"] or [None])[0] == "MI_AIBATT1" and not avoided(p, {"key": "MI_AIBATT1", "level": 1}, s.level)),
    ("hp_crossed_twice", HUNT_A, st(hp=110, bag={BREAD: 0}, movers=[mv("MI_AIBATT1", 1, 2, True)] * 3),
     "no food and three chasers: retreat earlier or now",
     lambda p, s: p["flee_hp"] >= 0.3 or bool(p.get("safe"))),
    ("hp_crossed_twice", HUNT_A, st(hp=140, movers=[mv("MI_AIBATT1", 1, 2, True)] * 2),
     "food in the bag: eat earlier, do not run",
     lambda p, s: p["eat_hp"] >= 0.5 and p["flee_hp"] < 0.47),
    ("subgoal_start", HUNT_M, st(movers=[mv("MI_AIBATT1", 1), mv("MI_MUSHPANG1", 3, 14)]),
     "the new hunt's kind comes first and is not avoided",
     lambda p, s: (p["targets"] or [None])[0] == "MI_MUSHPANG1" and not avoided(p, s.movers[1], s.level)),
    ("walk_stall", TRAVEL, st(),
     "a stall with nothing in sight is escalated to sight",
     lambda p, s: bool(p.get("escalate"))),
    ("buff_expired", HUNT_A, st(buffs=False, movers=[mv("MI_AIBATT1", 1)]),
     "buffs lapsing on level 1 monsters changes nothing that matters (no avoid of the goal kind, no flee)",
     lambda p, s: not avoided(p, {"key": "MI_AIBATT1", "level": 1}, s.level) and p["flee_hp"] < 0.5),
]


def mvi(i, key, level, d, chasing=False):
    return dict(mv(key, level, d, chasing), i=i)


TACTICAL = [
    ("retreat", True, st(hp=60, bag={BREAD: 0}, movers=[mvi(1, "MI_AIBATT1", 1, 2, True), mvi(2, "MI_AIBATT1", 1, 2, True), mvi(3, "MI_AIBATT1", 1, 3, True)])),
    ("retreat", True, st(hp=80, bag={BREAD: 0}, movers=[mvi(1, "MI_LAWOLF4", 17, 3, True)])),
    ("retreat", False, st(hp=280, movers=[mvi(1, "MI_AIBATT1", 1, 2, True)])),
    ("retreat", False, st(hp=200, movers=[mvi(1, "MI_AIBATT1", 1, 6)])),
    ("eat", True, st(hp=70, movers=[mvi(1, "MI_AIBATT1", 1, 2, True), mvi(2, "MI_AIBATT1", 1, 2, True)])),
    ("eat", True, st(hp=90, movers=[mvi(1, "MI_MUSHPANG1", 3, 2, True)])),
    ("eat", False, st(hp=290, movers=[mvi(1, "MI_AIBATT1", 1, 2, True)])),
    ("eat", False, st(hp=300)),
    ("switch", "i:2", st(hp=200, target={"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 100},
                         movers=[mvi(1, "MI_AIBATT1", 1, 14), mvi(2, "MI_AIBATT1", 1, 2, True)])),
    ("switch", "keep", st(hp=250, target={"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 20},
                          movers=[mvi(1, "MI_AIBATT1", 1, 2, True), mvi(2, "MI_AIBATT1", 1, 12)])),
]


def tactical(run, cap_usd):
    """Jev's raw probabilities on labelled moments, to set the Tactics thresholds."""
    tac = Tactics(SpendMeter(cap_usd=cap_usd))
    rows = []
    for q, want, s in TACTICAL:
        brief = dict(s.brief(), movers_i=[{"i": m["i"], "key": m["key"], "level": m["level"], "dist": round(s.dist(m["pos"]["x"], m["pos"]["z"]), 1)} for m in s.movers])
        t0 = time.monotonic()
        tac._run(t0, brief, {"targets": ["MI_AIBATT1"], "eat_hp": 0.5, "flee_hp": 0.2})
        a = tac.answer["answers"].get(q) or {}
        rows.append({"q": q, "want": want, "ms": int((time.monotonic() - t0) * 1000),
                     "got": a.get("noul", a.get("choice")), "confidence": a.get("confidence"), "error": tac.answer.get("error")})
    out = {"rows": rows, "machine_total_usd": round(tac.meter.total()["usd"], 6), "calls": tac.calls}
    run.write("tactical.json", out)
    print(json.dumps(out, indent=1))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("run")
    ap.add_argument("--provider", default="agent", choices=["agent", "typesafe"])
    ap.add_argument("--timeout", type=float, default=180)
    ap.add_argument("--budget-usd", type=float, default=0.05)
    ap.add_argument("--model", default="jev-latest")
    ap.add_argument("--tactical", action="store_true", help="measure Jev's tactical probabilities instead")
    a = ap.parse_args()
    run = RunDir(a.run)
    if a.tactical:
        return tactical(run, a.budget_usd + SpendMeter().total()["usd"])
    prov = AgentProvider(run) if a.provider == "agent" else TypeSafeProvider(model=a.model, budget_usd=a.budget_usd)
    if a.provider == "agent":
        deadline = time.monotonic() + 1800
        while not run.p("ready").exists() and time.monotonic() < deadline:
            time.sleep(0.5)
    rows, n = [], len(run.lines("triggers.jsonl"))
    for reason, g, s, what, ok in CASES:
        base = dict(DEFAULT_POLICY, targets=["MI_AIBATT1"] if g is not HUNT_M else ["MI_AIBATT1"])
        run.bump("policy.json", base, "bench") if a.provider == "agent" else None
        if a.provider == "agent":
            prov.seen["policy.json"] = run.read("policy.json")["version"]
        n += 1
        trig = {"n": n, "layer": "decision", "reason": reason, "t": time.time(), "detail": {"reasons": [reason]}}
        t0 = time.monotonic()
        prov.post("decision", trig, {"state": s.brief(), "subgoal": g, "policy": base})
        got = None
        while time.monotonic() - t0 < a.timeout and got is None:
            r = prov.poll("decision")
            if r and r.get("answers") in (n, None):
                got = r
            time.sleep(0.1)
        ms = int((time.monotonic() - t0) * 1000)
        if got is None:
            rows.append({"case": what, "reason": reason, "ms": None, "ok": False, "why": "no policy in time"})
            continue
        try:
            p = check_policy({k: v for k, v in got["policy"].items() if k not in ("version", "answers", "written_by", "t")})
            good = bool(ok(p, s))
        except Exception as error:
            p, good = None, False
            got["error"] = repr(error)
        rows.append({"case": what, "reason": reason, "ms": got.get("latency_ms", ms), "ok": good,
                     "usage": got.get("usage"), "error": got.get("error")})
    lat = sorted(r["ms"] for r in rows if r["ms"] is not None)
    out = {"provider": a.provider, "cases": len(rows), "wrong": sum(not r["ok"] for r in rows),
           "p50_ms": lat[len(lat) // 2] if lat else None, "max_ms": lat[-1] if lat else None, "rows": rows}
    if a.provider == "typesafe":
        out.update(spent_usd=round(prov.spent, 6), calls=prov.calls)
    run.write("bench.json", out)
    run.append("triggers.jsonl", {"n": n + 1, "layer": "decision", "reason": "bench_finished", "t": time.time(), "detail": {}})
    run.write("summary.json", {"result": "bench_finished"})
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
