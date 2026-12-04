"""Trace records, predicates and match rules shared by the parity runner and scorer.

The format is handoffs/parity/trace-schema.md revision 3 (kaigen.parity.trace.v1): JSON Lines with a
header, state snapshots, events and input echoes, holding ids, symbols and numbers only.
"""

import hashlib
import json
import math
import re

SCHEMA = "kaigen.parity.trace.v1"

# Section 3.0: the original side cannot capture these, so no check on them is ever scored.
ORIGINAL_UNCAPTURED = ["player.exp_pct", "player.attack_range", "player.defense", "player.path", "skills.usable",
                       "taskbar.action_points", "bank.penya", "shop.prices", "dialog.offered_quests",
                       "guide.model_clip", "sound.played", "drops.count"]
# Kaigen state its telemetry does not report yet. These are written as null and listed in the header, and
# the scorer reports a check on them as unscored on the Kaigen side rather than passing it.
KAIGEN_UNWIRED = ["taskbar.action_slot", "target",
                  "spawn.live", "kills", "drops", "damage_dealt", "damage_taken"]

MISSING = object()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def read_trace(path):
    with open(path, encoding="utf-8") as f:
        return [json.loads(line) for line in f if line.strip()]


def _split(path):
    parts = []
    for name, key in re.findall(r"([^.\[\]]+)|\[([^\]]+)\]", path):
        parts.append(name or key)
    return parts


def get(record, path):
    """The value at a dotted path such as inventory.bag[II_X], or MISSING. Flat keys like quests.active win."""
    if record is None:
        return MISSING
    if path in record:
        return record[path]
    parts = _split(path)
    for i in range(len(parts), 0, -1):
        flat = ".".join(parts[:i])
        if flat in record and i > 1:
            value = record[flat]
            rest = parts[i:]
            break
    else:
        value, rest = record, parts
    for part in rest:
        if isinstance(value, dict) and part in value:
            value = value[part]
        elif isinstance(value, list) and part.isdigit() and int(part) < len(value):
            value = value[int(part)]
        else:
            return MISSING
    return value


def covered(path, uncaptured):
    """True when a header's uncaptured list names the path or one of its parents."""
    base = re.sub(r"\[.*", "", path)
    return any(base == u or base.startswith(u + ".") for u in uncaptured)


# ---------- snapshot -> trace state (Kaigen side) ----------

def state_from_snapshot(snap, checkpoint=False):
    """A section 3 state record from one parity snapshot of the engine (without rec/t_ms/seq/side)."""
    player = dict(snap["player"])
    player["exp_pct"] = None
    guide = dict(snap["guide"])
    guide["model_clip"] = None
    windows = snap["windows"]
    dialog = dict(snap["dialog"])
    quests = snap.get("quests") or {"quests": {}, "completed": []}
    # a completed quest reads as state "completed" with no kill counters, as the original traces write it
    states = dict(quests["quests"], **{c: {"state": "completed", "kills": None} for c in quests["completed"]})
    return {
        "checkpoint": checkpoint,
        "player": player,
        "inventory": snap.get("inventory", {"bag": {}, "slots": []}),
        "equipment": snap["equipment"]["parts"] if "equipment" in snap else None,
        "equipment_hitpoint": snap["equipment"]["hitpoint"] if "equipment" in snap else None,
        "bank": {"items": snap["bank"]["items"], "penya": snap["bank"]["penya"]} if "bank" in snap else
                {"items": {}, "penya": None},
        "skills": snap.get("skills"),
        "skills.usable": None,
        "taskbar": {"slots": (snap.get("taskbar") or {}).get("slots"), "action_slot": None, "action_points": None},
        "quests": states,
        "quests.active": sorted(quests["quests"]),
        "quests.completed": sorted(quests["completed"]),
        "target": None,
        "spawn": {"live": None},
        "kills": None,
        "drops": None,
        "damage_dealt": None,
        "damage_dealt_flags": None,
        "damage_taken": None,
        "damage_taken_flags": None,
        "windows": {"open": sorted(windows["open"]), "focus": windows.get("focus"), "rects": windows.get("rects", {})},
        "npc": {"menu_items": dialog.pop("menu_items"), "nearby": sorted(dialog.pop("present"))},
        "dialog": {"npc": dialog["npc"], "say_ids": dialog["say_ids"], "speak_ids": dialog["speak_ids"],
                   "offered_quests": None, "keys_shown": dialog["keys_shown"]},
        "shop": {"npc": snap["shop"]["npc"], "tabs": snap["shop"]["tabs"], "prices": snap.get("shop_prices")}
                if "shop" in snap else {"npc": None, "tabs": {}, "prices": None},
        "guide": guide,
        "sound": {"played": None},
    }


