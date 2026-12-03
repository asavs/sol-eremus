"""The layered FlyFF player: reflex code every tick, model layers (decision, sight, planner) woken by events.

  python3 tools/flyff/player/player.py run --side kaigen --port 8765 --run DIR --scenarios S.json --scenario S390-TOWN-BUFF-PANG
  python3 tools/flyff/player/player.py dry-run FEED.jsonl --run DIR [--scenarios S.json --goal TEXT]
  python3 tools/flyff/player/player.py wait DIR --layer decision|sight|planner [--timeout 25]
  python3 tools/flyff/player/player.py policy DIR --set JSON [--answers N]
  python3 tools/flyff/player/player.py plan DIR --set JSON [--answers N]
  python3 tools/flyff/player/player.py act DIR CMD [ARGS...]          (sight's inputs; recorded as a replay draft)
  python3 tools/flyff/player/player.py sight DIR done|failed [--answers N]
  python3 tools/flyff/player/player.py status DIR
"""

import argparse
import json
import math
import os
import sys
import time
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from interface import INPUTS, CliSide, FeedSide, HttpSide, KaigenSide, State  # noqa: E402
from layers import (KNOWN_WINDOWS, LAYERS, AgentProvider, DirectProvider, Queue, ScriptedProvider,  # noqa: E402
                    SpendMeter, Tactics, TypeSafeProvider, holds, subgoal)
from grid import Grid  # noqa: E402
from policy import DEFAULT_POLICY, RunDir, avoided, check_policy  # noqa: E402

EAT_COOLDOWN_S = 2.6
ATTACK_EVERY_S = 2.5
WALK_STEP_M = 12.0
DETOURS = (45, -45, 90, -90)
SIGHT_LEASES_PER_GOAL = 2
SIGHT_TIMEOUT_S = 240
PLANNER_EVERY_S = 300
PLANNER_RETRY_S = 20


def places_from(scenarios):
    """Named world spots the planner and obligations use: every NPC and spawn the scenario file places."""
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


