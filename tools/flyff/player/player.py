"""The FlyFF player: a thin loop that runs the skill library every tick, steered by a brain agent through files.

  python3 tools/flyff/player/player.py run --side kaigen --port 8765 --run RUN [--scenarios S.json --scenario ID] [--grid G]
  python3 tools/flyff/player/player.py dry-run FEED.jsonl --run RUN [--plan plan.json]
  python3 tools/flyff/player/player.py watch RUN [--timeout 25]       block until the loop needs the brain; print it
  python3 tools/flyff/player/player.py plan RUN --set JSON             sub-goals and obligations (replaces the queue)
  python3 tools/flyff/player/player.py policy RUN --set JSON           change policy fields
  python3 tools/flyff/player/player.py resume RUN                      clear the current need and carry on
  python3 tools/flyff/player/player.py hands RUN take|give [--save NAME]   take input from the loop; give it back
  python3 tools/flyff/player/player.py act RUN --lease N CMD ARGS...   one input while holding the hands (recorded)
  python3 tools/flyff/player/player.py done RUN completed|gave_up      end the run
  python3 tools/flyff/player/player.py status RUN
"""

import argparse
import importlib
import json
import os
import sys
import time
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import skills  # noqa: E402
from goals import KNOWN_WINDOWS, Queue, holds  # noqa: E402
from interface import INPUTS, CliSide, FeedSide, HttpSide, KaigenSide, State  # noqa: E402
from policy import DEFAULT_POLICY, RunDir, check_policy  # noqa: E402
from skills import fight, survive, travel, ui  # noqa: E402
from skills.grid import Grid  # noqa: E402
from skills.tactics import SpendMeter, Tactics  # noqa: E402

RELOAD_EVERY_S = 2.0
PROGRESS_EVERY_S = 60.0


def places_from(scenarios):
    """Named world spots: every NPC and spawn the scenario file places, plus "buff" and "food"."""
    out = {}
    for s in scenarios:
        npc = s.get("npc") or {}
        if npc.get("character") and npc.get("pos"):
            out[npc["character"]] = [npc["pos"][0], npc["pos"][-1]]
        q = s.get("quest") or {}
        for who, pos in ((q.get("begin_npc"), q.get("begin_npc_pos")), (q.get("end_npc"), q.get("end_npc_pos"))):
            if who and pos:
                out[who] = [pos[0], pos[-1]]
        sp = (s.get("spawn") or {}).get("largest_region")
        if sp and s["spawn"].get("mover"):
            out[f"spawn:{s['spawn']['mover']}"] = [sp["x"], sp["z"], s["spawn"].get("level")]
    out.setdefault("buff", out.get("MaFl_Helper_ver12"))
    out.setdefault("food", out.get("MaFl_Losha"))
    return {k: v for k, v in out.items() if v}


class Library:
    """The skill modules, reloaded when a file under skills/ changes; a broken edit keeps the last good version."""

    def __init__(self, clock):
        self.clock, self.checked, self.stamp = clock, -1e9, self._stamp()
        self.error = None
        self.travel, self.fight, self.survive, self.ui = travel, fight, survive, ui

    @staticmethod
    def _stamp():
        return {p.name: p.stat().st_mtime for p in (HERE / "skills").glob("*.py")}

    def refresh(self):
        """True when a reload happened, so the engine can log it."""
        if self.clock() - self.checked < RELOAD_EVERY_S:
            return False
        self.checked = self.clock()
        stamp = self._stamp()
        if stamp == self.stamp:
            return False
        self.stamp = stamp
        try:
            mods = [importlib.reload(m) for m in (self.survive, self.fight, self.travel, self.ui)]
            importlib.reload(skills)
            self.survive, self.fight, self.travel, self.ui = mods
            self.error = None
        except Exception as error:
            self.error = repr(error)[:400]
        return True

    def reflexes(self):
        return skills.reflexes()

    def drivers(self):
        return skills.drivers()