def events_between(before, after):
    """The section 3.8 events one snapshot implies over the previous one: windows, menus, dialog lines, guide."""
    if before is None:
        return []
    out = []
    was, now = set(before["windows"]["open"]), set(after["windows"]["open"])
    out += [("window_close", {"app": a}) for a in sorted(was - now)]
    out += [("window_open", {"app": a}) for a in sorted(now - was)]
    if after["windows"].get("menu_mover") and not before["windows"].get("menu_mover"):
        out.append(("menu_open", {"items": after["dialog"]["menu_items"]}))
    bd, ad = before["dialog"], after["dialog"]
    fresh = ad["npc"] != bd["npc"] or len(ad["say_ids"]) < len(bd["say_ids"]) or len(ad["speak_ids"]) < len(bd["speak_ids"])
    for kind, key in (("say", "say_ids"), ("speak", "speak_ids")):
        old = 0 if fresh else len(bd[key])
        out += [("dialog_say", {"id": i, "kind": kind, "npc": ad["npc"]}) for i in ad[key][old:]]
    if after["guide"]["sequence"] != before["guide"]["sequence"]:
        out.append(("guide_sequence", {"from": before["guide"]["sequence"], "to": after["guide"]["sequence"]}))
    if after["guide"]["tutorial_level"] != before["guide"]["tutorial_level"]:
        out.append(("guide_tutorial_level", {"to": after["guide"]["tutorial_level"]}))
    if after["player"]["level"] > before["player"]["level"]:
        out.append(("level_up", {"level": after["player"]["level"]}))
    stats = ("str", "sta", "dex", "int")
    spent = {k: after["player"]["stats"][k] - before["player"]["stats"][k] for k in stats}
    if any(spent.values()) and after["player"]["stats"]["remain_gp"] < before["player"]["stats"]["remain_gp"]:
        out.append(("modify_status", spent))
    if after["player"]["penya"] != before["player"]["penya"]:
        out.append(("penya", {"delta": after["player"]["penya"] - before["player"]["penya"]}))
    seen = max((e[0] for e in before.get("item_events", [])), default=0)
    out += [(name, {"item": item, "count": count}) for seq, name, item, count in after.get("item_events", [])
            if seq > seen and name != "penya"]
    return out


# ---------- predicates (wait_until, only_if, repeat_until, preconditions) ----------

def window_open(snap, name):
    if name == "APP_WORLD.m_wndMenuMover":
        return bool(snap["windows"].get("menu_mover"))
    return name in snap["windows"]["open"]


def predicate(snap, text):
    """Evaluate a scenarios.json predicate on a snapshot; None when the predicate is not understood."""
    if snap is None:
        return False
    text = text.strip()
    if " and " in text:
        parts = [predicate(snap, p) for p in text.split(" and ")]
        return None if None in parts else all(parts)
    if text.startswith("not "):
        inner = predicate(snap, text[4:])
        return None if inner is None else not inner
    if text == "world_entered":
        return True
    if text == "no next-page link":
        return "dialog_next" not in snap.get("ui", {})
    m = re.fullmatch(r"window_open:(\S+)", text)
    if m:
        return window_open(snap, m.group(1))
    m = re.fullmatch(r"([\w.\[\]]+)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", text)
    if m:
        value = get(snap, m.group(1))
        if value is MISSING or value is None:
            return False
        return {"==": value == int(m.group(3)), "!=": value != int(m.group(3)), ">=": value >= int(m.group(3)),
                "<=": value <= int(m.group(3)), ">": value > int(m.group(3)), "<": value < int(m.group(3))}[m.group(2)]
    return None


def precondition(state, cond):
    """(met, detail) for one precondition on a trace state; met is None for preconditions with no concrete value."""
    field, op, value = cond.get("field"), cond.get("op"), cond.get("value")
    if field is None or not field.startswith(("player.", "guide.", "quests.", "windows.", "inventory.")):
        return None, None
    if isinstance(value, str) and not field.endswith(("job", "motion")):
        return None, None
    actual = get(state, field)
    if op == "eq":
        return actual == value, f"{field} {_short(actual)}, needs {_short(value)}"
    if op == "within":
        pos = get(state, "player.pos")
        if not isinstance(pos, dict):
            return False, f"{field} missing"
        d = math.hypot(pos["x"] - value["x"], pos["z"] - value["z"])
        return d <= value["r_m"], f"{field} {d:.1f} m from ({value['x']},{value['z']}), needs <= {value['r_m']}"
    return None, None


def _short(value):
    text = json.dumps(value, sort_keys=True) if value is not MISSING else "absent"
    return text if len(text) <= 80 else text[:77] + "..."
