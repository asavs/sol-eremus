"""Fighting: keep attacking the target, switch when Jev is sure, and the hunt driver that picks the next monster."""

from policy import avoided

ATTACK_EVERY_S = 2.5
IDLE_NEED_S = 20


def attack_cmd(eng, m):
    """The side's attack aid on mover m, or a double click on its screen point, or None."""
    if "attack" in eng.side.aids and m.get("i") is not None:
        return ("attack", (m["i"],))
    if m.get("screen"):
        return ("double", tuple(int(c) for c in m["screen"][:2]))
    return None


def live_target(eng, s):
    """The mover under the current target, if it is alive and the policy still allows fighting it."""
    t = s.target
    if t.get("kind") != "mover" or (t.get("hp_pct") or 0) <= 0:
        return None
    key = "i" if t.get("i") is not None else "key"
    m = next((m for m in s.movers if m.get(key) == t.get(key)), None)
    return m if m and not avoided(eng.policy, m, s.level) else None


def tactic_switch(eng, s, g):
    """Jev names a different mover to attack, above its confidence threshold."""
    want = eng.verdict.get("switch")
    if not want or not g or g["do"] != "hunt" or eng.clock() - eng.last.get("attack", -99) < 1.0:
        return None
    m = next((m for m in s.movers if f"i:{m.get('i')}" == want), None)
    if not m or avoided(eng.policy, m, s.level) or m.get("i") == s.target.get("i"):
        return None
    cmd = attack_cmd(eng, m)
    if cmd:
        eng.last["attack"] = eng.clock()
    return cmd


def keep_attacking(eng, s, g):
    """Re-issue the attack on the live target every few seconds while hunting, if the player has stopped swinging."""
    m = live_target(eng, s)
    now = eng.clock()
    if not m or not g or g["do"] != "hunt" or s.motion == "attack" or now - eng.last.get("attack", -99) < ATTACK_EVERY_S:
        return None
    cmd = attack_cmd(eng, m)
    if cmd:
        eng.last["attack"] = now
    return cmd


def hunt(eng, s, g):
    """Driver for {"do": "hunt", "args": {"kind", "x"?, "z"?}}: engage the best allowed monster, else walk to the spawn,
    else after a while tell the brain there is nothing to fight."""
    a = g.get("args") or {}
    if live_target(eng, s):
        return None
    kinds = eng.policy.get("targets") or ([a["kind"]] if a.get("kind") else [])
    pool = [m for m in s.movers if (m.get("key") in kinds if kinds else m.get("level") is not None)
            and (m.get("hp_pct") or 0) > 0 and not avoided(eng.policy, m, s.level)]
    if pool:
        eng.idle_since = None
        m = min(pool, key=lambda m: (not m.get("targeting"), kinds.index(m["key"]) if m.get("key") in kinds else 99,
                                     s.dist(m["pos"]["x"], m["pos"]["z"])))
        cmd = attack_cmd(eng, m)
        return ("engage", *cmd) if cmd else None
    spot = [a["x"], a["z"]] if "x" in a else (eng.places.get(f"spawn:{a.get('kind')}") or [None])[:2]
    if spot[0] is not None and s.dist(*spot) > 20:
        return eng.skills.travel.walk(eng, s, g, spot[0], spot[1], 15)
    eng.idle_since = eng.idle_since or eng.clock()
    if eng.clock() - eng.idle_since > IDLE_NEED_S:
        eng.idle_since = None
        eng.need("no_target", g, kinds=kinds)
    return None