class Engine:
    """Every tick: obligations and reflexes in code; wake a model layer only on the events that call for it."""

    def __init__(self, side, run, providers, places=None, goal=None, scenario=None, clock=time.monotonic, tactics=None, grid=None):
        self.side, self.run, self.providers, self.clock = side, run, providers, clock
        self.tactics, self.tactics_seen = tactics, None
        self.grid, self.route = grid, None
        self.places, self.goal, self.scenario = places or {}, goal, scenario
        self.policy = check_policy(run.read("policy.json") or {})
        self.queue = Queue(self.places)
        self.n = len(run.lines("triggers.jsonl"))
        self.pending = {l: None for l in LAYERS}
        self.sent_at = {}
        self.stats = {"reflex": Counter(), "calls": Counter(), "latency_ms": {l: [] for l in LAYERS}, "deaths": 0,
                      "inputs": Counter(), "triggers": Counter()}
        self.last = {"eat": -99.0, "attack": -99.0, "planner": None}
        self.seen_kinds, self.seen_windows = set(), set()
        self.hp_crossings, self.prev = [], None
        self.sight_owner, self.walk = None, {"stalls": 0, "from": None, "target": None}
        self.tried_replay, self.idle_since, self.done = set(), None, None
        self.batch, self.announced = [], None
        run.write("owner.json", {"owner": None})

    # -- plumbing --
    def log(self, layer, what, **kw):
        self.run.append("log.jsonl", dict(t=round(self.clock(), 3), layer=layer, what=what, **kw))

    def send(self, layer, cmd, *args):
        self.stats["inputs"][layer] += 1
        self.log(layer, "input", cmd=cmd, args=[str(a) for a in args])
        return self.side.call(cmd, *args)

    def context(self, s, layer, g):
        c = {"state": s.brief(), "subgoal": g, "policy": self.policy}
        if layer == "planner":
            c.update(goal=self.goal, scenario=self.scenario, places=self.places, queue=self.queue.items,
                     attempts=self.queue.attempts, replays=sorted(p.stem for p in self.run.p("replays").glob("*.json") if p.stem != "draft"))
        if layer == "sight":
            c.update(owner=self.sight_owner, replay_key=(g or {}).get("args", {}).get("replay") or (g or {}).get("key"))
        return c

    def wake(self, layer, reason, s, g, **detail):
        """Post a trigger to a model layer. Decision triggers raised in one tick go out as one trigger at its end;
        sight and the planner take one outstanding trigger at a time."""
        if layer == "decision":
            self.batch.append((reason, detail))
            return True
        if self.pending[layer] is not None and self.clock() - self.sent_at.get(self.pending[layer], -1e9) < SIGHT_TIMEOUT_S:
            return False
        return self.post(layer, reason, s, g, **detail)

    def flush(self, s, g):
        if not self.batch:
            return
        reasons = [r for r, _ in self.batch]
        detail = {k: v for _, d in self.batch for k, v in d.items()}
        self.batch = []
        self.post("decision", reasons[0], s, g, reasons=reasons, **detail)

    def post(self, layer, reason, s, g, **detail):
        self.n += 1
        trig = {"n": self.n, "layer": layer, "reason": reason, "t": time.time(), "detail": detail}
        self.pending[layer], self.sent_at[self.n] = self.n, self.clock()
        self.last[layer] = self.clock()
        self.stats["calls"][layer] += 1
        self.stats["triggers"][f"{layer}:{reason}"] += 1
        self.log(layer, "wake", n=self.n, reason=reason, **detail)
        self.providers[layer].post(layer, trig, self.context(s, layer, g))
        return True

    def collect(self, s):
        for layer in LAYERS:
            r = self.providers[layer].poll(layer)
            if r is None:
                continue
            n = r.get("answers")
            if n in self.sent_at:
                self.stats["latency_ms"][layer].append(int((self.clock() - self.sent_at.pop(n)) * 1000))
            if layer != "sight" and (self.pending[layer] == n or n is None):
                self.pending[layer] = None
            if "policy" in r:
                self.policy = check_policy({k: v for k, v in r["policy"].items()})
                self.log("decision", "policy", answers=n, version=r["policy"].get("version"))
            elif "plan" in r:
                plan = r["plan"]
                if plan.get("done"):
                    self.done = plan.get("result") or "completed"
                self.queue.load(plan, s)
                self.log("planner", "plan", answers=n, subgoals=[g["key"] for g in self.queue.items])
            elif "sight" in r:
                self.end_sight(s, r["sight"], n)

    # -- sight ownership --
    def start_sight(self, s, g, reason, **detail):
        """Hand input to sight under a lease named by the trigger number. False when sight is already busy."""
        if self.sight_owner:
            return False
        if g is not None:
            g["_sight"] = g.get("_sight", 0) + 1
            if g["_sight"] > SIGHT_LEASES_PER_GOAL:
                self.log("sight", "lease_limit", key=g["key"])
                self.queue.fail(g["key"])
                self.wake("planner", "subgoal_failed", s, None, key=g["key"], why="sight leases used up")
                return False
        key = (g or {}).get("args", {}).get("replay") or (g or {}).get("key") or reason
        n = self.n + 1
        self.sight_owner = {"key": key, "since": self.clock(), "reason": reason, "subgoal": g, "lease": n}
        self.run.write("replays/draft.json", {"key": key, "inputs": [], "lease": n})
        self.run.write("owner.json", {"owner": "sight", "lease": n, "key": key, "reason": reason,
                                      "subgoal": {k: v for k, v in (g or {}).items() if k != "_base"} or None})
        self.post("sight", reason, s, g, **detail)
        return True

    def revoke(self):
        self.sight_owner = None
        self.run.write("owner.json", {"owner": None})

    def end_sight(self, s, result, lease=None):
        own = self.sight_owner
        if own is None or (lease is not None and lease != own["lease"]):
            self.log("sight", "stale_result", lease=lease)
            return
        self.revoke()
        self.pending["sight"] = None
        g = own["subgoal"]
        ok = result == "done" and (not g or not g.get("until") or holds(g["until"], s, g.get("_base", {})))
        if ok and g and not g.get("until"):
            self.queue.complete(g)
        draft = self.run.read("replays/draft.json") or {}
        if ok and draft.get("inputs") and draft.get("lease") == own["lease"]:
            self.run.write(f"replays/{own['key']}.json", draft)
            self.log("sight", "replay_saved", key=own["key"], inputs=len(draft["inputs"]))
        self.log("sight", "released", result=result, ok=ok)
        if not ok and g:
            self.queue.fail(g["key"])
            self.wake("planner", "subgoal_failed", s, None, key=g["key"])

    # -- reflexes: code only, no model --
    def food_slot(self, s):
        if self.policy.get("food_key"):
            return self.policy["food_key"]
        want = f"item:{self.policy['food']}"
        return next((slot for slot, v in s.taskbar.items() if v == want), None)

    def reflex(self, s, g):
        """The first reflex that fires this tick, as (name, cmd, args), or None."""
        now = self.clock()
        if s.dead:
            if not self.queue.items or self.queue.items[0]["key"] != "revive":
                self.queue.items.insert(0, subgoal("revive", "ui", {"alive": True}, replay="revive"))
                return ("death", None, ())
            return None
        slot = self.food_slot(s)
        have = s.bag.get(self.policy["food"], 0) if s.bag_known else 1
        hostile = [m for m in s.movers if m.get("targeting")]
        v = self.tactics.verdict(now) if self.tactics else {}
        if v.get("retreat") and hostile:
            return ("tactic_retreat", *self.flee_step(s, hostile))
        if (v.get("eat") or s.hp_frac < self.policy["eat_hp"]) and slot and have and now - self.last["eat"] >= EAT_COOLDOWN_S:
            self.last["eat"] = now
            return ("tactic_eat" if s.hp_frac >= self.policy["eat_hp"] else "eat", "key", (slot,))
        if hostile and not (slot and have) and (s.hp_frac < self.policy["flee_hp"] or (
                len(hostile) >= self.policy["swarm_flee"] and s.hp_frac < self.policy["eat_hp"])):
            return ("flee", *self.flee_step(s, hostile))
        if v.get("switch") and g and g["do"] == "hunt":
            m = next((m for m in s.movers if f"i:{m.get('i')}" == v["switch"]), None)
            if m and not avoided(self.policy, m, s.level) and m.get("i") != s.target.get("i") and now - self.last["attack"] >= 1.0:
                cmd, args = self.attack_cmd(m)
                if cmd:
                    self.last["attack"] = now
                    return ("tactic_switch", cmd, args)
        if self.prev is not None and s.dialog_npc and not self.prev.dialog_npc and g and g["do"] in ("travel", "hunt"):
            self.queue.items.insert(0, subgoal(f"close:{s.dialog_npc}", "ui", {"dialog_npc": None}, replay="close_dialog"))
            return ("halt_for_dialog", None, ())
        m = self.live_target(s)
        if m and g and g["do"] == "hunt" and s.motion != "attack" and now - self.last["attack"] >= ATTACK_EVERY_S:
            cmd, args = self.attack_cmd(m)
            if cmd:
                self.last["attack"] = now
                return ("keep_attacking", cmd, args)
        return None

    def live_target(self, s):
        """The mover under the current target, if it is alive and the policy still allows fighting it."""
        t = s.target
        if t.get("kind") != "mover" or (t.get("hp_pct") or 0) <= 0:
            return None
        if t.get("i") is not None:
            m = next((m for m in s.movers if m.get("i") == t["i"]), None)
        else:
            m = next((m for m in s.movers if m.get("key") == t.get("key")), None)
        return m if m and not avoided(self.policy, m, s.level) else None

    def attack_cmd(self, m):
        if "attack" in self.side.aids and m.get("i") is not None:
            return ("attack", (m["i"],))
        if m.get("screen"):
            return ("double", tuple(int(c) for c in m["screen"][:2]))
        return (None, ())

    def flee_step(self, s, hostile):
        px, pz = s.pos
        if "walkto" not in self.side.aids:
            return ("hold", ("s", 800))
        if self.policy.get("safe"):
            return ("walkto", tuple(self.waypoint(s, *self.policy["safe"][:2])) + (2,))
        hx = sum(m["pos"]["x"] for m in hostile) / len(hostile)
        hz = sum(m["pos"]["z"] for m in hostile) / len(hostile)
        d = math.hypot(px - hx, pz - hz) or 1
        return ("walkto", (round(px + (px - hx) / d * WALK_STEP_M, 1), round(pz + (pz - hz) / d * WALK_STEP_M, 1), 1))

    # -- aids: one bounded step per tick --
    def waypoint(self, s, x, z, turn=0):
        """The next point at most one step toward (x, z), turned by `turn` degrees for a detour, and bent away
        from any monster the policy avoids that sits within 15 m of it."""
        d = s.dist(x, z)
        if d <= WALK_STEP_M and not turn:
            return (round(x, 1), round(z, 1))
        px, pz = s.pos
        step = min(d, WALK_STEP_M)
        for extra in (0, 60, -60, 120, -120):
            a = math.atan2(z - pz, x - px) + math.radians(turn + extra)
            wx, wz = px + math.cos(a) * step, pz + math.sin(a) * step
            if not any(avoided(self.policy, m, s.level) and m.get("pos") and math.hypot(m["pos"]["x"] - wx, m["pos"]["z"] - wz) < 15
                       for m in s.movers):
                break
        return (round(wx, 1), round(wz, 1))

    def walk_step(self, s, g, x, z, within):
        if s.dist(x, z) <= within:
            return None
        if self.grid is not None:
            return self.grid_step(s, g, x, z, within)
        w = self.walk
        if w["target"] != (x, z):
            w.update(target=(x, z), stalls=0, from_d=None)
        d = s.dist(x, z)
        if w.get("from_d") is not None and w["from_d"] - d < 1.0:
            w["stalls"] += 1
            if w["stalls"] == len(DETOURS) + 1:
                self.wake("decision", "walk_stall", s, g, to=[x, z], dist=round(d, 1))
            if w["stalls"] >= len(DETOURS) + 4:
                w["stalls"] = 0
                self.start_sight(s, g, "walk_stall", to=[x, z])
                return None
        else:
            w["stalls"] = 0
        w["from_d"] = d
        turn = DETOURS[w["stalls"] - 1] if 0 < w["stalls"] <= len(DETOURS) else 0
        if "walkto" in self.side.aids:
            return ("walk" if not turn else "detour", "walkto", self.waypoint(s, x, z, turn) + (max(1, min(within, 3)),))
        return ("walk", "hold", ("w", 700))

    def grid_step(self, s, g, x, z, within):
        """Follow an A* path over the walkability grid; replan on a stall or a hostile in the corridor.
        Sight is woken only when no path exists or the path's last step fails."""
        r = self.route
        hostile = [m for m in s.movers if m.get("pos") and (m.get("targeting") or avoided(self.policy, m, s.level))]
        replan = r is None or r["goal"] != (x, z)
        if not replan and r["points"] and hostile:
            ahead = r["points"][r["i"]:r["i"] + 3]
            replan = any(math.hypot(m["pos"]["x"] - px, m["pos"]["z"] - pz) < 8 for m in hostile for px, pz in ahead)
            if replan:
                self.stats["reflex"]["route:hostile_replan"] += 1
        if r is not None and not replan:
            px, pz = r["points"][r["i"]]
            d = s.dist(px, pz)
            if d < 2.0 and r["i"] < len(r["points"]) - 1:
                r["i"] += 1
                r["best"], r["stalls"] = None, 0
            elif r["best"] is not None and r["best"] - d < 0.7:
                r["stalls"] += 1
                if r["stalls"] >= 3:
                    if r["i"] == len(r["points"]) - 1 and r["replans"] >= 2:
                        self.route = None
                        self.start_sight(s, g, "last_step_failed", to=[x, z])
                        return None
                    sx, sz = s.pos
                    self.grid.block(sx + (px - sx) / max(d, 1e-3) * 1.5, sz + (pz - sz) / max(d, 1e-3) * 1.5, 1.0)
                    replan = True
                    self.stats["reflex"]["route:stall_replan"] += 1
            else:
                r["best"] = d if r["best"] is None else min(r["best"], d)
        if replan:
            path = self.grid.path(s.pos, (x, z), s.level, hostile, reach=max(within, 1.0))
            if not path:
                self.route = None
                if self.grid.why == "goal_unreachable" and g is not None:
                    self.log("reflex", "unreachable", to=[x, z])
                    self.queue.fail(g["key"])
                    self.wake("planner", "subgoal_failed", s, None, key=g["key"], why="goal is more than 40 m inside ground no one can walk")
                    return None
                self.start_sight(s, g, "no_path", to=[x, z], why=self.grid.why)
                return None
            replans = (r or {}).get("replans", -1) + 1 if r and r["goal"] == (x, z) else 0
            self.route = r = {"goal": (x, z), "points": self.grid.waypoints(path) or [(x, z)], "i": 0, "best": None,
                              "stalls": 0, "replans": replans}
            self.log("reflex", "route", to=[x, z], waypoints=len(r["points"]), replans=replans)
        px, pz = r["points"][r["i"]]
        if "walkto" in self.side.aids:
            return ("route", "walkto", (px, pz, 1))
        return ("route", "hold", ("w", 700))

    def aid_step(self, s, g):
        a = g.get("args") or {}
        if g["do"] == "travel":
            return self.walk_step(s, g, a["x"], a["z"], a.get("within", 3))
        if g["do"] == "hunt":
            if self.live_target(s):
                return None
            kinds = self.policy.get("targets") or ([a["kind"]] if a.get("kind") else [])
            pool = [m for m in s.movers if (m.get("key") in kinds if kinds else m.get("level") is not None) and (m.get("hp_pct") or 0) > 0
                    and not avoided(self.policy, m, s.level)]
            if pool:
                self.idle_since = None
                m = min(pool, key=lambda m: (not m.get("targeting"), kinds.index(m["key"]) if m.get("key") in kinds else 99,
                                             s.dist(m["pos"]["x"], m["pos"]["z"])))
                cmd, args = self.attack_cmd(m)
                return ("engage", cmd, args) if cmd else None
            spot = [a["x"], a["z"]] if "x" in a else (self.places.get(f"spawn:{a.get('kind')}") or [None])[:2]
            if spot[0] is not None and s.dist(*spot) > 20:
                return self.walk_step(s, g, spot[0], spot[1], 15)
            self.idle_since = self.idle_since or self.clock()
            if self.clock() - self.idle_since > 20:
                self.idle_since = None
                self.wake("decision", "no_target", s, g)
            return None
        if g["do"] == "ui":
            at = a.get("at")
            if at and s.dist(at[0], at[1]) > a.get("within", 4):
                return self.walk_step(s, g, at[0], at[1], a.get("within", 4) - 1)
            key = a.get("replay") or g["key"]
            path = self.run.p(f"replays/{key}.json")
            if path.exists() and not g.get("_replayed"):
                g["_replayed"] = True
                return ("replay", "replay_file", (str(path),))
            self.start_sight(s, g, "replay_failed" if g.get("_replayed") else "unsolved_step", key=key)
            return None
        raise ValueError(f"unknown sub-goal kind {g['do']}")

    def play_replay(self, path):
        rec = json.loads(Path(path).read_text())
        for inp in rec["inputs"]:
            if inp.get("dt_ms"):
                self.send("replay", "wait", inp["dt_ms"])
            self.send("replay", inp["cmd"], *inp["args"])

    # -- the tick --
    def tick(self):
        s = self.side.state()
        self.collect(s)
        if s.dead and (self.prev is None or not self.prev.dead):
            self.stats["deaths"] += 1
            self.log("engine", "death", pos=[round(c, 1) for c in s.pos])
        for e in s.events:
            if e.get("event") in ("death", "die"):
                self.log("engine", "event", event="death")
        inserted = self.queue.oblige(s, self.policy)
        for key in inserted:
            self.log("planner", "obligation", key=key)
        g, ended = self.queue.current(s)
        for key in ended:
            self.log("engine", "subgoal_end", key=key)
            self.wake("planner", "subgoal_end", s, g, key=key)
        if g is not None and g["key"] != self.announced:
            self.announced = g["key"]
            self.wake("decision", "subgoal_start", s, g, key=g["key"])
        if g is None and not self.done:
            if self.last["planner"] is None:
                self.wake("planner", "start", s, None)
            elif self.clock() - self.last["planner"] >= PLANNER_RETRY_S:
                self.wake("planner", "queue_empty", s, None)
        elif self.last["planner"] is not None and self.clock() - self.last["planner"] > PLANNER_EVERY_S:
            self.wake("planner", "timer", s, g)
        self.watch(s, g)
        if self.sight_owner:
            if self.clock() - self.sight_owner["since"] > SIGHT_TIMEOUT_S:
                self.end_sight(s, "failed", self.sight_owner["lease"])
            elif s.hp_frac < self.policy["eat_hp"] and self.food_slot(s) and self.clock() - self.last["eat"] >= EAT_COOLDOWN_S:
                self.last["eat"] = self.clock()
                self.stats["reflex"]["eat"] += 1
                self.send("reflex", "key", self.food_slot(s))
            self.flush(s, g)
            self.prev = s
            return s
        self.tactical(s)
        r = self.reflex(s, g)
        if r:
            name, cmd, args = r
            self.stats["reflex"][name] += 1
            self.log("reflex", name)
            if cmd:
                self.send("reflex", cmd, *args)
        elif g is not None:
            step = self.aid_step(s, g)
            if step:
                name, cmd, args = step
                self.stats["reflex"][f"aid:{name}"] += 1
                if cmd == "replay_file":
                    self.play_replay(args[0])
                elif cmd:
                    self.send("aid", cmd, *args)
        if self.policy.get("escalate") and not self.sight_owner:
            self.policy["escalate"] = False
            self.start_sight(s, g, "decision_escalated")
        self.flush(s, g)
        self.prev = s
        return s

    def tactical(self, s):
        """Post the once-a-second tactical check and log the running spend; nothing here acts."""
        t = self.tactics
        if not t:
            return
        now = self.clock()
        if t.answer is not None and t.answer is not self.tactics_seen:
            self.tactics_seen = t.answer
            if t.calls % 30 == 1 or "error" in t.answer:
                self.log("tactics", "spend", usd=round(t.answer.get("spent_usd") or 0, 5), calls=t.calls,
                         error=t.answer.get("error"))
        if t.due(now) and (s.movers or s.hp_frac < 0.9):
            brief = dict(s.brief(), movers_i=[{"i": m["i"], "key": m.get("key"), "level": m.get("level"),
                                                "dist": round(s.dist(m["pos"]["x"], m["pos"]["z"]), 1) if m.get("pos") else None}
                                               for m in s.movers if m.get("i") is not None and not avoided(self.policy, m, s.level)][:6])
            if not t.post(now, brief, {k: self.policy[k] for k in ("targets", "eat_hp", "flee_hp")}):
                self.log("tactics", "stopped", usd=round(t.meter.total()["usd"], 4), cap=t.meter.cap)
            else:
                self.stats["calls"]["tactics"] += 1

    def watch(self, s, g):
        """Event detectors that wake the decision or sight layer; nothing here calls a model directly."""
        known = KNOWN_WINDOWS | set(self.policy.get("known_windows") or [])
        for w in s.windows:
            if w not in known and w not in self.seen_windows and self.start_sight(s, g, "unknown_window", window=w):
                self.seen_windows.add(w)
        for m in s.movers:
            k = m.get("key")
            if m.get("level") is None:
                continue
            if k and k not in self.seen_kinds:
                self.seen_kinds.add(k)
                if k not in (self.policy.get("targets") or []) and not any(r.get("kind") == k for r in self.policy.get("avoid") or []):
                    self.wake("decision", "unknown_kind", s, g, kind=k, level=m.get("level"))
        if self.prev is not None:
            lost = set(self.prev.buffs) - set(s.buffs)
            if lost:
                self.wake("decision", "buff_expired", s, g, buffs=sorted(lost))
            if self.prev.hp_frac >= self.policy["eat_hp"] > s.hp_frac:
                now = self.clock()
                self.hp_crossings = [t for t in self.hp_crossings if now - t < 60] + [now]
                if len(self.hp_crossings) >= 2:
                    self.hp_crossings = []
                    self.wake("decision", "hp_crossed_twice", s, g, hp=s.hp)

    def summary(self):
        tac = None
        if self.tactics:
            tac = {"calls": self.tactics.calls, "stopped": self.tactics.stopped,
                   "machine_total_usd": round(self.tactics.meter.total()["usd"], 5)}
        return {"tactics": tac, "calls": dict(self.stats["calls"]), "reflex": dict(self.stats["reflex"]), "deaths": self.stats["deaths"],
                "inputs": dict(self.stats["inputs"]), "triggers": dict(self.stats["triggers"]),
                "latency_ms": {l: sorted(v) for l, v in self.stats["latency_ms"].items()}}


