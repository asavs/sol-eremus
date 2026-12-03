"""Play the parity scenarios against the Kaigen web build with ordinary input and write traces.

Each scenario in handoffs/parity/scenarios.json is played in order on one session the way the
original harness played it: mouse clicks on what the screen shows, key presses and holds, and
ground clicks for walks. The engine's "Flaris: parity" lines (src/flyff/parity.h) say what is on
screen and where, which is all the runner reads; nothing is injected into the game. Every scenario
writes <id>.kaigen.<run>.trace.jsonl in the trace-schema.md format, with screenshots beside it.

Usage: python3 tools/flyff/parity/runner.py URL SCENARIOS_JSON OUTPUT_DIR --build COMMIT
           [--phase info_pang --phase town ...] [--only ID ...] [--from ID]
"""

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time
import uuid
from pathlib import Path

from playwright.sync_api import sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

PARITY = re.compile(r"Flaris: parity (\w+)(?: (.*))?$")
KEYS = {"VK_ESCAPE": "Escape", "VK_RETURN": "Enter", "VK_BACK": "Backspace", "VK_SPACE": "Space",
        "VK_LEFT": "ArrowLeft", "VK_RIGHT": "ArrowRight", "VK_UP": "ArrowUp", "VK_DOWN": "ArrowDown",
        "VK_PRIOR": "PageUp", "VK_NEXT": "PageDown"}
# The headless build runs near one frame a second, so a press has to outlast a frame to be seen.
CLICK_HOLD_MS, KEY_HOLD_MS = 1200, 1500
TIMEOUT_SCALE, MIN_TIMEOUT_MS = 5, 15000
GPU = {"swiftshader": ["--enable-features=Vulkan", "--use-vulkan=swiftshader", "--use-angle=swiftshader",
                       "--enable-unsafe-swiftshader"],
       "metal": ["--headless=new", "--enable-features=Vulkan,WebGPU", "--use-angle=metal"]}


def selected(scenarios, phases, only, start):
    out = sorted((s for s in scenarios if s["phase"] in phases or s["id"] in only or not (phases or only)),
                 key=lambda s: s["order"])
    if start:
        out = out[next(i for i, s in enumerate(out) if s["id"] == start):]
    return out


def centre(rect):
    return rect[0] + rect[2] / 2, rect[1] + rect[3] / 2


def wrap(deg):
    return (deg + 180) % 360 - 180


def project(snap, x, y, z):
    """Screen point of a server-frame world point from the engine's column-major view-projection, or None."""
    m, (w, h) = snap["ui"]["view_proj"], snap["ui"]["size"]
    gx, gy, gz = x, y, -z
    cx = m[0] * gx + m[4] * gy + m[8] * gz + m[12]
    cy = m[1] * gx + m[5] * gy + m[9] * gz + m[13]
    cw = m[3] * gx + m[7] * gy + m[11] * gz + m[15]
    if cw <= 0.01:
        return None
    return (cx / cw * 0.5 + 0.5) * w, (0.5 - cy / cw * 0.5) * h


def clickable(snap, point):
    """True when a screen point is open ground: inside the view, off the HUD, windows and NPCs."""
    if point is None:
        return False
    x, y = point
    w, h = snap["ui"]["size"]
    if not (40 < x < w - 40 and 130 < y < h - 70):
        return False
    rects = list(snap["windows"].get("rects", {}).values()) + [n["rect"] for n in snap["npcs"]]
    if snap["guide"]["text_visible"]:
        rects.append([w - 420, h - 360, 420, 360])
    return not any(r[0] - 6 <= x <= r[0] + r[2] + 6 and r[1] - 6 <= y <= r[1] + r[3] + 6 for r in rects)