class Engine:
    """Each tick: read state, apply the brain's plan and policy, keep obligations, fire the first reflex, else take
    one step of the current sub-goal's driver. No model is called here; when the code is stuck it posts a need."""

    def __init__(self, side, run, places=None, goal=None, scenario=None, clock=time.monotonic, tactics=None, grid=None):
        self.side, self.run, self.clock = side, run, clock
        self.places, self.goal, self.scenario = places or {}, goal, scenario
        self.tactics, self.grid, self.route = tactics, grid, None
        self.skills = Library(clock)
        self.policy = check_policy({k: v for k, v in (run.read("policy.json") or {}).items()
                                    if k not in ("version", "written_by", "t", "answers")})
        self.queue = Queue(self.places)
        self.versions = {"policy.json": (run.read("policy.json") or {}).get("version", 0), "plan.json": 0}
        self.control_seen = len(run.lines("control.jsonl"))
        self.stats = {"skills": Counter(), "inputs": Counter(), "needs": Counter(), "deaths": 0}
        self.last, self.walk, self.verdict = {}, {}, {}
        self.prev, self.idle_since, self.done, self.blocked = None, None, None, None
        self.seen_windows, self.n_needs, self.progress = set(), len(run.lines("needs.jsonl")), []
        self.tactics_seen = None
        run.write("owner.json", {"owner": None})

    def log(self, who, what, **kw):
        self.run.append("log.jsonl", dict(t=round(self.clock(), 3), who=who, what=what, **kw))

    def send(self, who, cmd, *args):
        self.stats["inputs"][who] += 1
        self.log(who, "input", cmd=cmd, args=[str(a) for a in args])
        return self.side.call(cmd, *args)

    def need(self, reason, g, **detail):
        """Stop driving the sub-goal and tell the brain why; reflexes keep running. One open need at a time."""
        if self.blocked is not None:
            return
        self.n_needs += 1
        rec = {"n": self.n_needs, "reason": reason, "subgoal": {k: v for k, v in (g or {}).items() if not k.startswith("_")} or None,
               "detail": detail, "t": time.time()}
        self.blocked = rec
        self.stats["needs"][reason] += 1
        self.run.append("needs.jsonl", rec)
        self.log("engine", "need", n=rec["n"], reason=reason, **detail)

    def read_brain(self, s):
        """Apply a new plan or policy the brain wrote, and its control commands."""
        rec = self.run.read("policy.json")
        if rec and rec.get("version", 0) > self.versions["policy.json"]:
            self.versions["policy.json"] = rec["version"]
            self.policy = check_policy({k: v for k, v in rec.items() if k not in ("version", "written_by", "t", "answers")})
            self.log("brain", "policy", version=rec["version"])
        rec = self.run.read("plan.json")
        if rec and rec.get("version", 0) > self.versions["plan.json"]:
            self.versions["plan.json"] = rec["version"]
            self.queue.load(rec, s)
            self.blocked, self.route = None, None
            self.log("brain", "plan", version=rec["version"], subgoals=[g["key"] for g in self.queue.items])
        lines = self.run.lines("control.jsonl")
        for c in lines[self.control_seen:]:
            if c["cmd"] == "resume":
                self.blocked = None
            elif c["cmd"] == "done":
                self.done = c.get("result") or "completed"
            elif c["cmd"] == "complete" and self.queue.items:
                self.queue.complete(self.queue.items[0])
                self.blocked = None
            self.log("brain", c["cmd"])
        self.control_seen = len(lines)

    def tactical(self, s):
        """The once-a-second Jev check, when a key is present; its fresh verdict is what the reflexes read."""
        t = self.tactics
        if not t:
            self.verdict = {}
            return
        now = self.clock()
        if t.answer is not None and t.answer is not self.tactics_seen:
            self.tactics_seen = t.answer
            if t.calls % 30 == 1 or "error" in t.answer:
                self.log("tactics", "spend", usd=round(t.answer.get("spent_usd") or 0, 5), calls=t.calls, error=t.answer.get("error"))
        if t.due(now) and (s.movers or s.hp_frac < 0.9):
            brief = dict(s.brief(), movers_i=[{"i": m["i"], "key": m.get("key"), "level": m.get("level"),
                                                "dist": round(s.dist(m["pos"]["x"], m["pos"]["z"]), 1) if m.get("pos") else None}
                                               for m in s.movers if m.get("i") is not None and not survive.avoid_check(self, s, m)][:6])
            if not t.post(now, brief, {k: self.policy[k] for k in ("targets", "eat_hp", "flee_hp")}):
                self.log("tactics", "stopped", usd=round(t.meter.total()["usd"], 4), cap=t.meter.cap)
            else:
                self.stats["skills"]["tactics:call"] += 1
        self.verdict = t.verdict(now)

    def note_progress(self, s):
        if self.progress and self.clock() - self.progress[-1]["t"] < PROGRESS_EVERY_S:
            return
        p = {"t": self.clock(), "level": s.level, "exp": s.p.get("exp"), "penya": s.p.get("penya"),
             "kills": sum(s.kills.values()), "quests_completed": len(s.quests_completed), "deaths": self.stats["deaths"]}
        self.progress.append(p)
        self.log("engine", "progress", **{k: v for k, v in p.items() if k != "t"})

    def tick(self):
        s = self.side.state()
        if self.skills.refresh():
            self.log("engine", "skills_reloaded", error=self.skills.error)
            if self.skills.error:
                self.need("skill_import_failed", None, error=self.skills.error)
        self.read_brain(s)
        if s.dead and (self.prev is None or not self.prev.dead):
            self.stats["deaths"] += 1
            self.log("engine", "death", pos=[round(c, 1) for c in s.pos])
        self.note_progress(s)
        for key in self.queue.oblige(s, self.policy):
            self.log("engine", "obligation", key=key)
        g, ended = self.queue.current(s)
        for key in ended:
            self.log("engine", "subgoal_end", key=key)
        known = KNOWN_WINDOWS | set(self.policy.get("known_windows") or [])
        for w in s.windows:
            if w not in known and w not in self.seen_windows and self.blocked is None:
                self.seen_windows.add(w)
                self.need("unknown_window", g, window=w)
        if g is None and not self.done:
            self.need("queue_empty", None)
        hands = (self.run.read("owner.json") or {}).get("owner") == "brain"
        self.tactical(s)
        for fn in self.skills.reflexes():
            if hands and fn is not self.skills.survive.eat:
                continue
            r = fn(self, s, g)
            if r is not None:
                cmd, args = r
                self.stats["skills"][fn.__name__] += 1
                self.log("skill", fn.__name__)
                if cmd:
                    self.send(fn.__name__, cmd, *args)
                break
        else:
            if g is not None and self.blocked is None and not hands:
                step = self.skills.drivers()[g["do"]](self, s, g)
                if step:
                    name, cmd, args = step
                    self.stats["skills"][f"{g['do']}:{name}"] += 1
                    if cmd:
                        self.send(g["do"], cmd, *args)
        self.prev = s
        return s

    def summary(self, seconds=None):
        out = {"deaths": self.stats["deaths"], "skills": dict(self.stats["skills"]), "inputs": dict(self.stats["inputs"]),
               "needs": dict(self.stats["needs"]), "seconds": seconds}
        if len(self.progress) >= 2:
            a, b = self.progress[0], self.progress[-1]
            hours = max(1e-6, (b["t"] - a["t"]) / 3600)
            out["per_hour"] = {"levels": round((b["level"] - a["level"]) / hours, 2), "kills": round((b["kills"] - a["kills"]) / hours, 1),
                               "quests": round((b["quests_completed"] - a["quests_completed"]) / hours, 2),
                               "needs": round(sum(self.stats["needs"].values()) / hours, 1)}
        if self.tactics:
            out["tactics"] = {"calls": self.tactics.calls, "stopped": self.tactics.stopped,
                              "machine_total_usd": round(self.tactics.meter.total()["usd"], 5)}
        return out


