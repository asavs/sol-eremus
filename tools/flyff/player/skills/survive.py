"""Staying alive: death, eating, retreating, and stopping when a dialog opens mid-walk. Reflexes, checked every tick."""

import math

from goals import subgoal
from policy import avoided

EAT_COOLDOWN_S = 2.6
STEP_M = 12.0


def food_slot(eng, s):
    if eng.policy.get("food_key"):
        return eng.policy["food_key"]
    want = f"item:{eng.policy['food']}"
    return next((slot for slot, v in s.taskbar.items() if v == want), None)


def has_food(eng, s):
    return s.bag.get(eng.policy["food"], 0) if s.bag_known else 1


def hostiles(s):
    return [m for m in s.movers if m.get("targeting")]


def retreat_step(eng, s, hostile):
    """One step away from the chasers' centre, or toward policy.safe; a back-off on a side with no walkto."""
    if "walkto" not in eng.side.aids:
        return ("hold", ("s", 800))
    px, pz = s.pos
    if eng.policy.get("safe"):
        x, z = eng.policy["safe"][:2]
        d = s.dist(x, z) or 1
        k = min(1.0, STEP_M / d)
        return ("walkto", (round(px + (x - px) * k, 1), round(pz + (z - pz) * k, 1), 2))
    hx = sum(m["pos"]["x"] for m in hostile) / len(hostile)
    hz = sum(m["pos"]["z"] for m in hostile) / len(hostile)
    d = math.hypot(px - hx, pz - hz) or 1
    return ("walkto", (round(px + (px - hx) / d * STEP_M, 1), round(pz + (pz - hz) / d * STEP_M, 1), 1))


def death(eng, s, g):
    """Dead: put a revive step at the front; it is a ui step, so a recorded replay or the brain handles it."""
    if not s.dead:
        return None
    if eng.queue.items and eng.queue.items[0]["key"] == "revive":
        return None
    eng.queue.items.insert(0, subgoal("revive", "ui", {"alive": True}, replay="revive"))
    return (None, ())


def tactic_retreat(eng, s, g):
    """Jev says retreat now, above its threshold, and something is chasing."""
    hostile = hostiles(s)
    if hostile and eng.verdict.get("retreat"):
        return retreat_step(eng, s, hostile)
    return None


def eat(eng, s, g):
    """Eat from the food hotkey below eat_hp, or when Jev says so; respects the food cooldown."""
    slot, now = food_slot(eng, s), eng.clock()
    if not slot or not has_food(eng, s) or now - eng.last.get("eat", -99) < EAT_COOLDOWN_S:
        return None
    if s.hp_frac < eng.policy["eat_hp"] or eng.verdict.get("eat"):
        eng.last["eat"] = now
        return ("key", (slot,))
    return None


def flee(eng, s, g):
    """No food to eat and either HP below flee_hp, or swarm_flee or more chasers with HP below eat_hp."""
    hostile = hostiles(s)
    if not hostile or (food_slot(eng, s) and has_food(eng, s)):
        return None
    if s.hp_frac < eng.policy["flee_hp"] or (len(hostile) >= eng.policy["swarm_flee"] and s.hp_frac < eng.policy["eat_hp"]):
        return retreat_step(eng, s, hostile)
    return None


def halt_for_dialog(eng, s, g):
    """A dialog opened while walking or hunting: stop, and queue closing it as a ui step."""
    if eng.prev is not None and s.dialog_npc and not eng.prev.dialog_npc and g and g["do"] in ("travel", "hunt"):
        eng.queue.items.insert(0, subgoal(f"close:{s.dialog_npc}", "ui", {"dialog_npc": None}, replay="close_dialog"))
        return (None, ())
    return None


def avoid_check(eng, s, m):
    return avoided(eng.policy, m, s.level)