class Game:
    """The browser page and the snapshots the engine reports, newest last."""

    def __init__(self, page):
        self.page = page
        self.snaps, self.part, self.bad = [], {}, 0
        self.listener = None
        self.offset = (0, 0)
        page.on("console", self._console)

    def _console(self, msg):
        for line in msg.text.split("\n"):
            m = PARITY.search(line)
            if not m:
                continue
            section, body = m.groups()
            if section == "end":
                snap, self.part = self.part, {}
                if {"player", "guide", "windows", "dialog", "ui", "npcs"} <= snap.keys():
                    snap["_t"] = time.monotonic()
                    self.snaps.append(snap)
                    if self.listener:
                        self.listener(snap)
                continue
            try:
                self.part[section] = json.loads(body)
            except (TypeError, ValueError):
                self.bad += 1

    def pump(self, ms):
        self.page.wait_for_timeout(max(1, int(ms)))

    def latest(self):
        return self.snaps[-1] if self.snaps else None

    def fresh(self, timeout=30):
        """The first snapshot reported after now."""
        n, deadline = len(self.snaps), time.monotonic() + timeout
        while len(self.snaps) <= n:
            if time.monotonic() > deadline:
                raise RuntimeError("the engine stopped reporting parity snapshots")
            self.pump(200)
        return self.snaps[-1]

    def until(self, test, timeout_ms):
        deadline = time.monotonic() + timeout_ms / 1000
        while True:
            snap = self.fresh()
            if test(snap):
                return True
            if time.monotonic() > deadline:
                return False

    def double_click(self, x, y, button="left"):
        """Two presses inside the client's 500 ms double-click time (CWndBase::OnLButtonDblClk)."""
        ox, oy = self.offset
        self.page.mouse.move(ox + x, oy + y)
        self.pump(300)
        for _ in range(2):
            self.page.mouse.down(button=button)
            self.pump(60)
            self.page.mouse.up(button=button)
            self.pump(60)
        self.pump(300)

    def click(self, x, y, button="left", hold=CLICK_HOLD_MS):
        ox, oy = self.offset
        self.page.mouse.move(ox + x, oy + y)
        self.pump(300)
        self.page.mouse.down(button=button)
        self.pump(hold)
        self.page.mouse.up(button=button)
        self.pump(300)

    def turn(self, degrees):
        """Right-drag the camera: the engine turns the yaw 0.005 rad per pixel against the drag."""
        px = max(-300, min(300, int(-math.radians(degrees) / 0.005)))
        ox, oy = self.offset
        self.page.mouse.move(ox + 512, oy + 300)
        self.pump(200)
        self.page.mouse.down(button="right")
        self.pump(CLICK_HOLD_MS)
        self.page.mouse.move(ox + 512 + px, oy + 300, steps=10)
        self.pump(CLICK_HOLD_MS)
        self.page.mouse.up(button="right")
        self.pump(300)

    def face(self, yaw, tolerance=6):
        """Turn the camera to a world yaw in degrees (FlyFF angle: 0 faces south, 90 east)."""
        for _ in range(8):
            err = wrap(yaw - self.fresh()["ui"]["camera"][0])
            if abs(err) <= tolerance:
                return True
            self.turn(err)
        return abs(wrap(yaw - self.fresh()["ui"]["camera"][0])) <= tolerance


class Trace:
    def __init__(self, path, header):
        self.file = open(path, "w", encoding="ascii")
        self.seq, self.t0, self.prev = 0, time.monotonic(), None
        self._write(dict(header, rec="header"), t=0)

    def now(self):
        return int((time.monotonic() - self.t0) * 1000)

    def _write(self, rec, t=None):
        rec.update(seq=self.seq, side="kaigen", t_ms=self.now() if t is None else t)
        self.seq += 1
        self.file.write(json.dumps(rec, sort_keys=True) + "\n")
        self.file.flush()

    def snapshot(self, snap, checkpoint=False):
        for name, args in common.events_between(self.prev, snap):
            self._write({"rec": "event", "event": name, "args": args})
        self.prev = snap
        self._write(dict(common.state_from_snapshot(snap, checkpoint), rec="state"))

    def event(self, name, args):
        self._write({"rec": "event", "event": name, "args": args})

    def input(self, step, inp, **extra):
        rec = {"rec": "input", "step": step, "action": inp["action"], "target": inp.get("target"),
               "key": inp.get("key"), "button": inp.get("button"), "x": None, "y": None}
        rec.update(extra)
        self._write(rec)
        self.event("input", {"action": inp["action"], "step": step})

    def close(self):
        self.file.close()