def make_side(a):
    names = json.loads(Path(a.names).read_text()) if getattr(a, "names", None) else None
    aids = tuple(filter(None, (a.aids or "").split(",")))
    if a.side == "kaigen":
        return KaigenSide(a.port, names=names)
    if a.side == "http":
        return HttpSide(a.port, aids=aids)
    if a.side == "cli":
        return CliSide(a.cli.split(), aids=aids)
    raise SystemExit(f"unknown side {a.side}")


def load_scenarios(path):
    return json.loads(Path(path).read_text())["scenarios"] if path else []


def cmd_run(a):
    run = RunDir(a.run)
    scen = load_scenarios(a.scenarios)
    side = make_side(a)
    scenario = next((s for s in scen if s["id"] == a.scenario), None)
    if a.food_key and not (run.read("policy.json") or {}).get("food_key"):
        run.bump("policy.json", check_policy(dict(run.read("policy.json") or {}, food_key=a.food_key)), "operator")
    tactics = Tactics(SpendMeter(cap_usd=a.tactics_cap_usd)) if os.environ.get("TYPESAFE_API_KEY") and not a.no_tactics else None
    eng = Engine(side, run, places_from(scen), goal=a.goal or (scenario or {}).get("intent"), tactics=tactics,
                 grid=Grid.load(a.grid) if a.grid else None,
                 scenario={k: scenario.get(k) for k in ("id", "intent", "inputs", "expected", "npc", "quest", "spawn")} if scenario else None)
    run.write("run.json", {"goal": eng.goal, "scenario": eng.scenario, "places": eng.places, "side": a.side, "pid": os.getpid()})
    if scenario:
        side.call("begin", scenario["id"])
    t0, result = time.monotonic(), "gave_up"
    try:
        while not eng.done and time.monotonic() - t0 < a.budget:
            t = time.monotonic()
            eng.tick()
            time.sleep(max(0, 0.25 - (time.monotonic() - t)))
        result = eng.done or "gave_up"
    finally:
        run.write("owner.json", {"owner": None})
        if scenario:
            side.call("end", "completed" if result == "completed" else "gave_up")
        summ = dict(eng.summary(round(time.monotonic() - t0)), result=result, scenario=a.scenario)
        run.write("summary.json", summ)
        print(json.dumps(summ))