class RecordingSide:
    """Sight's hands: forwards one input to the side and appends it to the replay draft with its gap."""

    def __init__(self, side, run):
        self.side, self.run = side, run

    def act(self, cmd, args):
        draft = self.run.read("replays/draft.json") or {"inputs": []}
        if draft.get("lease") != (self.run.read("owner.json") or {}).get("lease"):
            raise RuntimeError("the replay draft belongs to another sight lease")
        now = time.time()
        if cmd in INPUTS and cmd != "wait":
            last = draft.get("last_t")
            draft["inputs"].append({"cmd": cmd, "args": list(args), "dt_ms": int((now - last) * 1000) if last else 0})
            draft["last_t"] = now
            self.run.write("replays/draft.json", draft)
        return self.side.call(cmd, *args)


def make_side(a):
    names = json.loads(Path(a.names).read_text()) if getattr(a, "names", None) else None
    if a.side == "kaigen":
        return KaigenSide(a.port, names=names)
    if a.side == "http":
        return HttpSide(a.port, aids=tuple(filter(None, (a.aids or "").split(","))))
    if a.side == "cli":
        return CliSide(a.cli.split(), aids=tuple(filter(None, (a.aids or "").split(","))))
    raise SystemExit(f"unknown side {a.side}")


def make_providers(a, run):
    agent = AgentProvider(run)
    out = {l: agent for l in LAYERS}
    if a.decision == "typesafe":
        out["decision"] = TypeSafeProvider(budget_usd=a.budget_usd)
    elif a.decision.startswith("direct:"):
        prompt = (HERE / "briefs" / "decision.md").read_text()
        out["decision"] = DirectProvider(a.decision[7:], prompt=prompt)
    return out


