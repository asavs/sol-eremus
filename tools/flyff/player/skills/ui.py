"""UI steps (talk to an NPC, pick a menu entry, buy, set a hotkey): walk to the spot, play the recorded inputs for the
step, and when there are none, or they did not work, ask the brain to do it by hand once while the recorder runs."""

import json
from pathlib import Path


def drive(eng, s, g):
    """Driver for {"do": "ui", "args": {"at"?: [x, z], "within"?, "replay"?: name}}."""
    a = g.get("args") or {}
    at = a.get("at")
    if at and s.dist(at[0], at[1]) > a.get("within", 4):
        return eng.skills.travel.walk(eng, s, g, at[0], at[1], a.get("within", 4) - 1)
    key = a.get("replay") or g["key"]
    path = eng.run.p(f"replays/{key}.json")
    if path.exists() and not g.get("_replayed"):
        g["_replayed"] = True
        play(eng, path)
        return ("replay", None, ())
    eng.need("replay_failed" if g.get("_replayed") else "unsolved_step", g, replay=key)
    return None


def play(eng, path):
    """Send a recorded replay's inputs with their recorded gaps."""
    for inp in json.loads(Path(path).read_text())["inputs"]:
        if inp.get("dt_ms"):
            eng.send("replay", "wait", inp["dt_ms"])
        eng.send("replay", inp["cmd"], *inp["args"])
