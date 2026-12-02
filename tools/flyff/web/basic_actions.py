"""Exercise the basic player actions in the delivered web build with ordinary input.

Loads the page in Chromium on a cold session and drives each action the way a player
would - clicking terrain and monsters, holding W A S D, dragging and scrolling the
camera, pressing window hotkeys and clicking HUD buttons - then checks the engine's
own once-per-second state report ("Flaris: state at ...") and event lines for the
result. A screenshot of every action is written to OUTPUT_DIR for inspection; nothing
here injects state or uses developer shortcuts.

Usage: python3 tools/flyff/web/basic_actions.py URL OUTPUT_DIR
"""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import sys
import time

from PIL import Image, ImageChops, ImageStat
from playwright.sync_api import sync_playwright

import steer

STATE = re.compile(
    r"state at (-?\d+),(-?\d+) heading (-?\d+) camera (-?\d+),(-?\d+),(-?\d+) hp (-?\d+)/(\d+) level (\d+) "
    r"xp (-?\d+) kills (\d+) target (-?\d+) penya (-?\d+) windows (\d+) audio (\d)")
STATE_KEYS = ("x", "z", "heading", "yaw", "pitch", "zoom", "hp", "max_hp", "level", "xp", "kills", "target",
              "penya", "windows", "audio")
# Small Aibatt ground south-east of the Flaris plaza; the straight line from the start point to it is clear of
# the baked native collision, so W along the camera reaches it without walking into a fence
AIBATT_FIELD = ((7017.0, -3392.0),)
MONSTER = re.compile(r"nearest monster (\d+) (.+?) at (-?\d+),(-?\d+) distance (\d+) hp (-?\d+)/(\d+)")
PENYA = re.compile(r"penya (\d+) at (-?\d+),(-?\d+) distance (\d+)")
OPENED = re.compile(r"applet opened (\d+) at (-?\d+),(-?\d+) size (\d+),(\d+)")

# APP_* order in the cooked applet catalog: bit i of the state's window mask is window i.
WINDOWS = [577, 1000, 764, 1003, 591, 859, 172, 195, 302, 228, 396, 1014]
HOTKEYS = [("t", 577, "status"), ("n", 1000, "navigator"), ("h", 764, "character"), ("i", 1003, "inventory"),
           ("q", 859, "quest"), ("p", 195, "party"), ("e", 302, "messenger"), ("o", 172, "motion"),
           ("m", 228, "map")]
# Start menu rows as cooked from the native menu (x10 y50 pitch 22 inside a 192x496 box above the taskbar).
MENU = [(577, "status"), (1000, "navigator"), (764, "character"), (1003, "inventory"), (591, "private shop"),
        (859, "quest"), (172, "motion"), (228, "map")]


def is_open(state, window):
    return bool(state["windows"] >> WINDOWS.index(window) & 1)