def play(engine, budget_s, hz=4):
    t0 = time.monotonic()
    while not engine.done and time.monotonic() - t0 < budget_s:
        t = time.monotonic()
        engine.tick()
        time.sleep(max(0, 1 / hz - (time.monotonic() - t)))
    return engine.done or "gave_up"


def load_scenarios(path):
    return json.loads(Path(path).read_text())["scenarios"] if path else []


def cmd_run(a):
    run = RunDir(a.run)
    scen = load_scenarios(a.scenarios)
    side = make_side(a)
    scenario = next((s for s in scen if s["id"] == a.scenario), None)
    goal = a.goal or (scenario or {}).get("intent")
    if a.food_key and not (run.read("policy.json") or {}).get("food_key"):
        run.bump("policy.json", check_policy(dict(run.read("policy.json") or {}, food_key=a.food_key)), "operator")
    if scenario:
        side.call("begin", scenario["id"])
    tactics = None
    if os.environ.get("TYPESAFE_API_KEY") and not a.no_tactics:
        tactics = Tactics(SpendMeter(cap_usd=a.tactics_cap_usd))
    grid = Grid.load(a.grid) if a.grid else None
    eng = Engine(side, run, make_providers(a, run), places_from(scen), goal=goal, tactics=tactics, grid=grid,
                 scenario={k: scenario.get(k) for k in ("id", "intent", "inputs", "expected", "npc", "quest", "spawn")} if scenario else None)
    t0 = time.monotonic()
    result = "gave_up"
    try:
        result = play(eng, a.budget)
    finally:
        eng.revoke()
        if scenario:
            side.call("end", "completed" if result == "completed" else "gave_up")
    summ = dict(eng.summary(), result=result, seconds=round(time.monotonic() - t0), scenario=a.scenario)
    run.write("summary.json", summ)
    print(json.dumps(summ))


