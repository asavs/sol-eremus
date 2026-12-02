"""Drive a cold session through the native Info Pang onboarding with ordinary input.

Loads the delivered page in Chromium, waits for the guide to post its first page,
then performs only the actions the guide screen asks for - clicking the guide's own
NEXT control, clicking open terrain, walking, jumping, orbiting, zooming and opening
windows with their native keys - and asserts that each step advanced in order.

The engine reports guide transitions on the console: "Flaris: guide step N -> M via C".
Exit status is nonzero when the guide never appears, a step fails to advance, or the
page reports an error.

Usage: python3 tools/flyff/web/onboarding.py URL OUTPUT_DIR
"""

import argparse
import json
import math
import os
from pathlib import Path
import re
import shutil
import sys
import time

from PIL import Image, ImageStat
from playwright.sync_api import sync_playwright

GUIDE_START = re.compile(r"guide chapter (\d+) step (\d+)")
# Flaris ground waypoints from the start point to Juria that clear the flower-bed fences; a grid search over
# the baked native collision (collision.inc) found the straight line blocked at about 6966,-3296
JURIA_ROUTE = ((6949.5, -3230.0), (6956.0, -3223.5))
JURIA_AT = (6958.43, -3211.79)
GUIDE_STEP = re.compile(r"guide step (\d+) -> (\d+)(?: via (\d+))?")

# The guide panel is 320x320 anchored to the bottom of the 96x112 guide window at the
# root's bottom-right corner, so NEXT sits at panel (164..236, 246..266) from that origin.
def next_button(width, height):
    # Measured on the live 1024x738 canvas: the speech panel is 320x272 anchored to the
    # canvas bottom at 608,466 and WIDC_NEXT is a 72x20 strip at 776,684.
    return (width - 212, height - 44)