def cmd_dry_run(a):
    run = RunDir(a.run)
    side = FeedSide(a.feed)
    clock = {"t": 0.0}
    eng = Engine(side, run, places_from(load_scenarios(a.scenarios)), goal=a.goal, clock=lambda: clock["t"])
    if a.plan:
        eng.queue.load(json.loads(Path(a.plan).read_text()), side.state())
        side.i = 0
    while not side.done:
        eng.tick()
        clock["t"] += 0.25
    summ = dict(eng.summary(round(clock["t"])), result="dry_run", ticks=side.i, inputs_sent=len(side.sent))
    run.write("summary.json", summ)
    print(json.dumps(summ))


def cmd_watch(a):
    """Block until a need newer than the brain's cursor arrives, or the run ends; print it with a state brief."""
    run = RunDir(a.dir)
    seen = (run.read("cursor.json") or {}).get("n", 0)
    deadline = time.monotonic() + a.timeout
    while True:
        new = [n for n in run.lines("needs.jsonl") if n["n"] > seen]
        if new:
            run.write("cursor.json", {"n": new[-1]["n"]})
            print(json.dumps({"needs": new, "status": status(run)}))
            return
        if run.read("summary.json"):
            print(json.dumps({"finished": run.read("summary.json")}))
            return
        if time.monotonic() > deadline:
            print(json.dumps({"needs": [], "status": status(run)}))
            return
        time.sleep(0.25)


def status(run):
    prog = [l for l in run.lines("log.jsonl")[-400:] if l.get("what") == "progress"]
    plan = run.read("plan.json") or {}
    return {"plan": [g["key"] for g in plan.get("subgoals") or []], "policy_version": (run.read("policy.json") or {}).get("version"),
            "progress": prog[-1] if prog else None, "owner": run.read("owner.json")}


def cmd_policy(a):
    run = RunDir(a.dir)
    base = {k: v for k, v in (run.read("policy.json") or DEFAULT_POLICY).items() if k not in ("version", "written_by", "t", "answers")}
    print(json.dumps(run.bump("policy.json", check_policy(dict(base, **json.loads(a.set))), "brain")))


def cmd_plan(a):
    run = RunDir(a.dir)
    plan = json.loads(a.set)
    for g in plan.get("subgoals") or []:
        if not {"key", "do"} <= set(g) or g["do"] not in skills.drivers():
            raise SystemExit(f"bad sub-goal {g}; do must be one of {sorted(skills.drivers())}")
        holds(g.get("until") or {}, State({}), {})
    print(json.dumps(run.bump("plan.json", plan, "brain")))


def cmd_control(cmd, **kw):
    def fn(a):
        run = RunDir(a.dir)
        run.append("control.jsonl", dict(cmd=cmd, t=time.time(), **{k: getattr(a, k) for k in kw}))
        print(json.dumps({"ok": True}))
    return fn