def cmd_dry_run(a):
    run = RunDir(a.run)
    scen = load_scenarios(a.scenarios)
    side = FeedSide(a.feed)
    providers = make_providers(a, run) if a.decision != "stub" else {l: p for p in [ScriptedProvider()] for l in LAYERS}
    clock = {"t": 0.0}
    eng = Engine(side, run, providers, places_from(scen), goal=a.goal, clock=lambda: clock["t"])
    if a.plan:
        eng.queue.load(json.loads(Path(a.plan).read_text()), side.state())
        side.i = 0
        eng.last["planner"] = 0.0
    while not side.done:
        eng.tick()
        clock["t"] += 0.25
    summ = dict(eng.summary(), result="dry_run", ticks=side.i, inputs_sent=len(side.sent))
    run.write("summary.json", summ)
    print(json.dumps(summ))


def cmd_wait(a):
    """Block until a trigger for this layer arrives after the layer's cursor; print it with its context."""
    run = RunDir(a.dir)
    cur_name = f"cursor.{a.layer}.json"
    seen = (run.read(cur_name) or {}).get("n", 0)
    deadline = time.monotonic() + a.timeout
    while True:
        new = [t for t in run.lines("triggers.jsonl") if t["layer"] == a.layer and t["n"] > seen]
        if new:
            t = new[-1]
            run.write(cur_name, {"n": t["n"]})
            ctx = t.pop("context", None)
            print(json.dumps({"trigger": t, "skipped": len(new) - 1, "context": ctx}))
            return
        if (run.read("summary.json") or {}).get("result"):
            print(json.dumps({"finished": run.read("summary.json")}))
            return
        if time.monotonic() > deadline:
            print(json.dumps({"trigger": None}))
            return
        time.sleep(0.2)


