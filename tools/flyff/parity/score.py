"""Score Kaigen parity traces against the original reference traces (trace-schema.md sections 4 and 5).

For every scenario this prints and writes one line: pass, or the first check that differs with both
sides' values, then the totals per phase. Expected values in scenarios.json are predictions; where a
reference trace holds the field, the reference wins.

Usage: python3 tools/flyff/parity/score.py SCENARIOS_JSON REFERENCE_DIR KAIGEN_DIR [--out score.md]
"""

import argparse
import json
import math
import re
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
from common import MISSING  # noqa: E402

# The user's grouping: character creation opens the Info Pang phase, and the three town errands
# scenarios.json files under quests carry TOWN ids and belong with the town.
PHASES = (("Info Pang", lambda s: s["phase"] in ("setup", "info_pang")),
          ("Town", lambda s: s["phase"] == "town" or "-TOWN-" in s["id"]),
          ("Quests", lambda s: s["phase"] == "quests" and "-TOWN-" not in s["id"]),
          ("Build", lambda s: s["phase"] in ("build", "levelling") or "-SKILL-" in s["id"]))


class Side:
    def __init__(self, records):
        self.header = next((r for r in records if r["rec"] == "header"), {})
        self.states = [r for r in records if r["rec"] == "state"]
        self.events = [r for r in records if r["rec"] == "event"]
        self.records = records

    def end(self):
        return self.states[-1] if self.states else None

    def start(self):
        return self.states[0] if self.states else None

    def at(self, tag):
        """The last state record before the screenshot with this tag."""
        last = None
        for r in self.records:
            if r["rec"] == "state":
                last = r
            elif r["rec"] == "event" and r["event"] == "screenshot" and r["args"].get("tag") == tag:
                return last
        return None

    def value(self, field, tag=None):
        """The field at the screenshot tag (or the end), falling back to the last non-null value before it:
        dialog and bank fields read null once their window closes, and the schema scores them as last shown."""
        point = self.at(tag) if tag else self.end()
        if point is None:
            return MISSING
        value = common.get(point, field)
        if value is not None:
            return value
        for s in reversed(self.states[:self.states.index(point)]):
            earlier = common.get(s, field)
            if earlier is not None and earlier is not MISSING:
                return earlier
        return value

    def ever(self, field, item):
        return any(item in (common.get(s, field) or []) for s in self.states
                   if isinstance(common.get(s, field), list))

    def uncaptured(self, path):
        return common.covered(path, self.header.get("uncaptured", []))


def canon(v):
    return "absent" if v is MISSING else json.dumps(v, sort_keys=True)


def show(v):
    return "absent" if v is MISSING else common._short(v)


def present(side, name):
    seen = False
    for s in side.states:
        nearby = common.get(s, "npc.nearby")
        if nearby is MISSING:
            return MISSING
        seen = seen or name in (nearby or [])
    return seen if side.states else MISSING


def agree(rule, k, o):
    """Whether two values agree under a section 4 rule (end-state comparisons)."""
    if rule in ("list.exact",):
        return isinstance(k, list) and isinstance(o, list) and k == o
    if rule in ("set.exact", "windows.set"):
        return isinstance(k, list) and isinstance(o, list) and set(map(canon, k)) == set(map(canon, o))
    if rule == "inventory.multiset":
        clean = lambda d: {a: b for a, b in (d or {}).items() if b}
        return isinstance(k, dict) and isinstance(o, dict) and clean(k) == clean(o)
    if rule == "equipment.exact":
        return isinstance(k, dict) and isinstance(o, dict) and \
            {a: b for a, b in k.items() if b} == {a: b for a, b in o.items() if b}
    return canon(k) == canon(o)


