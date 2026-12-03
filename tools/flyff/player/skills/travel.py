"""Travel: follow an A* route over the walkability grid when one is loaded, else straight 12 m legs with detours.
Replans on a stalled waypoint (learning that spot as blocked) or a hostile in the next legs; tells the brain only
when no route exists or the last step keeps failing."""

import math

from policy import avoided

STEP_M = 12.0
DETOURS = (45, -45, 90, -90)


def drive(eng, s, g):
    """Driver for {"do": "travel", "args": {"x", "z", "within"?}}."""
    a = g.get("args") or {}
    return walk(eng, s, g, a["x"], a["z"], a.get("within", 3))


def walk(eng, s, g, x, z, within):
    """One bounded step toward (x, z), as (name, cmd, args), or None when there or waiting on the brain."""
    if s.dist(x, z) <= within:
        return None
    if eng.grid is not None:
        return routed(eng, s, g, x, z, within)
    return straight(eng, s, g, x, z, within)


def waypoint(eng, s, x, z, turn=0):
    """The next point at most one step toward (x, z), turned by `turn` degrees, bent away from avoided monsters."""
    d = s.dist(x, z)
    if d <= STEP_M and not turn:
        return (round(x, 1), round(z, 1))
    px, pz = s.pos
    step = min(d, STEP_M)
    for extra in (0, 60, -60, 120, -120):
        ang = math.atan2(z - pz, x - px) + math.radians(turn + extra)
        wx, wz = px + math.cos(ang) * step, pz + math.sin(ang) * step
        if not any(avoided(eng.policy, m, s.level) and m.get("pos") and math.hypot(m["pos"]["x"] - wx, m["pos"]["z"] - wz) < 15
                   for m in s.movers):
            break
    return (round(wx, 1), round(wz, 1))


def straight(eng, s, g, x, z, within):
    w = eng.walk
    if w.get("target") != (x, z):
        w.clear()
        w.update(target=(x, z), stalls=0, from_d=None)
    d = s.dist(x, z)
    if w["from_d"] is not None and w["from_d"] - d < 1.0:
        w["stalls"] += 1
        if w["stalls"] > len(DETOURS) + 3:
            w["stalls"] = 0
            eng.need("walk_stall", g, to=[x, z], dist=round(d, 1))
            return None
    else:
        w["stalls"] = 0
    w["from_d"] = d
    turn = DETOURS[w["stalls"] - 1] if 0 < w["stalls"] <= len(DETOURS) else 0
    if "walkto" in eng.side.aids:
        return ("walk" if not turn else "detour", "walkto", waypoint(eng, s, x, z, turn) + (max(1, min(within, 3)),))
    return ("walk", "hold", ("w", 700))


def routed(eng, s, g, x, z, within):
    r, grid = eng.route, eng.grid
    hostile = [m for m in s.movers if m.get("pos") and (m.get("targeting") or avoided(eng.policy, m, s.level))]
    replan = r is None or r["goal"] != (x, z)
    if not replan and hostile:
        ahead = r["points"][r["i"]:r["i"] + 3]
        replan = any(math.hypot(m["pos"]["x"] - px, m["pos"]["z"] - pz) < 8 for m in hostile for px, pz in ahead)
        if replan:
            eng.stats["skills"]["route:hostile_replan"] += 1
    if not replan:
        px, pz = r["points"][r["i"]]
        d = s.dist(px, pz)
        if d < 2.0 and r["i"] < len(r["points"]) - 1:
            r.update(i=r["i"] + 1, best=None, stalls=0)
        elif r["best"] is not None and r["best"] - d < 0.7:
            r["stalls"] += 1
            if r["stalls"] >= 3:
                if r["i"] == len(r["points"]) - 1 and r["replans"] >= 2:
                    eng.route = None
                    eng.need("last_step_failed", g, to=[x, z])
                    return None
                sx, sz = s.pos
                grid.block(sx + (px - sx) / max(d, 1e-3) * 1.5, sz + (pz - sz) / max(d, 1e-3) * 1.5, 1.0)
                replan = True
                eng.stats["skills"]["route:stall_replan"] += 1
        else:
            r["best"] = d if r["best"] is None else min(r["best"], d)
    if replan:
        path = grid.path(s.pos, (x, z), s.level, hostile, reach=max(within, 1.0))
        if not path:
            eng.route = None
            eng.need("unreachable_goal" if grid.why == "goal_unreachable" else "no_path", g, to=[x, z], why=grid.why)
            return None
        replans = r["replans"] + 1 if r and r["goal"] == (x, z) else 0
        eng.route = r = {"goal": (x, z), "points": grid.waypoints(path) or [(x, z)], "i": 0, "best": None, "stalls": 0,
                         "replans": replans}
        eng.log("skill", "route", to=[x, z], waypoints=len(r["points"]), replans=replans)
    px, pz = r["points"][r["i"]]
    if "walkto" in eng.side.aids:
        return ("route", "walkto", (px, pz, 1))
    return ("route", "hold", ("w", 700))