def cmd_policy(a):
    run = RunDir(a.dir)
    base = {k: v for k, v in (run.read("policy.json") or DEFAULT_POLICY).items()
            if k not in ("version", "answers", "written_by", "t", "escalate")}
    new = check_policy(dict(base, **json.loads(a.set)))
    print(json.dumps(run.bump("policy.json", new, "decision", a.answers)))


def cmd_plan(a):
    run = RunDir(a.dir)
    plan = json.loads(a.set)
    for g in plan.get("subgoals") or []:
        if not {"key", "do"} <= set(g) or g["do"] not in ("travel", "hunt", "ui"):
            raise SystemExit(f"bad sub-goal {g}")
        holds(g.get("until") or {}, State({}), {})
    print(json.dumps(run.bump("plan.json", plan, "planner", a.answers)))


def cmd_act(a):
    run = RunDir(a.dir)
    own = run.read("owner.json") or {}
    if own.get("owner") != "sight" or own.get("lease") != a.lease:
        raise SystemExit(f"sight lease {a.lease} does not own input now (owner: {own.get('owner')}, lease {own.get('lease')})")
    print(json.dumps(RecordingSide(make_side(a), run).act(a.cmd, a.args)))


def cmd_sight(a):
    run = RunDir(a.dir)
    run.append("sight.jsonl", {"result": a.result, "answers": a.answers, "t": time.time()})
    print(json.dumps({"ok": True}))