def check(c, scenario, k, o):
    """('pass' | 'fail' | 'unscored', detail) for one expected check."""
    field, op, rule = c.get("field"), c.get("op"), c.get("match")
    if field == "events":
        return events_check(c, k, o)
    for side, name in ((o, "original"), (k, "kaigen")):
        if side.uncaptured(field):
            return "unscored", f"{field} not captured on {name}"
    if field.startswith("npc.present["):
        name = field[len("npc.present["):-1]
        kv, ov = present(k, name), present(o, name)
        if ov is MISSING:
            ov = c.get("value")
        return ("pass" if kv == ov else "fail"), f"{field} kaigen {show(kv)}, original {show(ov)}"
    tag = c.get("at")
    ks = k.at(tag) if tag else k.end()
    os_ = o.at(tag) if tag else o.end()
    kv, ov = k.value(field, tag), o.value(field, tag)
    if re.fullmatch(r"quests\[[^\]]+\]\.state", field):
        # trace-schema 3.4: a quest in neither list reads as "absent"
        kv, ov = ("absent" if v is MISSING else v for v in (kv, ov))
    if kv is MISSING and ov is MISSING:
        return "unscored", f"{field} in neither trace"
    if op in ("contains", "not_contains") and tag and (ks is None or os_ is None):
        # a side that took no screenshot with this tag is judged on whether the window opened at all
        for item in c["value"]:
            ki = item in kv if ks is not None and isinstance(kv, list) else k.ever(field, item)
            oi = item in ov if os_ is not None and isinstance(ov, list) else o.ever(field, item)
            if ki != oi:
                return "fail", f"{field} {item} at {tag} kaigen {'open' if ki else 'absent'}, original {'open' if oi else 'absent'}"
        return "pass", ""
    if op in ("unchanged", "delta_eq"):
        k0, o0 = common.get(k.start(), field), common.get(o.start(), field)
        if op == "unchanged":
            same_k, same_o = canon(k0) == canon(kv), canon(o0) == canon(ov)
            return ("pass" if same_k == same_o else "fail"), \
                f"{field} kaigen {'unchanged' if same_k else 'changed'}, original {'unchanged' if same_o else 'changed'}"
        num = lambda v: 0 if v is MISSING or v is None else v
        if not all(isinstance(num(v), (int, float)) for v in (k0, kv, o0, ov)):
            return "fail", f"{field} kaigen {show(kv)}, original {show(ov)}"
        dk, do = num(kv) - num(k0), num(ov) - num(o0)
        return ("pass" if dk == do else "fail"), f"{field} change kaigen {dk}, original {do}"
    if ov is MISSING and not (isinstance(c.get("value"), str) and c["value"].startswith("original")):
        ov = c.get("value")
    if ov is None:
        return "unscored", f"{field} null on original"
    if kv is None:
        return "unscored", f"{field} null on kaigen"
    detail = f"{field} kaigen {show(kv)}, original {show(ov)}"
    if op in ("contains", "not_contains"):
        if not isinstance(kv, list) or not isinstance(ov, list):
            return "fail", detail
        for item in c["value"]:
            if (item in kv) != (item in ov):
                return "fail", f"{field} {item} kaigen {'open' if item in kv else 'absent'}, original {'open' if item in ov else 'absent'}"
        return "pass", detail
    if rule == "pos.spawn" or op == "within":
        if not isinstance(kv, dict) or not isinstance(ov, dict):
            return "fail", detail
        point = c.get("value") if isinstance(c.get("value"), dict) else None
        d = math.hypot(kv["x"] - ov["x"], kv["z"] - ov["z"])
        ok = d <= 2.0 and abs(kv["y"] - ov["y"]) <= 1.5
        if point and "r_m" in point:
            ok = ok and math.hypot(kv["x"] - point["x"], kv["z"] - point["z"]) <= point["r_m"]
        return ("pass" if ok else "fail"), f"{field} {d:.2f} m apart"
    if rule == "pos.blocked":
        if not isinstance(kv, dict) or not isinstance(ov, dict):
            return "fail", detail
        d = math.hypot(kv["x"] - ov["x"], kv["z"] - ov["z"])
        stops = [any(e["event"] == "collision_stop" for e in s.events) for s in (k, o)]
        ok = d <= 0.75 and abs(kv["y"] - ov["y"]) <= 1.0 and all(stops)
        return ("pass" if ok else "fail"), f"{field} {d:.2f} m apart, collision_stop kaigen {stops[0]}, original {stops[1]}"
    if rule == "vital.exact":
        kmax, omax = common.get(ks, field + "_max"), common.get(os_, field + "_max")
        return ("pass" if kv == ov and kmax == omax else "fail"), f"{field} kaigen {kv}/{show(kmax)}, original {ov}/{show(omax)}"
    if op == "in":
        return ("pass" if kv in c["value"] else "fail"), detail
    if op == "each_within":
        bounds = c["value"]
        inside = lambda v: isinstance(v, dict) and set(v) == set(bounds) and \
            all(isinstance(v[s], (int, float)) and lo <= v[s] <= hi for s, (lo, hi) in bounds.items())
        return ("pass" if inside(kv) and inside(ov) else "fail"), detail
    if isinstance(c.get("value"), str) and "|" in c["value"] and rule == "exact" and not isinstance(ov, (dict, list)):
        return ("pass" if kv == ov else "fail"), detail
    return ("pass" if agree(rule or "exact", kv, ov) else "fail"), detail


