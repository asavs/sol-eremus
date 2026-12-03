"""Sub-goals with the code checks that end them, and the standing obligations code keeps alive."""

KNOWN_WINDOWS = {"APP_STATUS1", "APP_NAVIGATOR", "APP_GUIDE", "APP_GUIDE_TEXT", "APP_WORLD", "APP_TASKBAR1024",
                 "APP_COMMUNICATION_CHAT", "APP_WORLD.m_wndMenuMover", "APP_DIALOG", "APP_DIALOG_EX", "APP_MESSENGER_EX", "APP_BUFF_STATUS"}

def holds(pred, s, base):
    """Evaluate a sub-goal's `until` predicate on a State. `base` holds values captured when the sub-goal began."""
    if not pred:
        return False
    for k, v in pred.items():
        if k == "buffs":
            ms = s.buff_ms
            if not s.buffs or (ms and min(ms.values()) < v):
                return False
        elif k == "bag":
            if any(s.bag.get(i, 0) < n for i, n in v.items()):
                return False
        elif k == "taskbar":
            if any(s.taskbar.get(slot) != want for slot, want in v.items()):
                return False
        elif k == "near":
            if s.dist(v[0], v[1]) > v[2]:
                return False
        elif k == "kills":
            if any(s.kills.get(m, 0) - base.get("kills", {}).get(m, 0) < n for m, n in v.items()):
                return False
        elif k == "level":
            if s.level < v:
                return False
        elif k == "quest_active":
            if v not in s.quests_active and v not in s.quests_completed:
                return False
        elif k == "quest_completed":
            if v not in s.quests_completed:
                return False
        elif k == "window_open":
            if v not in s.windows:
                return False
        elif k == "alive":
            if s.dead == bool(v):
                return False
        elif k == "dialog_npc":
            if s.dialog_npc != v:
                return False
        else:
            raise ValueError(f"unknown predicate {k}")
    return True


def subgoal(key, do, until=None, **args):
    """do: travel (x, z), hunt (kind, count, x?, z?), ui (at?: [x, z]), buffs (at: [x, z])."""
    return {"key": key, "do": do, "args": args, "until": until or {}}


def get_buffs(places, below_ms):
    at = places.get("buff")
    return subgoal("get_buffs", "ui", {"buffs": below_ms}, at=at, replay="get_buffs", obligation="buffs")


def restock(places, item, to):
    return subgoal(f"restock:{item}", "ui", {"bag": {item: to}}, at=places.get("food"), replay=f"restock:{item}",
                   obligation="food")


class Queue:
    """The planner's sub-goal list plus the standing obligations, which code re-inserts without a model call."""

    def __init__(self, places=None):
        self.places = places or {}
        self.plan, self.items, self.version, self.current_item = {}, [], 0, None
        self.obligations = set()
        self.base, self.started, self.attempts, self.suppressed = {}, None, {}, set()

    def load(self, plan, s):
        """A new plan from the planner: its sub-goals replace the queue, its obligations become standing."""
        self.plan, self.version = plan, plan.get("version", self.version + 1)
        self.obligations = set(plan.get("obligations") or [])
        self.items = [dict(g, until={k: v for k, v in (g.get("until") or {}).items() if k not in s.unreported()})
                      for g in plan.get("subgoals") or []]
        self.started, self.current_item, self.suppressed = None, None, set()

    def oblige(self, s, policy):
        """Insert get_buffs / restock at the front when a standing obligation lapses. Returns the inserted keys."""
        out = []
        keys = {g["key"] for g in self.items}
        keys |= self.suppressed
        if "buffs" in self.obligations and "get_buffs" not in keys:
            ms = s.buff_ms
            if not s.buffs or (ms and min(ms.values()) < policy["rebuff_below_ms"]):
                self.items.insert(0, get_buffs(self.places, policy["rebuff_below_ms"]))
                out.append("get_buffs")
        food = policy.get("food")
        if "food" in self.obligations and food and f"restock:{food}" not in keys and s.bag.get(food, 0) < policy["restock_below"]:
            self.items.insert(0 if not out else 1, restock(self.places, food, policy["restock_to"]))
            out.append(f"restock:{food}")
        return out

    def current(self, s):
        """The active sub-goal, dropping finished ones. Returns (subgoal, ended) where ended lists finished keys.

        Each sub-goal keeps the baseline taken when it first reached the front, so relative checks (kills) count
        from there and survive an obligation pre-empting it."""
        ended = []
        while self.items:
            g = self.items[0]
            g.setdefault("_base", {"kills": s.kills, "level": s.level})
            if not holds(g.get("until"), s, g["_base"]):
                break
            ended.append(self.items.pop(0)["key"])
        g = self.items[0] if self.items else None
        if g is not self.current_item:
            self.started, self.current_item = (s.t if g is not None else None), g
        self.base = g["_base"] if g is not None else {}
        return g, ended

    def complete(self, g):
        """End one sub-goal instance that has no code check, on sight's word."""
        self.items = [x for x in self.items if x is not g]

    def fail(self, key):
        """Drop a sub-goal the planner must look at again; it stays failed until a new plan arrives."""
        self.attempts[key] = self.attempts.get(key, 0) + 1
        self.items = [g for g in self.items if g["key"] != key]
        self.suppressed.add(key)