def cmd_status(a):
    run = RunDir(a.dir)
    print(json.dumps({"policy": run.read("policy.json"), "plan": run.read("plan.json"), "owner": run.read("owner.json"),
                      "summary": run.read("summary.json"), "triggers": run.lines("triggers.jsonl")[-5:]}, indent=1))


def side_args(p):
    p.add_argument("--side", default="kaigen", choices=["kaigen", "http", "cli"])
    p.add_argument("--port", type=int, default=8765)
    p.add_argument("--cli", help="command prefix for --side cli, e.g. 'python ctl.py'")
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
    p.add_argument("--decision", default="agent", help="agent | typesafe | direct:MODEL")
    p.add_argument("--budget-usd", type=float, default=0.5)
    p.add_argument("--grid", help="walkability grid from grid.py build (local, never committed)")
    p.add_argument("--no-tactics", action="store_true", help="skip the Jev tactical check even when TYPESAFE_API_KEY is set")
    p.add_argument("--tactics-cap-usd", type=float, default=4.0, help="machine-wide TypeSafe spend at which tactics stop")
    p.add_argument("--food-key", help="hotkey holding food when the side does not report the taskbar, e.g. F2")
    p.set_defaults(fn=cmd_run)
    p = sub.add_parser("dry-run")
    p.add_argument("feed")
    p.add_argument("--run", required=True)
    p.add_argument("--scenarios")
    p.add_argument("--goal")
    p.add_argument("--plan", help="a plan JSON to start from instead of waking the planner")
    p.add_argument("--decision", default="stub", help="stub | agent | typesafe | direct:MODEL")
    p.add_argument("--budget-usd", type=float, default=0.1)
    p.set_defaults(fn=cmd_dry_run)
    p = sub.add_parser("wait")
    p.add_argument("dir")
    p.add_argument("--layer", required=True, choices=LAYERS)
    p.add_argument("--timeout", type=float, default=25)
    p.set_defaults(fn=cmd_wait)
    for name, fn in (("policy", cmd_policy), ("plan", cmd_plan)):
        p = sub.add_parser(name)
        p.add_argument("dir")
        p.add_argument("--set", required=True)
        p.add_argument("--answers", type=int)
        p.set_defaults(fn=fn)
    p = sub.add_parser("act")
    p.add_argument("dir")
    p.add_argument("--lease", type=int, required=True, help="the sight trigger number that owns input")
    side_args(p)
    p.add_argument("cmd")
    p.add_argument("args", nargs="*")
    p.set_defaults(fn=cmd_act)
    p = sub.add_parser("sight")
    p.add_argument("dir")
    p.add_argument("result", choices=["done", "failed"])
    p.add_argument("--answers", type=int)
    p.set_defaults(fn=cmd_sight)
    p = sub.add_parser("status")
    p.add_argument("dir")
    p.set_defaults(fn=cmd_status)
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