def run(url, output):
    os.umask(0o077)
    output.mkdir(mode=0o700, parents=True, exist_ok=True)
    results = []
    logs = []

    def check(name, passed, detail=""):
        results.append((name, bool(passed), detail))
        print(("PASS " if passed else "FAIL ") + name + ((" - " + detail) if detail else ""), flush=True)

    def guide_step():
        for message in reversed(logs):
            match = GUIDE_STEP.search(message)
            if match:
                return int(match.group(2))
        return None

    with sync_playwright() as pw:
        browser = pw.chromium.launch(
            executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"),
            args=["--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--enable-features=Vulkan",
                  "--use-vulkan=swiftshader", "--use-angle=swiftshader", "--enable-unsafe-swiftshader",
                  "--disable-gpu-watchdog", "--autoplay-policy=document-user-activation-required"])
        errors = []
        try:
            page = browser.new_page(viewport={"width": 1024, "height": 768}, device_scale_factor=1)
            page.on("console", lambda msg: (logs.append(msg.text),
                                            errors.append(msg.text) if msg.type == "error" else None))
            page.on("pageerror", lambda err: errors.append(str(err)))
            page.goto(url, wait_until="domcontentloaded", timeout=120000)
            page.wait_for_function(
                "() => ['ready', 'unverified'].includes(document.body.dataset.state)", timeout=180000)
            deadline = time.monotonic() + 180
            while True:
                page.screenshot(path=output / "00-start.png", timeout=60000)
                with Image.open(output / "00-start.png") as image:
                    sample = image.crop((256, 100, 768, 620)).convert("RGB").resize((40, 40))
                    if len(sample.getcolors(1600)) > 64 and max(ImageStat.Stat(sample).stddev) > 6:
                        break
                if time.monotonic() > deadline:
                    raise RuntimeError("no rendered world in the first frames")
                page.wait_for_timeout(1000)

            size = page.evaluate("(() => { const c = document.querySelector('canvas');"
                                 " return {w: c.clientWidth, h: c.clientHeight}; })()")
            next_at = next_button(size["w"], size["h"])
            print(f"panel NEXT at {next_at} for {size['w']}x{size['h']}", flush=True)
            page.wait_for_timeout(3400)
            started = [m for m in logs if GUIDE_START.search(m)]
            check("guide posts its first page", bool(started), started[0] if started else "no guide start line")
            if started:
                match = GUIDE_START.search(started[0])
                check("fresh character starts at chapter 1 sequence 2",
                      (int(match.group(1)), int(match.group(2))) == (1, 2), started[0])

            def press(x, y, hold=1200):
                page.mouse.move(x, y)
                page.mouse.down()
                page.wait_for_timeout(hold)
                page.mouse.up()

            def key(k, hold=2500):
                page.keyboard.down(k)
                page.wait_for_timeout(hold)
                page.keyboard.up(k)

            def act(name, action, expect, frames=2600):
                before = guide_step()
                action()
                deadline = time.monotonic() + frames / 1000 + 12
                page.wait_for_timeout(frames)
                after = guide_step()
                while (after is None or after <= (before or 0)) and time.monotonic() < deadline:
                    page.wait_for_timeout(500)
                    after = guide_step()
                check(name, after is not None and after > (before or 0),
                      f"step {before} -> {after}")
                page.screenshot(path=output / f"{len(results):02d}-{name.replace(' ', '-')}.png", timeout=60000)

            act("next advances the welcome page", lambda: press(*next_at), None)
            act("land click advances", lambda: press(512, 430), None)

            def walk():
                page.keyboard.down("w")
                page.wait_for_timeout(2200)
                page.keyboard.up("w")
            act("keyboard movement advances", walk, None)
            act("next advances the movement page", lambda: press(*next_at), None)

            def jump():
                key("Space")
                page.wait_for_timeout(1200)
            act("jump advances", jump, None)

            def orbit():
                page.mouse.move(512, 384)
                page.mouse.down(button="right")
                page.mouse.move(700, 384, steps=12)
                page.mouse.up(button="right")
            act("camera rotation advances", orbit, None)
            act("next advances the camera page", lambda: press(*next_at), None)
            act("zoom advances", lambda: page.mouse.wheel(0, -240), None)
            act("map opens", lambda: key("m"), None)
            key("Escape")
            act("navigator opens", lambda: key("n"), None)
            act("next advances the chat page", lambda: press(*next_at), None)
            def shout():
                key("Enter", 1200)
                page.wait_for_timeout(1500)
                page.keyboard.type("/s hello Madrigal", delay=120)
                page.wait_for_timeout(1500)
                key("Enter", 1200)
            act("shout chat advances", shout, None)
            for name in ("party chat", "whisper", "guild chat", "system chat", "chat filter"):
                act(f"next advances the {name} page", lambda: press(*next_at), None)
            act("status opens", lambda: key("t"), None)
            act("character opens", lambda: key("h"), None)
            act("inventory opens", lambda: key("i"), None)
            act("quest opens", lambda: key("q"), None)
            act("next advances the quickslot page", lambda: press(*next_at), None)
            act("next advances the party page", lambda: press(*next_at), None)
            act("party opens", lambda: key("p"), None)
            act("next advances the character menu page", lambda: press(*next_at), None)
            act("next advances the trade page", lambda: press(*next_at), None)

            def private_shop():
                press(57, size["h"] - 24, 1200)
                page.wait_for_timeout(2500)
                press(96, size["h"] - 48 - 496 + 50 + 22 * 4 + 10, 1200)
            act("private shop opens from the Start menu", private_shop, None)

            def bank():
                # walk to Juria the way a player would: steer the camera with a right drag and hold W along a
                # route that clears the plaza's flower-bed fences (planned against the baked native collision),
                # then click her and pick Deposit (MMI_BANKING) from her own menu
                key("Escape", 1200)

                def where():
                    mark = len(logs)
                    for _ in range(30):
                        page.wait_for_timeout(1000)
                        found = [m for m in logs[mark:] if "state at" in m]
                        if found:
                            s = re.search(r"state at (-?\d+),(-?\d+) heading -?\d+ camera (-?\d+),(-?\d+),", found[-1])
                            return (float(s.group(1)), float(s.group(2)), math.radians(float(s.group(3))),
                                    math.radians(float(s.group(4))))
                    return None

                for wx, wz in JURIA_ROUTE:
                    for _ in range(80):
                        at = where()
                        if not at:
                            continue
                        x, z, yaw, _ = at
                        distance = math.hypot(wx - x, wz - z)
                        if distance < 2:
                            break
                        err = (math.atan2(wx - x, wz - z) - yaw + math.pi) % (2 * math.pi) - math.pi
                        if abs(err) > math.radians(10):
                            drag_camera(max(-300, min(300, int(-err / 0.005))))
                            continue
                        key("w", int(min(15000, max(3000, distance * 1500))))
                # look down on the square again (the camera page may have left it level) so movers in front
                # cover less of her; a vertical right drag pitches the camera
                at = where()
                if at and abs(at[3] - math.radians(30)) > math.radians(8):
                    page.mouse.move(512, 300)
                    page.mouse.down(button="right")
                    page.wait_for_timeout(1200)
                    page.mouse.move(512, 300 + int((math.radians(30) - at[3]) / 0.004), steps=8)
                    page.wait_for_timeout(1200)
                    page.mouse.up(button="right")
                def face(tx, tz, offset=0.0):
                    for _ in range(6):
                        at = where()
                        if not at:
                            continue
                        err = (math.atan2(tx - at[0], tz - at[1]) + offset - at[2] + math.pi) % (2 * math.pi) - math.pi
                        if abs(err) <= math.radians(8):
                            return
                        drag_camera(max(-300, min(300, int(-err / 0.005))))

                for attempt in range(30):
                    # face her from where the route ended; after a miss look a little to either side so a
                    # mover standing in front of her drops out of the line of sight
                    face(*JURIA_AT, (0, 0.2, -0.2)[(attempt // 3) % 3])
                    mark = len(logs)
                    page.wait_for_timeout(4000)
                    seen = [m for m in logs[mark:] if re.search(r"npc on screen \d+ MaFl_Juria at", m)]
                    if not seen:
                        continue
                    x, y = (int(v) for v in re.search(r"at (-?\d+),(-?\d+) distance", seen[-1]).groups())
                    if not (100 < x < size["w"] - 100 and 60 < y < size["h"] - 120):
                        continue
                    clicked = len(logs)
                    press(x, y + (0, 14, -14)[attempt % 3], 1200)
                    menu = None
                    for _ in range(10):
                        page.wait_for_timeout(3000)
                        menu = next((re.search(r"npc menu (\S+) at (-?\d+),(-?\d+) size \d+,\d+ items (\S+)", m)
                                     for m in logs[clicked:] if "npc menu" in m), None)
                        if menu:
                            break
                    if not menu:
                        continue
                    if menu.group(1) != "MaFl_Juria":
                        # another mover stood in front of her and took the click; a click outside closes its menu
                        press(size["w"] // 2, 110, 1200)
                        continue
                    items = menu.group(4).split(",")
                    press(int(menu.group(2)) + 20, int(menu.group(3)) + 5 + 22 * items.index("9") + 10, 1200)
                    for _ in range(15):
                        page.wait_for_timeout(2000)
                        if any("applet opened 396" in m for m in logs[clicked:]):
                            return

            def drag_camera(dx):
                page.mouse.move(400, 300)
                page.mouse.down(button="right")
                page.wait_for_timeout(1200)
                page.mouse.move(400 + dx, 300, steps=8)
                page.wait_for_timeout(1200)
                page.mouse.up(button="right")

            act("bank opens at Juria", bank, None, frames=4000)
            act("messenger opens", lambda: key("e"), None)
            act("motion opens", lambda: key("o"), None)
            act("next advances the cheer page", lambda: press(*next_at), None)
            before = len(logs)
            press(*next_at)
            page.wait_for_timeout(6000)
            check("guide completes", any("guide complete" in m for m in logs[before:]) or
                  any("guide complete" in m for m in logs), "")

            check("no browser errors", not errors, "; ".join(errors[:3]))
            page.screenshot(path=output / "99-final.png", timeout=60000)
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