class Runner:
    def __init__(self, game, trace, shots, scenario, router=None):
        self.game, self.trace, self.shots, self.scenario, self.router = game, trace, shots, scenario, router
        self.ended = "completed"

    # ---------- target resolution ----------

    def resolve(self, target, snap):
        """(x, y) on the canvas for a target, or (None, reason)."""
        ui, kind, _, name = snap["ui"], *target.partition(":")
        if target in snap.get("targets", {}):
            return centre(snap["targets"][target])
        if kind in ("inventory_item", "shop_item", "bank_item"):
            return None, "not_found"
        if kind == "control":
            app, _, control = name.partition(".")
            if app == "APP_GUIDE_TEXT" and control == "WIDC_NEXT":
                return centre(ui["guide_next"]) if "guide_next" in ui else (None, "not_present")
            if app == "APP_DIALOG":
                if "dialog_close" not in ui:
                    return None, "window_absent"
                if control == "next_link":
                    return centre(ui["dialog_next"]) if "dialog_next" in ui else (None, "not_present")
                if control.startswith("keyword:"):
                    key = control.split(":", 1)[1]
                    return centre(ui["dialog_keys"][key]) if key in ui.get("dialog_keys", {}) else (None, "not_present")
                answer = {"quest_accept": "QUEST_BEGIN_YES", "quest_complete": "QUEST_END_COMPLETE"}.get(control)
                if answer:
                    rects = ui.get("dialog_answers", {})
                    return centre(rects[answer]) if answer in rects else (None, "not_present")
                if control.startswith("quest_link:"):
                    quest = control.split(":", 1)[1]
                    rects = ui.get("dialog_quests", {})
                    return centre(rects[quest]) if quest in rects else (None, "not_present")
                return None, "not_present"
            if app == "APP_TASKBAR" and control == "menu_button":
                return centre(ui["start_button"])
            if control == "WTBID_CLOSE":
                return centre(ui["close"][app]) if app in ui.get("close", {}) else (None, "window_absent")
            if name in ui.get("controls", {}):
                return centre(ui["controls"][name])
            if app not in snap["windows"]["open"]:
                return None, "window_absent"
            return None, "not_found"
        if kind == "menu":
            rows = ui.get("start_rows" if name.startswith("APP_") else "menu_rows")
            if rows is None:
                return None, "window_absent"
            return centre(rows[name]) if name in rows else (None, "menu_item_absent")
        if kind == "npc":
            for npc in snap["npcs"]:
                x, y, w, h = npc["rect"]
                if npc["key"] == name and 0 < w < 400 and x >= 0 and y >= 0 and x + w < ui["size"][0] and y + h < ui["size"][1] - 40:
                    return x + w / 2, y + h / 2
            return None, "not_found"
        return None, "not_found"

    def npc_spot(self, name):
        for inp in self.scenario["inputs"]:
            if inp.get("target") == "npc:" + name and "x" in inp:
                return inp["x"], inp["z"]
        npc = self.scenario.get("npc") or {}
        if npc.get("character") == name:
            return npc["pos"][0], npc["pos"][2]
        return None

    def aim(self, target):
        """Resolve a target, turning toward an NPC that is off screen, and waiting out the dialog's key timer."""
        snap = self.game.fresh()
        if target.startswith("control:APP_DIALOG."):
            self.game.until(lambda s: s["ui"].get("dialog_ready", True), 5000 * TIMEOUT_SCALE)
            snap = self.game.latest()
        point = self.resolve(target, snap)
        if point[0] is None and target.startswith("npc:"):
            spot = self.npc_spot(target[4:])
            if spot:
                p = snap["player"]["pos"]
                self.game.face(math.degrees(math.atan2(spot[0] - p["x"], -(spot[1] - p["z"]))))
                point = self.resolve(target, self.game.fresh())
        return point

    # ---------- actions ----------

    def route(self, tx, tz, stop):
        """Corner waypoints around static collision from route.c, or the target alone when there is no router."""
        if not self.router:
            return [(tx, tz)]
        p = self.game.fresh()["player"]["pos"]
        out = []
        for clearance in ("0.6", "0.3", "0"):
            try:
                out = subprocess.run([self.router, str(p["x"]), str(p["z"]), str(tx), str(tz), str(stop * 0.8)],
                                     capture_output=True, text=True, timeout=120,
                                     env=dict(os.environ, ROUTE_CLEARANCE=clearance)).stdout.split()
            except subprocess.TimeoutExpired:
                out = []
            if out and out[0] != "no":
                break
        if not out or out[0] == "no":
            return [(tx, tz)]
        points = [(float(out[i]), float(out[i + 1])) for i in range(0, len(out), 2)][:-1] + [(tx, tz)]
        # legs of at most 8 m, so a few degrees of camera error cannot carry the run into a fence post
        legs, (px, pz) = [], (p["x"], p["z"])
        for x, z in points:
            n = max(1, math.ceil(math.hypot(x - px, z - pz) / 8))
            legs += [(px + (x - px) * k / n, pz + (z - pz) * k / n) for k in range(1, n + 1)]
            px, pz = x, z
        return legs

    def walk_to(self, step, inp):
        """Get within stop_within_m of (x, z) along corners that clear the town's walls and fences. The scenario
        names ground clicks, but the terrain pick lands off target next to fences, so each straight leg is run
        with W along the camera yaw instead and ground clicks are the fallback. The walk only positions the
        player; no check scores its path."""
        tx, tz, stop = inp["x"], inp["z"], inp.get("stop_within_m", 3.0)
        self.clear_view(step, "which covers the ground the walk clicks")
        points = self.route(tx, tz, stop)
        self.trace.input(step, inp, resolved=[tx, tz],
                         harness="W along route " + " ".join(f"{x:.1f},{z:.1f}" for x, z in points))
        deadline = time.monotonic() + 900
        for i, (x, z) in enumerate(points):
            last = i == len(points) - 1
            reach = stop * 0.8 if last else 1.0
            if not self.run_along(x, z, reach, deadline) and \
                    not self.approach(step, inp, x, z, stop if last else 1.5, deadline):
                if time.monotonic() > deadline:
                    self.ended = "deadline"
                    return False
                if last:
                    self.ended = "blocked" if self.ended == "completed" else self.ended
                    return False
        return True

    def run_along(self, tx, tz, reach, deadline):
        """Face (x, z) and hold W until within reach; True on arrival, False when the run stalls."""
        def left(snap):
            p = snap["player"]["pos"]
            return math.hypot(tx - p["x"], tz - p["z"]), math.degrees(math.atan2(tx - p["x"], -(tz - p["z"])))
        for _ in range(6):
            distance, heading = left(self.game.fresh())
            if distance <= reach:
                return True
            if time.monotonic() > deadline:
                return False
            self.game.face(heading, tolerance=3)
            keyboard = self.game.page.keyboard
            keyboard.down("w")
            best, stalls = distance, 0
            try:
                while time.monotonic() < deadline:
                    snap = self.game.fresh()
                    distance, heading = left(snap)
                    if distance <= reach:
                        return True
                    if distance > best + 0.3 or abs(wrap(heading - snap["ui"]["camera"][0])) > 20:
                        break
                    stalls = stalls + 1 if distance > best - 0.05 else 0
                    best = min(best, distance)
                    if stalls >= 4:
                        return False
            finally:
                keyboard.up("w")
                self.game.pump(300)
        return False

    def approach(self, step, inp, tx, tz, stop, deadline):
        stuck = 0
        for attempt in range(40):
            if time.monotonic() > deadline:
                return False
            snap = self.game.fresh()
            p = snap["player"]["pos"]
            dx, dz = tx - p["x"], tz - p["z"]
            distance = math.hypot(dx, dz)
            if distance <= stop:
                return True
            heading = math.degrees(math.atan2(dx, -dz))
            # click the point itself when it shows on open ground, otherwise turn toward it and click ahead
            aim = max(0.0, distance - stop * 0.5) / distance
            spot = project(snap, p["x"] + dx * aim, p["y"], p["z"] + dz * aim)
            if stuck < 2 and distance < 30 and clickable(snap, spot):
                self.game.click(int(spot[0]), int(spot[1]))
                self.game.until(lambda s: s["player"]["motion"] == "stand", 30000)
                q = self.game.latest()["player"]["pos"]
                stuck = stuck + 1 if math.hypot(q["x"] - p["x"], q["z"] - p["z"]) < 0.3 else 0
                if self.close_dialog(step, "a walk click opened on an NPC in the way; it holds the player still"):
                    stuck = max(stuck, 2)
                continue
            if stuck >= 6:
                self.trace.input(step, inp, harness="walk abandoned: six clicks in a row did not move the player")
                return False
            if stuck >= 2:
                heading += 70 if attempt % 2 else -70
                self.trace.input(step, inp, harness="ground click around static collision")
            self.game.face(heading, tolerance=10)
            ahead = self.game.fresh()["ui"]["ahead"]
            reach = min(distance, 16)
            pick = min(ahead, key=lambda a: abs(a[0] - reach) if a[0] <= max(reach, 2) else 99)
            self.game.click(pick[1], pick[2])
            self.game.until(lambda s: s["player"]["motion"] == "stand", 12000)
            q = self.game.latest()["player"]["pos"]
            stuck = stuck + 1 if math.hypot(q["x"] - p["x"], q["z"] - p["z"]) < 0.5 else 0
            if self.close_dialog(step, "a walk click opened on an NPC in the way; it holds the player still"):
                stuck = max(stuck, 2)
        return False

    def hold(self, step, inp):
        key = KEYS.get(inp["key"], inp["key"].lower())
        self.trace.input(step, inp)
        start = self.game.fresh()["player"]["pos"]
        samples = []
        listener = self.game.listener
        self.game.listener = lambda s: (listener(s), samples.append(s))
        self.game.page.keyboard.down(key)
        self.game.pump(inp["ms"])
        self.game.page.keyboard.up(key)
        self.game.listener = listener
        if inp["key"] in "WSAD":
            self.collision(start, samples)

    def collision(self, start, samples):
        """collision_stop: the first frame the held move produced under 10% of the displacement it had been making."""
        best, last = 0.0, (start, None)
        for s in samples:
            p, t = s["player"]["pos"], s["_t"]
            if last[1] is not None and t > last[1]:
                speed = math.hypot(p["x"] - last[0]["x"], p["z"] - last[0]["z"]) / (t - last[1])
                if best > 0 and speed < 0.1 * best:
                    self.trace.event("collision_stop", {"pos": p})
                    return
                best = max(best, speed)
            last = (p, t)
        if best == 0 and samples:
            self.trace.event("collision_stop", {"pos": samples[-1]["player"]["pos"]})

    def set_facing(self, step, inp):
        yaw = inp["yaw_deg"]
        before = self.game.fresh()["ui"]["camera"][0]
        self.game.page.keyboard.down("ArrowLeft")
        self.game.pump(KEY_HOLD_MS)
        self.game.page.keyboard.up("ArrowLeft")
        turned = abs(wrap(self.game.fresh()["ui"]["camera"][0] - before)) > 1
        self.trace.input(step, inp, harness=None if turned else "the arrow keys did not turn the camera; right drag used")
        self.game.face(yaw, tolerance=3)

    def screenshot(self, step, inp):
        self.trace.snapshot(self.game.fresh(), checkpoint=True)
        path = self.shots / f"{inp['tag']}.png"
        self.game.page.locator("canvas").screenshot(path=path, timeout=60000)
        size = self.game.latest()["ui"]["size"]
        self.trace.event("screenshot", {"tag": inp["tag"], "file": f"{self.shots.name}/{path.name}", "w": size[0],
                                        "h": size[1], "sha256": common.sha256_file(path)})

    def perform(self, step, inp):
        action = inp["action"]
        snap = self.game.latest()
        if "only_if" in inp and not common.predicate(snap, inp["only_if"]):
            self.trace.input(step, inp, skipped="only_if_false")
            return
        if action in ("click", "click_if_present", "double_click"):
            target = inp["target"]
            if target.startswith("control:APP_SKILL3.plus:"):
                # the skill tree's plus acts on the focused skill, so the icon is clicked first
                icon = self.aim("control:APP_SKILL3.icon:" + target.split(":", 2)[2])
                if icon[0] is not None:
                    self.game.click(int(icon[0]), int(icon[1]))
                target = "control:APP_SKILL3.plus"
            point = self.aim(target)
            if point[0] is None:
                self.trace.input(step, inp, skipped="not_present" if action == "click_if_present" else point[1])
                return
            x, y = int(point[0]), int(point[1])
            self.trace.input(step, inp, x=x, y=y)
            if action == "double_click":
                self.game.double_click(x, y, inp.get("button") or "left")
            else:
                self.game.click(x, y, inp.get("button") or "left")
        elif action == "wait":
            self.trace.input(step, inp)
            self.game.pump(inp["ms"])
        elif action == "wait_until":
            timeout = max(inp.get("timeout_ms", 3000) * TIMEOUT_SCALE, MIN_TIMEOUT_MS)
            self.trace.input(step, inp)
            ok = self.game.until(lambda s: common.predicate(s, inp["predicate"]), timeout)
            if not ok:
                self.trace.event("wait_timeout", {"step": step, "predicate": inp["predicate"]})
        elif action == "repeat_until":
            self.trace.input(step, inp)
            for _ in range(12):
                if common.predicate(self.game.fresh(), inp["predicate"]) is not False:
                    break
                for body in inp["body"]:
                    self.perform(step, body)
        elif action == "press_key":
            key = KEYS.get(inp["key"], inp["key"].lower())
            self.trace.input(step, inp)
            for _ in range(inp.get("repeat", 1)):
                self.game.page.keyboard.down(key)
                self.game.pump(KEY_HOLD_MS)
                self.game.page.keyboard.up(key)
                self.game.pump(300)
        elif action == "hold_key":
            self.hold(step, inp)
        elif action == "type_text":
            field = inp.get("target") in snap.get("targets", {})
            if field or inp.get("target") == "control:APP_COMMUNICATION_CHAT.edit" and \
                    "APP_COMMUNICATION_CHAT" in snap["windows"].get("rects", {}):
                self.trace.input(step, inp)
                if field:
                    x, y = centre(snap["targets"][inp["target"]])
                    self.game.click(int(x), int(y))
                for ch in inp["text"]:
                    self.game.page.keyboard.down(ch)
                    self.game.pump(400)
                    self.game.page.keyboard.up(ch)
                    self.game.pump(400)
            else:
                self.trace.input(step, inp, skipped=self.resolve(inp["target"], snap)[1] or "not_found")
        elif action == "walk_to":
            self.walk_to(step, inp)
        elif action == "set_facing":
            self.set_facing(step, inp)
        elif action == "screenshot":
            self.screenshot(step, inp)
        elif action == "drag":
            source = self.resolve(inp["source"], snap)
            dest = self.resolve(inp["dest"], snap)
            if source[0] is None or dest[0] is None:
                self.trace.input(step, inp, skipped=(source if source[0] is None else dest)[1])
                return
            self.trace.input(step, inp, x=int(source[0]), y=int(source[1]))
            ox, oy = self.game.offset
            self.game.page.mouse.move(ox + source[0], oy + source[1])
            self.game.page.mouse.down()
            self.game.pump(CLICK_HOLD_MS)
            self.game.page.mouse.move(ox + dest[0], oy + dest[1], steps=10)
            self.game.pump(CLICK_HOLD_MS)
            self.game.page.mouse.up()
        elif action == "note":
            return
        elif inp.get("target", "").startswith("ground:"):
            pass
        else:
            self.trace.input(step, inp, skipped="not_found")

    def ground_click(self, step, inp):
        """A free-move click on the terrain dx_m east and dz_m north of the player."""
        dx, dz = inp.get("dx_m", 0.0), inp.get("dz_m", 0.0)
        self.game.face(math.degrees(math.atan2(dx, -dz)), tolerance=4)
        ahead = self.game.fresh()["ui"]["ahead"]
        pick = min(ahead, key=lambda a: abs(a[0] - math.hypot(dx, dz)))
        self.trace.input(step, inp, x=pick[1], y=pick[2])
        self.game.click(pick[1], pick[2])

    def play(self):
        for step, inp in enumerate(self.scenario["inputs"]):
            if inp.get("target", "").startswith("ground:"):
                self.ground_click(step, inp)
            else:
                self.perform(step, inp)
        self.game.pump(1000)
        self.trace.snapshot(self.game.fresh(), checkpoint=True)

    def tidy(self):
        """After the end state: close an NPC dialog or menu the scenario left open, as a player would before
        walking on, so one stuck dialog does not swallow every later scenario's clicks. Recorded, never scored."""
        self.clear_view(-1, "the scenario left open")

    def close_dialog(self, step, why):
        """Close an open NPC dialog with its close button (Escape does not close it); True when one was open."""
        snap = self.game.fresh()
        if "dialog_close" not in snap["ui"]:
            return False
        x, y = centre(snap["ui"]["dialog_close"])
        self.trace.input(step, {"action": "click", "target": "control:APP_DIALOG.WTBID_CLOSE", "button": "left"},
                         x=int(x), y=int(y), harness=f"close the dialog {why}")
        self.game.click(int(x), int(y))
        return True

    def clear_view(self, step, why):
        """Close what stops the player or takes every world click: an NPC dialog, the NPC menu, the start menu
        and the full-screen map."""
        self.close_dialog(step, why)
        for _ in range(3):
            snap = self.game.fresh()
            covered = [name for name, on in (("APP_WORLD.m_wndMenuMover", snap["windows"].get("menu_mover")),
                                             ("start menu", snap["windows"].get("start_menu")),
                                             ("CWorldMap", "CWorldMap" in snap["windows"]["open"])) if on]
            if not covered:
                return
            self.trace.input(step, {"action": "press_key", "key": "VK_ESCAPE"}, harness=f"close {covered[0]}, {why}")
            self.game.page.keyboard.down("Escape")
            self.game.pump(KEY_HOLD_MS)
            self.game.page.keyboard.up("Escape")
            self.game.pump(300)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("url")
    ap.add_argument("scenarios", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--build", required=True, help="Kaigen commit the served build was made from")
    ap.add_argument("--phase", action="append", default=[])
    ap.add_argument("--only", action="append", default=[])
    ap.add_argument("--from", dest="start")
    ap.add_argument("--run-id", default=None)
    ap.add_argument("--route", help="compiled tools/flyff/parity/route.c for walks around static collision")
    ap.add_argument("--gpu", choices=sorted(GPU), default="metal" if sys.platform == "darwin" else "swiftshader",
                    help="metal: headless Chromium on the Mac GPU, never a visible window; swiftshader: software")
    args = ap.parse_args()

    doc = json.loads(args.scenarios.read_text())
    todo = selected(doc["scenarios"], set(args.phase), set(args.only), args.start)
    run_id = args.run_id or uuid.uuid4().hex[:12]
    os.umask(0o077)
    args.output.mkdir(parents=True, exist_ok=True)
    header = {"schema": common.SCHEMA, "scenarios_sha256": common.sha256_file(args.scenarios), "run_id": run_id,
              "build": {"client": f"Kaigen {args.build} (web, Chromium {args.gpu})", "server": f"Kaigen {args.build} (in-client simulation)",
                        "data_manifest_sha256": None},
              "account_authority": None, "character": None,
              "client": {"resolution": None, "windowed": True, "interface_mode": None, "fresh_option_file": None,
                         "option_file": None},
              "uncaptured": common.ORIGINAL_UNCAPTURED + common.KAIGEN_UNWIRED,
              "server_config": {"exp_rate": 1.0, "drop_rate": 1.0, "penya_rate": 1.0, "active_events": []},
              "fixture_used": False, "capture": {"state_hz": 4, "source": "engine"}}

    with sync_playwright() as pw:
        browser = pw.chromium.launch(
            headless=True, executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"),
            args=GPU[args.gpu] + ["--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--disable-gpu-watchdog",
                                  "--autoplay-policy=document-user-activation-required"])
        page = browser.new_page(viewport={"width": 1024, "height": 768}, device_scale_factor=1)
        game = Game(page)
        page.goto(args.url, wait_until="domcontentloaded", timeout=120000)
        page.wait_for_function("() => ['ready', 'unverified'].includes(document.body.dataset.state)", timeout=180000)
        box = page.locator("canvas").bounding_box()
        # both sides play in a 1024x768 client area, so the page grows by whatever the canvas lacks
        page.set_viewport_size({"width": 1024 + 1024 - int(box["width"]), "height": 768 + 768 - int(box["height"])})
        page.wait_for_timeout(3000)
        box = page.locator("canvas").bounding_box()
        game.offset = (box["x"], box["y"])
        game.fresh(120)
        game.pump(5000)
        for scenario in todo:
            sid = scenario["id"]
            shots = args.output / f"{sid}.kaigen.{run_id}"
            shots.mkdir(exist_ok=True)
            first = game.fresh()
            size = first["ui"]["size"]
            trace = Trace(args.output / f"{sid}.kaigen.{run_id}.trace.jsonl",
                          dict(header, scenario_id=sid, client=dict(header["client"], resolution=size)))
            trace.snapshot(first, checkpoint=True)
            game.listener = trace.snapshot
            started = time.monotonic()
            runner = Runner(game, trace, shots, scenario, args.route)
            try:
                runner.play()
                game.listener = None
                runner.tidy()
                print(f"{sid} played in {time.monotonic() - started:.0f} s, ended {runner.ended}", flush=True)
            except Exception as error:  # a broken scenario still leaves its trace; the next one runs on
                trace.event("harness_error", {"error": type(error).__name__})
                print(f"{sid} harness error: {error!r}", flush=True)
            finally:
                game.listener = None
                trace.close()
        browser.close()


if __name__ == "__main__":
    main()