def cmd_hands(a):
    run = RunDir(a.dir)
    own = run.read("owner.json") or {}
    if a.action == "take":
        lease = int(time.time() * 1000)
        run.write("replays/draft.json", {"inputs": [], "lease": lease})
        run.write("owner.json", {"owner": "brain", "lease": lease})
        print(json.dumps({"lease": lease}))
        return
    draft = run.read("replays/draft.json") or {}
    if a.save and draft.get("inputs") and draft.get("lease") == own.get("lease"):
        run.write(f"replays/{a.save}.json", {"inputs": draft["inputs"], "saved": time.time()})
    run.write("owner.json", {"owner": None})
    run.append("control.jsonl", {"cmd": "resume", "t": time.time()})
    print(json.dumps({"saved": a.save if a.save and draft.get("inputs") else None, "inputs": len(draft.get("inputs") or [])}))


def cmd_act(a):
    run = RunDir(a.dir)
    own = run.read("owner.json") or {}
    if own.get("owner") != "brain" or own.get("lease") != a.lease:
        raise SystemExit(f"lease {a.lease} does not hold the hands (owner {own.get('owner')}, lease {own.get('lease')})")
    draft = run.read("replays/draft.json") or {"inputs": []}
    if a.cmd in INPUTS and a.cmd != "wait":
        last = draft.get("last_t")
        draft["inputs"].append({"cmd": a.cmd, "args": a.args, "dt_ms": int((time.time() - last) * 1000) if last else 0})
        draft["last_t"] = time.time()
        run.write("replays/draft.json", draft)
    print(json.dumps(make_side(a).call(a.cmd, *a.args)))


def cmd_status(a):
    run = RunDir(a.dir)
    print(json.dumps(dict(status(run), needs=run.lines("needs.jsonl")[-3:], summary=run.read("summary.json")), indent=1))


def side_args(p):
    p.add_argument("--side", default="kaigen", choices=["kaigen", "http", "cli"])
    p.add_argument("--port", type=int, default=8765)
    p.add_argument("--cli", help="command prefix for --side cli")
    p.add_argument("--aids", help="comma list of optional aids the side supports (http/cli)")
    p.add_argument("--names", help="JSON mapping numeric mover id to MI_* symbol (local, never committed)")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="mode", required=True)
    p = sub.add_parser("run")
    side_args(p)
    p.add_argument("--run", required=True)
    p.add_argument("--scenarios")
    p.add_argument("--scenario")
    p.add_argument("--goal")
    p.add_argument("--budget", type=float, default=3600)
    p.add_argument("--grid", help="walkability grid from skills/grid.py build (local, never committed)")
    p.add_argument("--no-tactics", action="store_true")
    p.add_argument("--tactics-cap-usd", type=float, default=4.0)
    p.add_argument("--food-key")
    p.set_defaults(fn=cmd_run)
    p = sub.add_parser("dry-run")
    p.add_argument("feed")
    p.add_argument("--run", required=True)
    p.add_argument("--scenarios")
    p.add_argument("--goal")
    p.add_argument("--plan")
    p.set_defaults(fn=cmd_dry_run)
    p = sub.add_parser("watch")
    p.add_argument("dir")
    p.add_argument("--timeout", type=float, default=25)
    p.set_defaults(fn=cmd_watch)
    for name, fn in (("policy", cmd_policy), ("plan", cmd_plan)):
        p = sub.add_parser(name)
        p.add_argument("dir")
        p.add_argument("--set", required=True)
        p.set_defaults(fn=fn)
    for name in ("resume", "complete"):
        p = sub.add_parser(name)
        p.add_argument("dir")
        p.set_defaults(fn=cmd_control(name))
    p = sub.add_parser("done")
    p.add_argument("dir")
    p.add_argument("result", choices=["completed", "gave_up"])
    p.set_defaults(fn=cmd_control("done", result=None))
    p = sub.add_parser("hands")
    p.add_argument("dir")
    p.add_argument("action", choices=["take", "give"])
    p.add_argument("--save", help="save the inputs made while holding the hands as this replay")
    p.set_defaults(fn=cmd_hands)
    p = sub.add_parser("act")
    p.add_argument("dir")
    p.add_argument("--lease", type=int, required=True)
    side_args(p)
    p.add_argument("cmd")
    p.add_argument("args", nargs="*")
    p.set_defaults(fn=cmd_act)
    p = sub.add_parser("status")
    p.add_argument("dir")
    p.set_defaults(fn=cmd_status)
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
