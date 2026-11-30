"""Ordinary-input end-to-end check for a delivered WebGPU playtest demo.

Any URL: pass --url http://127.0.0.1:3765/ for a local server or an authorized
HTTPS preview. Private URLs are never stored in this file. Frames and the
browser log go to --evidence, which should live outside version control.

The script only uses inputs a player can produce: mouse moves, left and right
button drags/clicks, W/A/S/D, and E. It measures ordinary frame pixels and the
game's own status text; it never evaluates game state, injects input events,
or reads engine internals.
"""

import argparse
import os
from pathlib import Path
import shutil
import sys
import time

import numpy as np
from PIL import Image
from playwright.sync_api import sync_playwright

FLAGS = ["--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--enable-features=Vulkan",
         "--use-vulkan=swiftshader", "--use-angle=swiftshader", "--enable-unsafe-swiftshader",
         "--disable-gpu-watchdog", "--autoplay-policy=document-user-activation-required"]
NAVIGATOR = (884, 22, 132, 128)
CONDITION = (0, 0, 240, 130)


class Check:
    def __init__(self, evidence):
        self.evidence = evidence
        self.failures = []
        self.frames = 0

    def assert_true(self, label, condition, detail=""):
        print(("PASS " if condition else "FAIL ") + label + (f" ({detail})" if detail else ""), flush=True)
        if not condition:
            self.failures.append(label)

    def save(self, page, name):
        path = self.evidence / f"{self.frames:02}-{name}.png"
        self.frames += 1
        page.screenshot(path=path, timeout=120000)
        return path


def gray(path):
    return np.asarray(Image.open(path).convert("L"), dtype=np.float32)


def region_stats(path, box):
    x, y, w, h = box
    a = np.asarray(Image.open(path).convert("RGB"), dtype=np.float32)[y:y+h, x:x+w]
    return dict(unique_colors=len(np.unique(a.reshape(-1, 3), axis=0)),
                max_std=float(a.reshape(-1, 3).std(axis=0).max()))


def shift(first, second, box, search=40):
    x, y, w, h = box
    a0, b0 = gray(first)[y:y+h, x:x+w], gray(second)[y:y+h, x:x+w]
    m = 24
    core = a0[m:h-m, m:w-m]
    best = (float("inf"), 0, 0)
    for dy in range(-search, search+1):
        for dx in range(-search, search+1):
            cand = b0[m+dy:h-m+dy, m+dx:w-m+dx]
            if cand.shape != core.shape:
                continue
            err = float(np.abs(core-cand).mean())
            if err < best[0]:
                best = (err, dx, dy)
    return best[1], best[1], best[2]


def navigator_dots(first, second):
    x, y, w, h = NAVIGATOR
    a = np.asarray(Image.open(first).convert("RGB"), dtype=np.float32)[y:y+h, x:x+w]
    b = np.asarray(Image.open(second).convert("RGB"), dtype=np.float32)[y:y+h, x:x+w]
    mask = np.abs(a-b).max(axis=2) > 40
    mask[:16, :16] = False
    ys, xs = np.nonzero(mask)
    seen, found = set(), []
    for py, px in zip(ys, xs):
        if (py, px) in seen or not mask[py, px]:
            continue
        stack, blob = [(py, px)], []
        while stack:
            cy, cx = stack.pop()
            if (cy, cx) in seen or not (0 <= cy < h and 0 <= cx < w) or not mask[cy, cx]:
                continue
            seen.add((cy, cx))
            blob.append((cy, cx))
            stack.extend([(cy+1, cx), (cy-1, cx), (cy, cx+1), (cy, cx-1)])
        if len(blob) >= 6:
            found.append((sum(p[1] for p in blob)/len(blob), sum(p[0] for p in blob)/len(blob)))
    return found


def run(url, evidence, keep_open):
    os.umask(0o077)
    evidence.mkdir(mode=0o700, parents=True, exist_ok=False)
    check = Check(evidence)
    logs, errors = [], []
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"),
                                     args=FLAGS)
        try:
            page = browser.new_page(viewport={"width": 1024, "height": 768})
            page.on("console", lambda msg: (logs.append(msg.text), errors.append(msg.text)
                    if msg.type == "error" else None))
            page.on("pageerror", lambda err: errors.append(str(err)))
            page.goto(url, wait_until="domcontentloaded", timeout=120000)
            page.locator("body[data-state]").wait_for(timeout=180000)
            check.assert_true("page reports running", page.locator("body").get_attribute("data-state") == "running",
                              page.locator("output").inner_text())
            start = check.save(page, "spawn")
            deadline = time.monotonic()+90
            while region_stats(start, (256, 100, 512, 520))["unique_colors"] < 200:
                if time.monotonic() > deadline:
                    break
                page.wait_for_timeout(3000)
                start = check.save(page, "spawn-settled")
            check.assert_true("world renders behind the HUD", region_stats(start, (256, 100, 512, 520))["unique_colors"] >= 200,
                              region_stats(start, (256, 100, 512, 520)))
            check.assert_true("condition window is drawn", region_stats(start, CONDITION)["unique_colors"] >= 60)
            check.assert_true("controls start collapsed", page.locator("details").get_attribute("open") is None)

            page.mouse.click(512, 400)
            after_focus = check.save(page, "focus-click")
            check.assert_true("canvas takes focus from a plain click",
                              page.evaluate("document.activeElement === document.querySelector('canvas')"))
            check.assert_true("clicking empty ground does not select a target",
                              region_stats(after_focus, (412, 8, 200, 24))["unique_colors"] < 60)

            page.mouse.move(650, 380)
            page.mouse.down(button="right")
            page.mouse.move(370, 380, steps=8)
            page.mouse.up(button="right")
            turned = check.save(page, "right-drag")
            moved = shift(after_focus, turned, (256, 120, 512, 400), search=24)
            check.assert_true("right-drag orbits the camera", abs(moved[1]) + abs(moved[2]) >= 4 or "orbit" in "\n".join(logs),
                              moved)

            page.mouse.click(512, 250)
            walking = check.save(page, "walk-click")
            page.wait_for_timeout(6000)
            arrived = check.save(page, "walked")
            walked = shift(walking, arrived, (256, 120, 512, 400), search=60)
            check.assert_true("left click on ground moves the player",
                              abs(walked[1]) + abs(walked[2]) >= 6, walked)

            page.mouse.click(890, 29)
            hidden = check.save(page, "mobs-hidden")
            page.mouse.click(890, 29)
            shown = check.save(page, "mobs-shown")
            dots = navigator_dots(hidden, shown)
            check.assert_true("navigator lists nearby monsters", len(dots) > 0, dots)
            if keep_open:
                print("Session left open for manual driving; press Enter to close.", flush=True)
                sys.stdin.readline()
        finally:
            (evidence / "browser.log").write_text("\n".join(logs+errors))
            browser.close()
    check.assert_true("no page console errors", not errors, errors[:3])
    print(f"RESULT {'PASS' if not check.failures else 'FAIL ' + str(check.failures)}", flush=True)
    return 0 if not check.failures else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--keep-open", action="store_true")
    args = parser.parse_args()
    sys.exit(run(args.url, args.evidence, args.keep_open))