def events_check(c, k, o):
    """events.ordered: listed events in order on both sides, each on Kaigen within max(500 ms, 25%) of the original."""
    def find(side):
        times, at = [], 0
        for want in c["value"]:
            name, *words = want.split()
            for i in range(at, len(side.events)):
                e = side.events[i]
                if e["event"] == name and all(w in canon(e.get("args")) for w in words):
                    times.append(e["t_ms"])
                    at = i + 1
                    break
            else:
                return times, want
        return times, None
    kt, kmiss = find(k)
    ot, omiss = find(o)
    if omiss:
        return "unscored", f"events {omiss} not recorded on original"
    if kmiss:
        return "fail", f"events {kmiss} absent on kaigen"
    late = [w for w, a, b in zip(c["value"], kt, ot) if abs(a - b) > max(500, 0.25 * b)]
    return ("fail", f"events {late[0]} off the original's time") if late else ("pass", "events in order")


def stale_step(scenario, o):
    """The first scenario step whose action the reference recorded differently, or None. A reference recorded
    against an earlier scenarios.json version played another input list, so its values are not comparable."""
    inputs = scenario["inputs"]
    for r in o.records:
        step = r.get("step", -1) if r["rec"] == "input" else -1
        if step < 0:
            continue
        if step >= len(inputs):
            return step
        same = {"click_if_present": "click"}
        allowed = {same.get(a, a) for a in [inputs[step]["action"]] + [b["action"] for b in inputs[step].get("body", [])]}
        if same.get(r["action"], r["action"]) not in allowed:
            return step
    return None


def score(scenario, k, o):
    """(outcome, detail) per section 5."""
    if not k.states:
        return "not run", "no kaigen state records"
    stale = stale_step(scenario, o)
    if stale is not None:
        return "stale reference", f"the reference played an older input list (step {stale})"
    if k.header.get("server_config", {}).get("active_events") or o.header.get("server_config", {}).get("active_events"):
        return "unscored", "server_config"
    for cond in scenario.get("preconditions", []):
        for side, name in ((o, "original"), (k, "kaigen")):
            met, detail = common.precondition(side.start(), cond)
            if met is False:
                return "blocked", f"{name} {detail}"
    unscored = None
    for c in scenario.get("expected", []):
        if c.get("scored", True) is False:
            continue
        outcome, detail = check(c, scenario, k, o)
        if outcome == "fail":
            return "fail", detail
        if outcome == "unscored" and unscored is None:
            unscored = detail
    if any(e["event"] == "harness_error" for e in k.events):
        return "fail", "harness error while playing"
    return ("unscored", unscored) if unscored else ("pass", "")


def newest(directory, sid, side):
    found = sorted(directory.glob(f"{sid}.{side}*.trace.jsonl"), key=lambda p: p.stat().st_mtime)
    return found[-1] if found else None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("scenarios", type=Path)
    ap.add_argument("reference", type=Path)
    ap.add_argument("kaigen", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--build", default="")
    ap.add_argument("--traced-only", action="store_true", help="score only scenarios with a Kaigen trace (a subset run)")
    args = ap.parse_args()
    doc = json.loads(args.scenarios.read_text())
    lines, totals = [], []
    for title, member in PHASES:
        rows = [s for s in doc["scenarios"] if member(s) and newest(args.reference, s["id"], "original")
                and not (args.traced_only and not newest(args.kaigen, s["id"], "kaigen"))]
        rows.sort(key=lambda s: s["order"])
        counts = Counter()
        lines += [f"## {title}", ""]
        for s in rows:
            o = Side(common.read_trace(newest(args.reference, s["id"], "original")))
            kp = newest(args.kaigen, s["id"], "kaigen")
            outcome, detail = score(s, Side(common.read_trace(kp)) if kp else Side([]), o)
            counts[outcome] += 1
            deps = s.get("server_data_dependencies") or []
            tail = (f": {detail}" if detail else "") + (f" [{', '.join(deps)}]" if deps and outcome != "pass" else "")
            lines.append(f"- {s['id']} {outcome}{tail}")
        summary = ", ".join(f"{n} {name}" for name, n in sorted(counts.items()))
        lines += ["", f"{title}: {counts['pass']}/{len(rows)} pass ({summary})", ""]
        totals.append((title, counts["pass"], len(rows)))
    passed, total = sum(t[1] for t in totals), sum(t[2] for t in totals)
    head = ["# Kaigen parity score", "",
            f"Build {args.build}. scenarios.json sha256 {common.sha256_file(args.scenarios)[:16]}.",
            f"Total: {passed}/{total} pass (" + ", ".join(f"{t} {p}/{n}" for t, p, n in totals) + ").", ""]
    text = "\n".join(head + lines).rstrip() + "\n"
    print(text)
    if args.out:
        args.out.write_text(text)


if __name__ == "__main__":
    main()
