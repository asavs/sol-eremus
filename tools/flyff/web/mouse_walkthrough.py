"""Drive a fresh delivered game through visible frames and ordinary inputs.

Run with URL and a NEW private directory outside the source tree. Inspect
00-start.png, then give one command per line on stdin (also accepts a replay
file via shell redirection). Coordinates are page pixels. Every input captures
a numbered frame. Do not replay world clicks blindly: wandering targets can
move; inspect the preceding capture and adjust the click if necessary.

click X Y | rightdrag X1 Y1 X2 Y2 | drag X1 Y1 X2 Y2 | press KEY | hold KEY MS
wait MS | wheel DY | move X Y | shot
expect-log SUBSTRING | note OBSERVATION | quit
"""

import argparse
import json
import os
from pathlib import Path
import shutil
import sys
import time
from datetime import datetime, timezone

import numpy as np
from PIL import Image, ImageStat
from playwright.sync_api import sync_playwright

PANEL_CELLS = 32


def clock():
    return datetime.now(timezone.utc).isoformat(timespec="milliseconds")


def cell_change(previous, current, threshold=12):
    """Cells that changed against the first frame, so a new panel is measurable."""
    a = np.asarray(Image.open(previous).convert("RGB"), dtype=np.float32)
    b = np.asarray(Image.open(current).convert("RGB"), dtype=np.float32)
    step = a.shape[1] // PANEL_CELLS
    rows, cols = a.shape[0] // step, PANEL_CELLS
    a = a[:rows*step, :cols*step].reshape(rows, step, cols, step, 3).mean(axis=(1, 3))
    b = b[:rows*step, :cols*step].reshape(rows, step, cols, step, 3).mean(axis=(1, 3))
    changed = np.abs(a-b).max(axis=2) > threshold
    if not changed.any():
        return dict(cells=0, fraction=0.0, box=None)
    ys, xs = np.nonzero(changed)
    return dict(cells=int(changed.sum()), fraction=round(float(changed.mean()), 3),
                box=[int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max())])


def walk(url, output):
    os.umask(0o077)
    output.mkdir(mode=0o700, parents=True, exist_ok=False)
    with sync_playwright() as pw, (output / "trace.jsonl").open("x", buffering=1) as trace:
        browser = pw.chromium.launch(
            executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"),
            args=["--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--enable-features=Vulkan",
                  "--use-vulkan=swiftshader", "--use-angle=swiftshader", "--enable-unsafe-swiftshader",
                  "--disable-gpu-watchdog", "--autoplay-policy=document-user-activation-required"])
        start = time.monotonic()
        logs, errors, failures = [], [], []

        def record(event, value, **extra):
            trace.write(json.dumps(dict(clock=clock(), t=round(time.monotonic()-start, 3), event=event,
                                        value=value, **extra))+"\n")

        try:
            page = browser.new_page(viewport={"width": 1024, "height": 768}, device_scale_factor=1)

            def console(msg):
                logs.append(msg.text)
                record("console", msg.text)
                if msg.type == "error" or "GPUValidationError" in msg.text:
                    errors.append(msg.text)
            page.on("console", console)
            page.on("pageerror", lambda err: errors.append(str(err)))
            page.on("response", lambda res: errors.append(f"HTTP {res.status}") if res.status >= 400 else None)
            record("browser", browser.version)
            page.goto(url, wait_until="domcontentloaded", timeout=120000)
            page.locator("body[data-state]").wait_for(timeout=150000)
            if page.locator("body").get_attribute("data-state") != "running":
                raise RuntimeError(page.locator("output").inner_text())

            def capture(name):
                for attempt in range(3):
                    try:
                        page.screenshot(path=output / name, timeout=180000)
                        break
                    except Exception as error:
                        record("capture-retry", f"{attempt}: {error}".splitlines()[0])
                extra = {}
                reference = output / "00-start.png"
                if name != reference.name and reference.exists():
                    extra["screen"] = cell_change(str(reference), str(output / name))
                frames_seen = sorted(p for p in output.glob("*.png") if p.name != name)
                if frames_seen:
                    extra["scene"] = cell_change(str(frames_seen[-1]), str(output / name))
                record("frame", name, **extra)
                print(name, extra.get("screen", ""), flush=True)

            deadline = time.monotonic()+240
            while True:
                try:
                    page.screenshot(path=output / "00-start.png", timeout=180000)
                except Exception as error:
                    if time.monotonic() > deadline:
                        raise RuntimeError(f"no frame from the page: {error}".splitlines()[0])
                    page.wait_for_timeout(4000)
                    continue
                with Image.open(output / "00-start.png") as image:
                    sample = image.crop((256, 100, 768, 620)).convert("RGB").resize((40,40))
                    if len(sample.getcolors(1600)) > 64 and max(ImageStat.Stat(sample).stddev) > 6:
                        break
                if time.monotonic() > deadline:
                    raise RuntimeError("No rendered world in first frame")
                page.wait_for_timeout(4000)
            record("frame", "00-start.png")
            print("00-start.png", flush=True)
            for i, line in enumerate(sys.stdin, 1):
                command, *args = line.strip().split()
                record("command", line.strip())
                if command == "quit":
                    break
                if command == "note":
                    continue
                if command == "expect-log":
                    needle = " ".join(args)
                    passed = any(needle in msg for msg in logs)
                    record("check", dict(fragment=needle, passed=passed))
                    if not passed:
                        failures.append(needle)
                    continue
                if command == "click":
                    page.mouse.move(*map(int,args))
                    page.mouse.down()
                    page.wait_for_timeout(250)
                    page.mouse.up()
                elif command == "rightdrag":
                    x1,y1,x2,y2 = map(int,args)
                    page.mouse.move(x1,y1)
                    page.mouse.down(button="right")
                    page.wait_for_timeout(200)
                    page.mouse.move(x2,y2,steps=12)
                    page.wait_for_timeout(200)
                    page.mouse.up(button="right")
                elif command == "hold" and args[0] in {"w","a","s","d","e","Escape"}:
                    page.keyboard.down(args[0])
                    page.wait_for_timeout(int(args[1]))
                    page.keyboard.up(args[0])
                elif command == "press":
                    page.keyboard.down(args[0])
                    page.wait_for_timeout(80)
                    page.keyboard.up(args[0])
                elif command == "move":
                    page.mouse.move(*map(int,args))
                elif command == "wheel":
                    page.mouse.move(512, 400)
                    page.mouse.wheel(0, int(args[0]))
                elif command == "drag":
                    x1,y1,x2,y2 = map(int,args)
                    page.mouse.move(x1,y1)
                    page.mouse.down()
                    page.wait_for_timeout(250)
                    page.mouse.move(x2,y2,steps=12)
                    page.wait_for_timeout(250)
                    page.mouse.up()
                elif command == "wait":
                    page.wait_for_timeout(int(args[0]))
                elif command != "shot":
                    raise ValueError(f"Unknown walkthrough command: {command}")
                page.wait_for_timeout(350)
                capture(f"{i:02}-{command}.png")
            if errors or failures or page.locator("body").get_attribute("data-state") != "running":
                raise RuntimeError(f"{len(errors)} browser errors; unmet observations: {failures}")
        finally:
            (output / "browser.log").write_text("\n".join(logs+errors))
            browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url")
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    walk(options.url, options.output)
