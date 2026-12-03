"""The one written interface between the player and a game side: the state feed and the action set.

A side answers `state` with {"state": <trace-schema section 3 record>, "movers": [...], "events": [...]}.
movers: {"key": "MI_*", "level": int|None, "pos": {"x","z"}, "hp_pct": int, "screen": [x, y]|None, "targeting": bool}.
events: trace-schema events since the previous `state` call ({"event": "kill"|"hit"|"level_up"|..., "args": {...}}).
"""

import json
import math
import subprocess
import time
import urllib.request

CORE = ("begin", "end", "look", "state", "click", "double", "drag", "key", "hold", "type", "wait")
AIDS = ("walkto", "attack", "replay")
INPUTS = ("click", "double", "drag", "key", "hold", "type", "wait")


class State:
    """A read-only view over one state reply; missing fields read as empty, never raise."""

    def __init__(self, raw, t=None):
        self.raw = raw or {}
        self.t = time.monotonic() if t is None else t
        self.s = self.raw.get("state") or {}
        self.p = self.s.get("player") or {}
        self.movers = self.raw.get("movers") or []
        self.events = self.raw.get("events") or []

    def _n(self, key, default=0):
        v = self.p.get(key)
        return default if v is None else v

    @property
    def hp(self):
        return self._n("hp")

    @property
    def hp_frac(self):
        return self.hp / max(1, self._n("hp_max", self.hp or 1))

    @property
    def level(self):
        return self._n("level", 1)

    @property
    def dead(self):
        return bool(self.p.get("dead")) or self.p.get("motion") == "die"

    @property
    def pos(self):
        p = self.p.get("pos") or {}
        return (p.get("x") or 0.0, p.get("z") or 0.0)

    @property
    def motion(self):
        return self.p.get("motion")

    @property
    def buffs(self):
        return list(self.p.get("buffs") or [])

    @property
    def buff_ms(self):
        return dict(self.p.get("buff_remaining_ms") or {})

    @property
    def bag(self):
        return dict((self.s.get("inventory") or {}).get("bag") or {})

    def unreported(self):
        """Predicate kinds this side's state does not report, so a check on them could never pass."""
        out = set()
        if (self.s.get("taskbar") or {}).get("slots") is None or not self.taskbar:
            out.add("taskbar")
        if not self.bag_known:
            out.add("bag")
        if "buffs" not in self.p and "buff_remaining_ms" not in self.p:
            out.add("buffs")
        if self.s.get("kills") is None:
            out.add("kills")
        return out

    @property
    def bag_known(self):
        return (self.s.get("inventory") or {}).get("bag") is not None

    @property
    def taskbar(self):
        return dict((self.s.get("taskbar") or {}).get("slots") or {})

    @property
    def target(self):
        return self.s.get("target") or {"kind": "none"}

    @property
    def windows(self):
        return list((self.s.get("windows") or {}).get("open") or [])

    @property
    def dialog_npc(self):
        return (self.s.get("dialog") or {}).get("npc")

    @property
    def kills(self):
        return dict(self.s.get("kills") or {})

    @property
    def quests_active(self):
        return list(self.s.get("quests.active") or (self.s.get("quests") or {}).get("active") or [])

    @property
    def quests_completed(self):
        return list(self.s.get("quests.completed") or (self.s.get("quests") or {}).get("completed") or [])

    def dist(self, x, z):
        px, pz = self.pos
        return math.hypot(x - px, z - pz)

    def brief(self):
        """The compact text a model layer reads; ids and numbers only."""
        return {"pos": [round(c, 1) for c in self.pos], "level": self.level, "hp": self.hp,
                "hp_max": self.p.get("hp_max"), "dead": self.dead, "motion": self.motion, "buffs": self.buff_ms or self.buffs,
                "bag": self.bag, "taskbar": {k: v for k, v in self.taskbar.items() if v}, "target": self.target,
                "windows": self.windows, "dialog_npc": self.dialog_npc, "kills": self.kills,
                "quests_active": self.quests_active,
                "movers": [{k: m.get(k) for k in ("key", "level", "hp_pct", "targeting")} | {"dist": round(self.dist(m["pos"]["x"], m["pos"]["z"]), 1)}
                           for m in self.movers if m.get("pos")][:12]}


def hud_state(hud):
    """A partial state from the `hud` every pilot action returns, for sides without a `state` command."""
    x, z = (hud.get("pos") or [0, 0])[:2]
    return {"state": {"player": {"pos": {"x": x, "z": z}, "level": hud.get("level"), "hp": hud.get("hp"),
                                 "penya": hud.get("penya"), "motion": hud.get("motion")},
                      "windows": {"open": hud.get("windows") or []}, "dialog": {"npc": hud.get("dialog_npc")}}}


class Side:
    """A game side: one call per command, JSON back. Subclasses only move bytes."""

    name = "side"

    def __init__(self, aids=(), names=None):
        self.aids = set(aids)
        self.names = names or {}

    def send(self, cmd, args):
        raise NotImplementedError

    def call(self, cmd, *args):
        if cmd not in CORE and cmd not in self.aids:
            raise ValueError(f"{self.name} has no {cmd}")
        return self.send(self.names.get(cmd, cmd), [str(a) for a in args])

    def state(self):
        reply = self.call("state")
        if "error" in reply:
            raise RuntimeError(f"{self.name} state failed: {reply['error']}")
        if "state" not in reply and "hud" in reply:
            reply = hud_state(reply["hud"])
        return State(reply)


class HttpSide(Side):
    """A pilot server taking POST {"cmd", "args"} (SOER-2's pilot.py)."""

    def __init__(self, port, host="127.0.0.1", **kw):
        super().__init__(**kw)
        self.url, self.name = f"http://{host}:{port}/", f"http:{port}"

    def send(self, cmd, args):
        body = json.dumps({"cmd": cmd, "args": args}).encode()
        req = urllib.request.Request(self.url, body, {"Content-Type": "application/json"})
        return json.loads(urllib.request.urlopen(req, timeout=600).read().decode())


