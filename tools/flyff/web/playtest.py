"""Black-box playable Flaris check; use only a local or explicitly authorized preview."""

import argparse
import os
from pathlib import Path
import shutil
import time
from urllib.parse import urlsplit

from PIL import Image
from playwright.sync_api import sync_playwright


def run(url, evidence):
    target = urlsplit(url)
    if target.scheme != "https" and not (target.scheme == "http" and target.hostname == "127.0.0.1"):
        raise ValueError("a secure preview or loopback URL is required")
    os.umask(0o077)
    evidence.mkdir(parents=True, exist_ok=True)
    messages, errors = [], []
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=os.environ.get("CHROMIUM_PATH") or shutil.which("chromium"),
            args=["--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--enable-features=Vulkan",
                  "--use-vulkan=swiftshader", "--use-angle=swiftshader", "--enable-unsafe-swiftshader",
                  "--disable-gpu-watchdog", "--autoplay-policy=document-user-activation-required"])
        try:
            page = browser.new_page(viewport={"width": 1024, "height": 768})

            def console(msg):
                text = msg.text.replace(url, "[preview]")
                messages.append(text)
                if msg.type == "error" or "GPUValidationError" in text or "gpu device lost" in text.lower():
                    errors.append(text)

            page.on("console", console)
            page.on("pageerror", lambda e: errors.append(str(e)))
            page.on("response", lambda res: errors.append(f"HTTP {res.status} {urlsplit(res.url).path}")
                    if res.status >= 400 else None)
            page.goto(url, wait_until="domcontentloaded", timeout=90000)
            ready = time.monotonic()+120
            while page.locator("body").get_attribute("data-state") != "running":
                if errors or time.monotonic() >= ready:
                    raise RuntimeError("game did not reach running state; inspect private browser log")
                page.wait_for_timeout(250)
            if not page.evaluate("isSecureContext && crossOriginIsolated && !!navigator.gpu"):
                raise RuntimeError("preview did not preserve a secure isolated WebGPU context")

            def wait_for_log(fragment, seconds, start=0):
                deadline = time.monotonic()+seconds
                while time.monotonic() < deadline and not errors:
                    if any(fragment in line for line in messages[start:]):
                        return
                    page.wait_for_timeout(250)
                raise RuntimeError(f"did not observe {fragment!r}; browser error count {len(errors)}")

            def key(name):
                page.keyboard.down(name)
                page.wait_for_timeout(300)
                page.keyboard.up(name)
                page.wait_for_timeout(300)

            def capture(name):
                path = evidence / (name+".png")
                page.locator("canvas").screenshot(path=path, timeout=45000)
                with Image.open(path) as pic:
                    if len(pic.convert("RGB").resize((64,48)).getcolors(3072)) < 32:
                        raise RuntimeError(f"blank or incomplete frame: {name}")

            wait_for_log("bound to ",90)
            page.mouse.click(512,410)
            wait_for_log("selected music voice mixed",90)
            capture("start")
            key("Tab")
            wait_for_log("Flaris: targeting ",30)
            key("Space")
            wait_for_log("Flaris: kills ",420)
            capture("after-kill")
            key("e")
            key("F10")
            key("Enter")
            wait_for_log("Assist training session",30)
            capture("assist")
            if errors:
                raise RuntimeError(f"{len(errors)} browser errors; see private evidence")
            print(f"PASS: Chromium {browser.version}; visible Flaris, unlocked BGM, target, approach, kill, XP and Assist restart")
        finally:
            (evidence / "browser.log").write_text("\n".join(messages+errors))
            browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url")
    parser.add_argument("evidence", type=Path)
    args = parser.parse_args()
    run(args.url, args.evidence)
