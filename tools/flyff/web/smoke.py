"""Exercise the private game in a real WebGPU Chromium on this machine only."""

import argparse
import collections
import json
import os
from pathlib import Path
import shutil
import threading
import time
from urllib.parse import urlsplit

from PIL import Image, ImageStat
from playwright.sync_api import sync_playwright
from serve import make_server


def check(bundle):
    os.umask(0o077)
    evidence = bundle.parent / "web-evidence"
    evidence.mkdir(mode=0o700, exist_ok=True)
    lines, errors = [], []
    statuses = collections.Counter()
    with make_server(bundle) as server, sync_playwright() as pw:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        origin = f"http://127.0.0.1:{server.server_port}"
        browser = pw.chromium.launch(executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"), args=[
            "--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--autoplay-policy=document-user-activation-required",
            "--enable-features=Vulkan", "--use-vulkan=swiftshader", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--disable-gpu-watchdog",
        ])
        try:
            context = browser.new_context(viewport={"width": 800, "height": 480})
            context.add_init_script("""
                window.AudioContext = class extends AudioContext {
                    constructor(...args) { super(...args); window.testAudio = this; }
                };
            """)
            page = context.new_page()

            def log(level, text):
                lines.append(f"{level}: {text}")
                if level in {"error", "pageerror"} or "GPUValidationError" in text or "[T0: ERROR" in text:
                    errors.append(text)

            page.on("console", lambda msg: log(msg.type, msg.text))
            page.on("pageerror", lambda err: log("pageerror", str(err)))
            page.on("response", lambda res: statuses.update([res.status]))
            context.on("request", lambda req: log("error", "off-origin HTTP request")
                       if req.url.startswith(("https:", "http:")) and not req.url.startswith(origin + "/") else None)
            page.on("requestfailed", lambda req: log("error", f"{req.failure} {urlsplit(req.url).path}"))
            page.goto(origin)
            if page.evaluate("document.body.dataset.state") != "booting":
                raise RuntimeError("the page left its loading state before the game booted")
            if page.evaluate("getComputedStyle(document.querySelector('canvas')).pointerEvents") != "none":
                raise RuntimeError("the canvas accepts input before the world is ready")
            def until(expression, seconds):
                deadline = time.monotonic() + seconds
                while time.monotonic() < deadline:
                    if page.evaluate(expression):
                        return
                    page.wait_for_timeout(250)
                raise RuntimeError(f"Timed out: {expression}")

            until("document.body.dataset.state !== 'booting'", 150)
            if page.locator("body").get_attribute("data-state") != "ready":
                raise RuntimeError(page.locator("#loading-detail").inner_text())
            until("!!window.testAudio", 150)
            booted = page.evaluate("window.testBooted") or {}
            if booted.get("state") != "booting":
                raise RuntimeError("loading cover removed at the first frame, before the native ready signal")
            ready_signal = page.evaluate("window.testPlayable") or {}
            page.locator("canvas").screenshot(path=evidence / "reveal.png", timeout=45000)
            with Image.open(evidence / "reveal.png") as img:
                pixels = img.convert("L").resize((160, 90))
                dark = sum(1 for value in pixels.getdata() if value < 12) / (160 * 90)
            reveal_wait_ms = round(ready_signal.get("atMs", 0) - booted.get("atMs", 0))
            if ready_signal.get("terrain") != 1 or ready_signal.get("frame", 0) < 2:
                raise RuntimeError(f"unexpected readiness signal: {ready_signal}")
            if not page.evaluate("document.querySelector('#loading').offsetParent === null"):
                raise RuntimeError("loading overlay still covers a revealed game")
            initial = page.evaluate("testAudio.state")
            if initial == "running":
                page.evaluate("testAudio.suspend()")
            before = page.evaluate("testAudio.state")
            page.mouse.click(400, 240)
            until("testAudio.state === 'running'", 30)
            if not page.evaluate("document.activeElement === document.querySelector('canvas')"):
                raise RuntimeError("click did not focus canvas")
            if page.locator("details").get_attribute("open") is not None:
                raise RuntimeError("controls did not start collapsed")
            scope_ok = page.evaluate("""
                () => {
                    const canvas = document.querySelector('canvas'), summary = document.querySelector('summary');
                    const test = (el, code) => el.dispatchEvent(new KeyboardEvent('keydown', {code, bubbles:true, cancelable:true}));
                    const menu = el => el.dispatchEvent(new MouseEvent('contextmenu', {bubbles:true, cancelable:true}));
                    const keys = ['Tab','Space', ...Array.from({length:10},(_,i)=>'F'+(i+1))];
                    const stop = e => e.stopPropagation();
                    document.addEventListener('keydown', stop);
                    const blocked = keys.every(key => !test(canvas, key)) && !menu(canvas);
                    summary.focus();
                    const native = keys.every(key => test(summary, key)) && menu(summary);
                    document.removeEventListener('keydown', stop);
                    canvas.focus();
                    return blocked && native;
                }
            """)
            if not scope_ok:
                raise RuntimeError("canvas-only browser key suppression failed")
            page.wait_for_timeout(5000)
            stats = []
            for name in ("first", "second"):
                path = evidence / f"{name}.png"
                deadline = time.monotonic() + 70
                while True:
                    if page.locator("body").get_attribute("data-state") == "failed":
                        raise RuntimeError(page.locator("#loading-detail").inner_text())
                    page.locator("canvas").screenshot(path=path, timeout=45000)
                    with Image.open(path) as img:
                        thumb = img.convert("RGB").resize((64, 40))
                        sample = (len(thumb.getcolors(2560)), max(ImageStat.Stat(thumb).stddev))
                    if sample[0] >= 32 and sample[1] >= 4 or time.monotonic() >= deadline:
                        stats.append(sample)
                        break
                    page.wait_for_timeout(2000)
                page.wait_for_timeout(20000 if name == "first" else 1000)
            result = {
                "chrome": browser.version, "secure_isolated_webgpu": page.evaluate("isSecureContext && crossOriginIsolated && !!navigator.gpu"),
                "audio_initial": initial, "audio_before_gesture": before, "audio_after": page.evaluate("testAudio.state"), "frame_color_stats": stats,
                "state": page.locator("body").get_attribute("data-state"), "ready_signal": ready_signal,
                "reveal_wait_ms": reveal_wait_ms, "reveal_black_fraction": round(dark, 3), "controls_scope": scope_ok,
                "errors": len(errors), "status_counts": dict(statuses),
            }
            print(json.dumps(result), flush=True)
            if errors or any(status >= 400 for status in statuses) or before != "suspended" or result["state"] != "ready" or not result["secure_isolated_webgpu"] or any(colors < 32 or contrast < 4 for colors, contrast in stats) or dark > 0.5:
                raise RuntimeError("Browser smoke failed; inspect the private evidence")
        finally:
            (evidence / "console.log").write_text("\n".join(lines))
            browser.close()
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    check(parser.parse_args().bundle)