def run(url, output):
    os.umask(0o077)
    output.mkdir(mode=0o700, parents=True, exist_ok=True)
    results, logs, errors = [], [], []

    def check(name, passed, detail=""):
        results.append((name, bool(passed), detail))
        print(("PASS " if passed else "FAIL ") + name + ((" - " + detail) if detail else ""), flush=True)

    def states(since=0):
        found = []
        for message in logs[since:]:
            match = STATE.search(message)
            if match:
                found.append(dict(zip(STATE_KEYS, (int(v) for v in match.groups()))))
        return found

    def latest(pattern, since=0):
        for message in reversed(logs[since:]):
            match = pattern.search(message)
            if match:
                return match
        return None

    with sync_playwright() as pw:
        browser = pw.chromium.launch(
            executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"),
            args=["--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--enable-features=Vulkan",
                  "--use-vulkan=swiftshader", "--use-angle=swiftshader", "--enable-unsafe-swiftshader",
                  "--disable-gpu-watchdog", "--autoplay-policy=document-user-activation-required"])
        try:
            page = browser.new_page(viewport={"width": 1024, "height": 768}, device_scale_factor=1)
            page.on("console", lambda msg: (logs.append(msg.text),
                                            errors.append(msg.text) if msg.type == "error" else None))
            page.on("pageerror", lambda err: errors.append(str(err)))
            page.goto(url, wait_until="domcontentloaded", timeout=120000)
            page.wait_for_function(
                "() => ['ready', 'unverified'].includes(document.body.dataset.state)", timeout=180000)
            size = page.evaluate("(() => { const c = document.querySelector('canvas');"
                                 " return {w: c.clientWidth, h: c.clientHeight}; })()")
            w, h = size["w"], size["h"]

            def shot(name):
                path = output / f"{len(results):02d}-{re.sub(r'[^a-z0-9]+', '-', name.lower()).strip('-')}.png"
                page.screenshot(path=path, timeout=60000)
                return path

            def now():
                mark = len(logs)
                deadline = time.monotonic() + 30
                while time.monotonic() < deadline:
                    page.wait_for_timeout(500)
                    found = states(mark)
                    if found:
                        return found[-1]
                raise RuntimeError("the engine stopped reporting its state")

            def wait_for(predicate, seconds):
                deadline = time.monotonic() + seconds
                while time.monotonic() < deadline:
                    page.wait_for_timeout(1000)
                    if predicate():
                        return True
                return False

            def press(x, y, hold=1200, button="left"):
                page.mouse.move(x, y)
                page.mouse.down(button=button)
                page.wait_for_timeout(hold)
                page.mouse.up(button=button)

            def key(k, hold=1200):
                page.keyboard.down(k)
                page.wait_for_timeout(hold)
                page.keyboard.up(k)

            def drag(x0, y0, x1, y1, button="left"):
                page.mouse.move(x0, y0)
                page.mouse.down(button=button)
                page.wait_for_timeout(1200)
                page.mouse.move(x1, y1, steps=10)
                page.wait_for_timeout(1200)
                page.mouse.up(button=button)

            def playable(x, y):
                return (40 < x < w - 40 and 130 < y < h - 70 and not (x > w - 160 and y < 175)
                        and not (x < 230 and y < 125) and not (x > w - 110 and y > h - 210))

            def nearest_monster(since):
                match = latest(MONSTER, since)
                if not match:
                    return None
                index, name, x, y, distance, hp, max_hp = match.groups()
                return {"index": int(index), "name": name, "x": int(x), "y": int(y), "distance": int(distance),
                        "hp": int(hp)}

            turn = {"sign": 1}

            def face_monster(attempts=40):
                # right-drag the camera toward the nearest monster the engine reports in front of it,
                # learning which drag direction brings it toward the centre
                last = None
                for _ in range(attempts):
                    mark = len(logs)
                    page.wait_for_timeout(4000)
                    mob = nearest_monster(mark)
                    if not mob:
                        drag(500, 300, 380, 300, button="right")
                        continue
                    if playable(mob["x"], mob["y"]) and mob["distance"] > 18 and mob["y"] + 40 < h - 70:
                        before = now()
                        press(mob["x"], mob["y"] + 40)
                        page.wait_for_timeout(15000)
                        after = now()
                        if abs(after["x"] - before["x"]) + abs(after["z"] - before["z"]) < 2:
                            # static collision blocks the straight line: step back and look for another one
                            press(w // 2, h - 110)
                            page.wait_for_timeout(12000)
                            drag(500, 300, 640, 300, button="right")
                        continue
                    if playable(mob["x"], mob["y"]):
                        return mob
                    off = mob["x"] - w // 2
                    if last is not None and abs(off) > abs(last):
                        turn["sign"] = -turn["sign"]
                    last = off
                    step = max(-160, min(160, int(off * 0.35))) * turn["sign"] or 60
                    drag(500, 300, 500 + step, 300, button="right")
                return None

            # cold session: wait for the world to render
            deadline = time.monotonic() + 180
            while True:
                path = shot("start")
                with Image.open(path) as image:
                    sample = image.crop((256, 100, 768, 620)).convert("RGB").resize((40, 40))
                    if len(sample.getcolors(1600)) > 64 and max(ImageStat.Stat(sample).stddev) > 6:
                        break
                if time.monotonic() > deadline:
                    raise RuntimeError("no rendered world in the first frames")
                page.wait_for_timeout(1000)
            page.wait_for_timeout(4000)

            # 1. audio stays locked until the first click, then music and SFX start
            first = now()
            mark = len(logs)
            press(300, 420)
            started = wait_for(lambda: any(s["audio"] for s in states(mark)) and
                               any("music" in m for m in logs[mark:]), 40)
            music = [m for m in logs[mark:] if "music" in m]
            check("music and SFX start after the first click", first["audio"] == 0 and started,
                  f"audio before {first['audio']}; {music[-1] if music else 'no music line'}")
            shot("audio after first click")

            # the guide's speech bubble closes when clicked, as in the client
            press(700, 530)
            page.wait_for_timeout(3000)

            # 2. click-to-move over terrain, and the minimap follows the player
            before = now()
            with Image.open(shot("before click to move")) as image:
                nav_before = image.crop((w - 140, 22, w - 8, 150)).convert("RGB")
            mark = len(logs)
            press(380, 330)
            wait_for(lambda: any("land click" in m for m in logs[mark:]), 15)
            page.wait_for_timeout(12000)
            after = now()
            moved = abs(after["x"] - before["x"]) + abs(after["z"] - before["z"])
            check("click on terrain walks there", any("land click -> walk" in m for m in logs[mark:]) and moved >= 3,
                  f"{before['x']},{before['z']} -> {after['x']},{after['z']}")
            with Image.open(shot("click to move")) as image:
                nav_after = image.crop((w - 140, 22, w - 8, 150)).convert("RGB")
            changed = ImageStat.Stat(ImageChops.difference(nav_before, nav_after)).mean
            check("minimap follows the player", moved >= 3 and max(changed) > 1.5,
                  f"navigator mean change {[round(c, 1) for c in changed]}")

            # 3. W A S D
            before = now()
            key("w", 6000)
            page.wait_for_timeout(1500)
            after = now()
            forward = (after["x"] - before["x"], after["z"] - before["z"])
            check("W runs forward", abs(forward[0]) + abs(forward[1]) >= 2,
                  f"{before['x']},{before['z']} -> {after['x']},{after['z']}")
            shot("w runs forward")
            before = after
            key("s", 6000)
            page.wait_for_timeout(1500)
            after = now()
            back = (after["x"] - before["x"], after["z"] - before["z"])
            check("S moves back the way W came", forward[0] * back[0] + forward[1] * back[1] < 0,
                  f"{before['x']},{before['z']} -> {after['x']},{after['z']}")
            shot("s moves back")
            before = after
            key("a", 2500)
            page.wait_for_timeout(1500)
            after = now()
            check("A turns left", -120 < after["yaw"] - before["yaw"] < 0, f"yaw {before['yaw']} -> {after['yaw']}")
            before = after
            key("d", 2500)
            page.wait_for_timeout(1500)
            after = now()
            check("D turns right", 0 < after["yaw"] - before["yaw"] < 120, f"yaw {before['yaw']} -> {after['yaw']}")
            shot("a and d turn")

            # 4. camera rotate (right drag) and zoom (wheel)
            before = now()
            drag(400, 300, 560, 260, button="right")
            page.wait_for_timeout(1500)
            after = now()
            check("right drag rotates the camera", (after["yaw"], after["pitch"]) != (before["yaw"], before["pitch"]),
                  f"yaw,pitch {before['yaw']},{before['pitch']} -> {after['yaw']},{after['pitch']}")
            shot("camera rotated")
            before = after
            page.mouse.move(400, 300)
            page.mouse.wheel(0, 360)
            page.wait_for_timeout(2500)
            after = now()
            check("wheel zooms the camera", after["zoom"] != before["zoom"], f"distance {before['zoom']} -> {after['zoom']}")
            shot("camera zoomed")

            # 5. run out to the monster ground, then target and deselect a monster
            steer.walk(page, logs, lambda dx: drag(500, 300, 500 + dx, 300, button="right"), key, AIBATT_FIELD, arrive=4)
            mob = face_monster()
            check("a monster is in view", mob is not None, json.dumps(mob))
            if mob:
                first = len(logs)
                selected = False
                for _ in range(3):
                    mark = len(logs)
                    press(mob["x"], mob["y"])
                    selected = wait_for(lambda: any(s["target"] >= 0 for s in states(mark)), 15)
                    if selected:
                        break
                    mob = nearest_monster(mark) or mob
                picked = [m for m in logs[first:] if "monster click" in m or "targeting" in m]
                check("clicking a monster targets it", selected, picked[-1] if picked else "no target line")
                shot("monster targeted")
                mark = len(logs)
                key("Escape")
                cleared = wait_for(lambda: any(s["target"] < 0 for s in states(mark)), 15)
                check("Escape deselects the target", cleared)
                shot("target cleared")

            # 6. approach and melee to a kill, XP, damage taken, a drop and level-up
            start = now()
            kills, lowest, dropped, looted = start["kills"], start["hp"], None, False
            deadline = time.monotonic() + 2700
            while time.monotonic() < deadline and (now()["level"] < 2 or not looted):
                mob = face_monster()
                if not mob:
                    break
                mark = len(logs)
                press(mob["x"], mob["y"])
                page.wait_for_timeout(2500)
                mob = nearest_monster(mark) or mob
                press(mob["x"], mob["y"])
                fighting = time.monotonic() + 240
                while time.monotonic() < fighting:
                    page.wait_for_timeout(2000)
                    found = states(mark)
                    if found:
                        lowest = min(lowest, min(s["hp"] for s in found))
                    if found and found[-1]["kills"] > kills:
                        break
                    if found and found[-1]["target"] < 0 and len(found) > 8:
                        break
                state = now()
                if state["kills"] > kills:
                    kills = state["kills"]
                    if kills == start["kills"] + 1:
                        shot("first kill")
                    coin = latest(PENYA, mark)
                    if coin and not looted:
                        amount, x, y, distance = (int(v) for v in coin.groups())
                        if playable(x, y):
                            dropped = state["penya"]
                            press(x, y)
                            looted = wait_for(lambda: now()["penya"] > dropped, 60)
                            shot("penya picked up")
            state = now()
            kill_lines = [m for m in logs if "kills " in m and "earned XP" in m]
            check("melee attack kills a monster", state["kills"] > start["kills"],
                  kill_lines[0] if kill_lines else "no kill line")
            check("killing gains XP", any(int(re.search(r"earned XP (\d+)", m).group(1)) > 0 for m in kill_lines),
                  kill_lines[-1] if kill_lines else "")
            levels = [m for m in logs if "Flaris: level " in m]
            check("XP reaches a level-up", state["level"] > start["level"], levels[0] if levels else
                  f"level {state['level']} xp {state['xp']}")
            check("monsters damage the player", lowest < start["max_hp"], f"lowest hp {lowest}/{start['max_hp']}")
            check("clicking dropped Penya picks it up", looted,
                  "no drop seen" if dropped is None else f"penya {dropped} -> {now()['penya']}")
            regen = wait_for(lambda: now()["hp"] > lowest, 90) if lowest < start["max_hp"] else False
            check("HP recovers after combat", regen, f"hp {lowest} -> {now()['hp']}")
            shot("after combat")

            # 7. hotbar and Action Slot
            def select_target():
                for _ in range(4):
                    mob = face_monster()
                    if not mob:
                        return False
                    mark = len(logs)
                    press(mob["x"], mob["y"])
                    if wait_for(lambda: now()["target"] >= 0, 15):
                        return True
                return False

            def target_hurt(since):
                target = now()["target"]
                for message in logs[since:]:
                    match = MONSTER.search(message)
                    if match and int(match.group(1)) == target and int(match.group(6)) < int(match.group(7)):
                        return True
                return False

            selected = select_target()
            mark = len(logs)
            key("F1")
            attacked = selected and wait_for(lambda: target_hurt(mark), 300)
            notices = [m for m in logs[mark:] if "notice" in m]
            check("F1 runs to the target and attacks it", attacked,
                  notices[-1] if notices else f"selected {selected}")
            shot("hotbar f1")
            key("Escape")
            wait_for(lambda: now()["target"] < 0, 15)
            selected = select_target()
            mark = len(logs)
            press(446 + 16, h - 38 + 16)
            attacked = selected and wait_for(lambda: target_hurt(mark), 300)
            notices = [m for m in logs[mark:] if "notice" in m]
            check("clicking the hotbar attack runs to the target and attacks it", attacked,
                  notices[-1] if notices else f"selected {selected}")
            shot("hotbar click")
            mark = len(logs)
            drag(446 + 32 + 16, h - 22, 798 + 14, h - 22)
            page.wait_for_timeout(2000)
            key("c")
            page.wait_for_timeout(8000)
            notices = [m for m in logs[mark:] if "notice" in m]
            check("a skill dragged into the Action Slot runs with C",
                  not any("Drag a skill" in m or "consecutive" in m for m in notices), "; ".join(notices[-3:]))
            shot("action slot")
            key("Escape")

            # 8. HUD windows: each hotkey opens and closes its window
            for letter, window, name in HOTKEYS:
                state = now()
                if is_open(state, window):
                    key(letter)
                    wait_for(lambda: not is_open(now(), window), 15)
                mark = len(logs)
                key(letter)
                opened = wait_for(lambda: is_open(now(), window), 15)
                shot(f"{name} opened by {letter}")
                key(letter if window != 228 else "Escape")
                closed = wait_for(lambda: not is_open(now(), window), 15)
                check(f"{letter.upper()} opens and closes {name}", opened and closed, f"opened {opened} closed {closed}")

            # 9. HUD windows: the Start menu buttons open each window and its close button shuts it
            for row, (window, name) in enumerate(MENU):
                if is_open(now(), window):
                    continue
                mark = len(logs)
                press(26 + 32, h - 34 + 10)
                page.wait_for_timeout(2500)
                if not wait_for(lambda: any("start menu open" in m for m in logs[mark:]), 8):
                    print(f"note: Start press not registered before {name}; pressing again", flush=True)
                    press(26 + 32, h - 34 + 10)
                    wait_for(lambda: any("start menu open" in m for m in logs[mark:]), 8)
                press(10 + 86, h - 48 - 496 + 50 + 22 * row + 10)
                opened = wait_for(lambda: is_open(now(), window), 15)
                frame = latest(OPENED, mark)
                path = shot(f"{name} opened from start")
                closed = False
                if opened and window == 228:
                    press(512, 300, button="right")
                    closed = wait_for(lambda: not is_open(now(), window), 15)
                elif opened and frame:
                    x, y, fw, fh = (int(v) for v in frame.groups()[1:])
                    press(x + fw - 23 + 8, y + 4 + 8)
                    closed = wait_for(lambda: not is_open(now(), window), 15)
                check(f"Start menu opens {name} and its close button shuts it", opened and closed,
                      f"opened {opened} closed {closed}")

            check("no browser errors", not errors, "; ".join(errors[:3]))
            shot("final")
        finally:
            (output / "browser.log").write_text("\n".join(logs + errors))
            (output / "results.json").write_text(json.dumps(
                [{"check": n, "passed": p, "detail": d} for n, p, d in results], indent=1))
            browser.close()
    return 0 if results and all(passed for _, passed, _ in results) else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url")
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    sys.exit(run(options.url, options.output))