class CliSide(Side):
    """A pilot reached by running a command line per call, printing JSON (`prefix + [cmd, *args]`)."""

    def __init__(self, prefix, **kw):
        super().__init__(**kw)
        self.prefix, self.name = list(prefix), "cli"

    def send(self, cmd, args):
        out = subprocess.run(self.prefix + [cmd] + args, capture_output=True, text=True, timeout=600)
        return json.loads(out.stdout.strip().splitlines()[-1]) if out.stdout.strip() else {"error": out.stderr[-400:]}


class FeedSide(Side):
    """Dry run: plays a recorded state feed, records every action, attaches no game.

    Each `state` call returns the next feed entry; the last one repeats. A feed is a list of state replies,
    or a trace-schema JSONL path whose state records (and events between them) become replies.
    """

    name = "feed"

    def __init__(self, feed, aids=AIDS):
        super().__init__(aids=aids)
        self.feed = load_feed(feed) if isinstance(feed, str) else list(feed)
        self.i, self.sent = 0, []

    def send(self, cmd, args):
        if cmd == "state":
            reply = self.feed[min(self.i, len(self.feed) - 1)]
            self.i += 1
            return reply
        self.sent.append((cmd, args))
        return {"ok": True}

    @property
    def done(self):
        return self.i >= len(self.feed)


def load_feed(path, every_ms=250):
    """State replies from a trace JSONL, resampled to one per `every_ms`, events attached to the next reply."""
    out, events, last, prev = [], [], -every_ms, None
    for line in open(path):
        r = json.loads(line)
        if r.get("rec") == "event" and r.get("event") != "input":
            events.append({"event": r.get("event"), "args": r.get("args")})
        elif r.get("rec") == "state":
            prev = {k: v for k, v in r.items() if k not in ("rec", "seq", "side")}
            if r["t_ms"] - last >= every_ms or events:
                out.append({"state": prev, "movers": movers_from_target(prev), "events": events})
                events, last = [], r["t_ms"]
    if prev is not None and events:
        out.append({"state": prev, "movers": movers_from_target(prev), "events": events})
    return out


def movers_from_target(s):
    """Traces hold no mover list; the current target stands in for one so dry runs can fight."""
    t = s.get("target") or {}
    if t.get("kind") != "mover":
        return []
    p = (s.get("player") or {}).get("pos") or {}
    return [{"key": t.get("key"), "level": None, "pos": {"x": (p.get("x") or 0) + 2, "z": p.get("z") or 0},
             "hp_pct": t.get("hp_pct"), "screen": [512, 400], "targeting": True}]


def kaigen_state(r, names=None):
    """SOER-2's `state` reply (feat/pilot-state) in the common shape. Mover ids map through `names` when given."""
    names = names or {}
    key = lambda i: names.get(str(i), f"id:{i}")
    p = dict(r.get("player") or {})
    if isinstance(p.get("pos"), (list, tuple)):
        p["pos"] = {"x": p["pos"][0], "z": p["pos"][-1]}
    t = r.get("target") or {}
    target = {"kind": t.get("kind") or "none", "key": key(t["id"]) if t.get("id") is not None else t.get("key"),
              "hp_pct": t.get("hp_pct"), "i": t.get("i")}
    movers = [{"key": key(m.get("id")), "i": m.get("i"), "level": m.get("level"), "pos": {"x": m.get("x"), "z": m.get("z")},
               "hp_pct": m.get("hp_pct"), "targeting": bool(m.get("chasing")),
               "screen": None if list(m.get("screen") or [-1, -1]) == [-1, -1] else m.get("screen")}
              for m in r.get("movers") or []]
    kills = {key(k): v for k, v in (r.get("kills") or {}).items()} if isinstance(r.get("kills"), dict) else {}
    tb = r.get("taskbar") or {}
    q = r.get("quests") or {}
    inv = r.get("inventory")
    state = {"player": p, "target": target, "kills": kills, "inventory": {"bag": inv.get("bag", inv) if isinstance(inv, dict) else None},
             "taskbar": tb if "slots" in tb else {"slots": tb}, "windows": r.get("windows") or {}, "dialog": r.get("dialog") or {},
             "quests.active": q.get("active") or sorted(q.get("quests") or {}), "quests.completed": q.get("completed") or [],
             "skills": r.get("skills"), "npcs": r.get("npcs") or []}
    return {"state": state, "movers": movers, "events": r.get("events") or []}


class KaigenSide(HttpSide):
    """SOER-2's pilot.py: HTTP, with the `walkto`/`attack` aids from feat/pilot-state when present."""

    def __init__(self, port, names=None, aids=("walkto", "attack", "replay"), **kw):
        super().__init__(port, aids=aids, **kw)
        self.mover_names = names or {}
        self.kills, self.last_target = {}, None

    def state(self):
        r = self.call("state")
        if "error" in r:
            raise RuntimeError(f"pilot state failed: {r['error']} (pilot.py needs the state command from sol-eremus#8)")
        if "player" not in r:
            return State(hud_state(r["hud"]) if "hud" in r else r)
        out = kaigen_state(r, self.mover_names)
        if not isinstance(r.get("kills"), dict):
            for e in out["events"]:
                if e.get("event") == "kill" and self.last_target:
                    self.kills[self.last_target] = self.kills.get(self.last_target, 0) + int(e.get("count") or 1)
            out["state"]["kills"] = dict(self.kills)
        tk = out["state"]["target"].get("key")
        if tk:
            self.last_target = tk
        return State(out)
