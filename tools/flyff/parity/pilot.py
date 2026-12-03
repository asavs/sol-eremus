"""Let a pilot play a scenario by sight: a hidden browser page it sees through screenshots and drives with
ordinary mouse and keyboard input, while the engine telemetry is written to the trace exactly as runner.py does.

  python3 tools/flyff/parity/pilot.py serve URL SCENARIOS_JSON OUTPUT_DIR --build COMMIT --run-id ID --port PORT
  python3 tools/flyff/parity/pilot.py PORT COMMAND [ARGS...]

Commands, coordinates in the 1024x768 game canvas:
  begin ID             open ID's trace; prints its goal, preconditions and the scripted steps as hints
  look                 screenshot of the canvas (prints its path) and what the HUD shows
  click X Y [right]    move, press, release      double X Y      two left clicks
  drag X1 Y1 X2 Y2 [right]                       key NAME [N]    press a key N times (Escape, Enter, w, F1...)
  hold NAME MS         hold a key                type TEXT       type into the focused edit box
  wait MS              let the game run
  state                trimmed text state (ids and numbers) plus the events since the previous state call
  walkto X Z [STOP_M]  walk there with runner.py's route and approach (an open scenario records it)
  attack I             click live mover I from state's movers list twice: select, then attack
  script               play ID's scripted inputs with runner.py (wall probes, timed gates, hit counts)
  replay TRACE         replay the pilot inputs of an earlier successful trace with their timing; if the
                       goal is not met afterwards, carry on by sight and the new run becomes the replay
  end [completed|gave_up|blocked]                close the trace and print "<ID> played in N s, ended <reason>"

The page is headless; nothing appears on the real screen and the real cursor is never moved. Nothing but
input reaches the game: there are no debug commands.
"""

import argparse
import json
import queue
import sys
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import common  # noqa: E402


def hud(snap):
    p = snap["player"]
    return {"pos": [round(p["pos"]["x"], 1), round(p["pos"]["z"], 1)], "level": p.get("level"), "hp": p.get("hp"),
            "penya": p.get("penya"), "motion": p.get("motion"), "windows": snap["windows"]["open"],
            "dialog_npc": snap["dialog"].get("npc")}


def text_state(snap):
    p, d, ui = snap["player"], snap["dialog"], snap["ui"]
    movers = snap.get("movers") or {"list": [], "target": -1, "kills": None}
    target = next((m for m in movers["list"] if m["i"] == movers["target"]), None)
    keep = ("pos", "angle", "level", "exp", "hp", "hp_max", "mp", "mp_max", "fp", "fp_max", "motion", "dead", "penya",
            "buffs", "buff_remaining_ms", "stats", "skill_points")
    return {"player": {k: p[k] for k in keep if k in p},
            "target": target and {"kind": "mover", "i": target["i"], "id": target["id"], "hp_pct": target["hp_pct"]},
            "movers": movers["list"], "kills": movers["kills"],
            "inventory": (snap.get("inventory") or {}).get("bag"), "taskbar": snap.get("taskbar"),
            "quests": snap.get("quests"), "skills": snap.get("skills"),
            "windows": {"open": snap["windows"]["open"], "rects": snap["windows"].get("rects", {})},
            "dialog": {"npc": d.get("npc"), "keys_shown": d.get("keys_shown"), "say_ids": d.get("say_ids"),
                       "keys": ui.get("dialog_keys"), "answers": ui.get("dialog_answers"), "close": ui.get("dialog_close")},
            "npcs": [{"key": n["key"], "x": n["x"], "z": n["z"], "rect": n["rect"]} for n in snap["npcs"]]}


def text_events(before, after):
    out = [{"event": name, **args} for name, args in common.events_between(before, after)]
    pb, pa = before["player"], after["player"]
    if pa["hp"] < pb["hp"]:
        out.append({"event": "hit_taken", "amount": pb["hp"] - pa["hp"]})
    if pa["hp"] <= 0 < pb["hp"]:
        out.append({"event": "death"})
    mb = {m["i"]: m for m in (before.get("movers") or {}).get("list", [])}
    for m in (after.get("movers") or {}).get("list", []):
        if m["i"] in mb and m["hp_pct"] < mb[m["i"]]["hp_pct"]:
            out.append({"event": "hit_dealt", "i": m["i"], "id": m["id"], "hp_pct": m["hp_pct"]})
    kb, ka = (before.get("movers") or {}).get("kills"), (after.get("movers") or {}).get("kills")
    if kb is not None and ka is not None and ka > kb:
        out.append({"event": "kill", "count": ka - kb})
    bag_b, bag_a = (before.get("inventory") or {}).get("bag") or {}, (after.get("inventory") or {}).get("bag") or {}
    out += [{"event": "item_gained", "item": k, "count": n - bag_b.get(k, 0)} for k, n in bag_a.items() if n > bag_b.get(k, 0)]
    return out


def serve(args):
    import runner
    from playwright.sync_api import sync_playwright
    doc = {s["id"]: s for s in json.loads(args.scenarios.read_text())["scenarios"]}
    args.output.mkdir(parents=True, exist_ok=True)
    shots = args.output / f"pilot.{args.run_id}"
    shots.mkdir(exist_ok=True)
    inbox = queue.Queue()

    class Handler(BaseHTTPRequestHandler):
        def do_POST(self):
            reply = queue.Queue()
            inbox.put((json.loads(self.rfile.read(int(self.headers["Content-Length"]))), reply))
            body = json.dumps(reply.get()).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    header = {"schema": runner.common.SCHEMA, "scenarios_sha256": runner.common.sha256_file(args.scenarios),
              "run_id": args.run_id,
              "build": {"client": f"Kaigen {args.build} (web, Chromium {args.gpu}, pilot by sight)",
                        "server": f"Kaigen {args.build} (in-client simulation)", "data_manifest_sha256": None},
              "account_authority": None, "character": None,
              "client": {"resolution": None, "windowed": True, "interface_mode": None, "fresh_option_file": None,
                         "option_file": None},
              "uncaptured": runner.common.ORIGINAL_UNCAPTURED + runner.common.KAIGEN_UNWIRED,
              "server_config": {"exp_rate": 1.0, "drop_rate": 1.0, "penya_rate": 1.0, "active_events": []},
              "fixture_used": False, "capture": {"state_hz": 4, "source": "engine"}}

    with sync_playwright() as pw:
        browser = pw.chromium.launch(
            headless=True, executable_path=runner.os.environ.get("CHROMIUM_PATH") or runner.shutil.which("chromium"),
            args=runner.GPU[args.gpu] + [
            "--enable-unsafe-webgpu", "--ignore-gpu-blocklist", "--disable-gpu-watchdog",
            "--autoplay-policy=document-user-activation-required"])
        page = browser.new_page(viewport={"width": 1024, "height": 768}, device_scale_factor=1)
        game = runner.Game(page)
        page.goto(args.url, wait_until="domcontentloaded", timeout=120000)
        page.wait_for_function("() => ['ready', 'unverified'].includes(document.body.dataset.state)", timeout=180000)
        box = page.locator("canvas").bounding_box()
        page.set_viewport_size({"width": 2048 - int(box["width"]), "height": 1536 - int(box["height"])})
        page.wait_for_timeout(3000)
        box = page.locator("canvas").bounding_box()
        game.offset = (box["x"], box["y"])
        game.fresh(120)
        print(f"pilot ready on 127.0.0.1:{args.port}", flush=True)
        cur = {"trace": None, "id": None, "t0": 0, "n": 0, "prev": game.latest(), "events": []}

        def on_snap(snap):
            if cur["prev"] is not None:
                cur["events"] += text_events(cur["prev"], snap)
                del cur["events"][:-200]
            cur["prev"] = snap
            if cur["trace"]:
                cur["trace"].snapshot(snap)

        game.listener = on_snap

        def record(action, **extra):
            if cur["trace"]:
                cur["trace"].input(-1, {"action": action, "target": extra.pop("target", None),
                                        "key": extra.pop("key", None), "button": extra.pop("button", None)},
                                   harness=extra.pop("harness", "pilot by sight"), **extra)

        def handle(cmd, a):
            ox, oy = game.offset
            if cmd == "begin":
                if cur["trace"]:
                    return {"error": f"end {cur['id']} first"}
                s = doc[a[0]]
                trace = runner.Trace(args.output / f"{s['id']}.kaigen.{args.run_id}.trace.jsonl",
                                     dict(header, scenario_id=s["id"], client=dict(header["client"], resolution=game.latest()["ui"]["size"])))
                trace.snapshot(game.fresh(), checkpoint=True)
                game.listener = on_snap
                cur.update(trace=trace, id=s["id"], t0=time.monotonic())
                return {"id": s["id"], "intent": s.get("intent"), "preconditions": s.get("preconditions"),
                        "scripted_steps": [{k: v for k, v in i.items() if k in ("action", "target", "key", "ms", "text", "note", "predicate", "x", "z")}
                                           for i in s["inputs"]]}
            if cmd == "look":
                cur["n"] += 1
                path = shots / f"{cur['id'] or 'idle'}-{cur['n']:04d}.png"
                page.locator("canvas").screenshot(path=path, timeout=60000)
                return {"screenshot": str(path), "hud": hud(game.fresh())}
            if cmd in ("click", "double"):
                x, y, button = int(a[0]), int(a[1]), (a[2] if len(a) > 2 else "left")
                record("double_click" if cmd == "double" else "click", button=button, x=x, y=y)
                for _ in range(2 if cmd == "double" else 1):
                    page.mouse.move(ox + x, oy + y)
                    game.pump(150)
                    page.mouse.down(button=button)
                    game.pump(250)
                    page.mouse.up(button=button)
                    game.pump(150)
            elif cmd == "drag":
                x1, y1, x2, y2 = map(int, a[:4])
                button = a[4] if len(a) > 4 else "left"
                record("drag", button=button, x=x1, y=y1, to=[x2, y2])
                page.mouse.move(ox + x1, oy + y1)
                game.pump(200)
                page.mouse.down(button=button)
                game.pump(400)
                page.mouse.move(ox + x2, oy + y2, steps=12)
                game.pump(400)
                page.mouse.up(button=button)
            elif cmd == "key":
                key = runner.KEYS.get(a[0], a[0])
                for _ in range(int(a[1]) if len(a) > 1 else 1):
                    record("press_key", key=key)
                    page.keyboard.down(key)
                    game.pump(200)
                    page.keyboard.up(key)
                    game.pump(150)
            elif cmd == "hold":
                key = runner.KEYS.get(a[0], a[0])
                record("hold_key", key=key, ms=int(a[1]))
                page.keyboard.down(key)
                game.pump(int(a[1]))
                page.keyboard.up(key)
            elif cmd == "type":
                record("type_text", text_len=len(" ".join(a)))
                for ch in " ".join(a):
                    page.keyboard.press(ch)
                    game.pump(120)
            elif cmd == "wait":
                record("wait", ms=int(a[0]))
                game.pump(int(a[0]))
            elif cmd == "replay":
                recs = [json.loads(l) for l in open(a[0])]
                recs = [r for r in recs if r.get("rec") == "input" and r.get("harness") in ("pilot by sight", "pilot replay")]
                last = None
                for r in recs:
                    if last is not None:
                        game.pump(max(0, r["t_ms"] - last))
                    last = r["t_ms"]
                    record(r["action"], target=r.get("target"), key=r.get("key"), button=r.get("button"), harness="pilot replay",
                           **{k: r[k] for k in ("x", "y", "to", "ms") if r.get(k) is not None})
                    if r["action"] in ("click", "double_click"):
                        for _ in range(2 if r["action"] == "double_click" else 1):
                            page.mouse.move(ox + r["x"], oy + r["y"])
                            game.pump(150)
                            page.mouse.down(button=r["button"] or "left")
                            game.pump(250)
                            page.mouse.up(button=r["button"] or "left")
                    elif r["action"] == "drag":
                        page.mouse.move(ox + r["x"], oy + r["y"])
                        page.mouse.down(button=r["button"] or "left")
                        game.pump(400)
                        page.mouse.move(ox + r["to"][0], oy + r["to"][1], steps=12)
                        game.pump(400)
                        page.mouse.up(button=r["button"] or "left")
                    elif r["action"] in ("press_key", "hold_key"):
                        page.keyboard.down(r["key"])
                        game.pump(r.get("ms") or 200)
                        page.keyboard.up(r["key"])
            elif cmd == "script":
                runner.Runner(game, cur["trace"], shots, doc[cur["id"]], args.route).play()
                game.listener = on_snap
            elif cmd == "state":
                out = text_state(game.fresh())
                out["events"], cur["events"] = cur["events"], []
                return out
            elif cmd == "walkto":
                if not cur["trace"]:
                    return {"error": "begin a scenario first; the walk is recorded in its trace"}
                walker = runner.Runner(game, cur["trace"], shots, doc[cur["id"]], args.route)
                ok = walker.walk_to(-1, {"action": "walk_to", "x": float(a[0]), "z": float(a[1]),
                                         "stop_within_m": float(a[2]) if len(a) > 2 else 3.0})
                game.listener = on_snap
                return {"arrived": bool(ok), "ended": walker.ended, "hud": hud(game.fresh())}
            elif cmd == "attack":
                m = next((m for m in (game.fresh().get("movers") or {}).get("list", []) if m["i"] == int(a[0])), None)
                if not m or m["screen"][0] < 0:
                    return {"error": "mover not live or not on screen"}
                for _ in range(2):
                    m = next((x for x in (game.fresh().get("movers") or {}).get("list", []) if x["i"] == int(a[0])), m)
                    record("click", target=f"mover:{m['id']}", button="left", x=m["screen"][0], y=m["screen"][1])
                    page.mouse.move(ox + m["screen"][0], oy + m["screen"][1])
                    game.pump(150)
                    page.mouse.down()
                    game.pump(250)
                    page.mouse.up()
                    game.pump(600)
            elif cmd == "end":
                reason = a[0] if a else "completed"
                game.pump(1000)
                cur["trace"].snapshot(game.fresh(), checkpoint=True)
                cur["trace"].close()
                cur["trace"] = None
                line = f"{cur['id']} played in {time.monotonic() - cur['t0']:.0f} s, ended {reason}"
                print(line, flush=True)
                cur.update(trace=None, id=None)
                return {"done": line}
            else:
                return {"error": f"unknown command {cmd}"}
            game.pump(300)
            return {"hud": hud(game.fresh())}

        while True:
            try:
                (msg, reply) = inbox.get_nowait()
            except queue.Empty:
                game.pump(100)
                continue
            if msg["cmd"] == "quit":
                reply.put({"bye": True})
                break
            try:
                reply.put(handle(msg["cmd"], msg["args"]))
            except Exception as error:
                reply.put({"error": repr(error)})
        browser.close()


def main():
    if len(sys.argv) > 2 and sys.argv[1].isdigit():
        body = json.dumps({"cmd": sys.argv[2], "args": sys.argv[3:]}).encode()
        req = urllib.request.Request(f"http://127.0.0.1:{sys.argv[1]}/", body, {"Content-Type": "application/json"})
        print(urllib.request.urlopen(req, timeout=3600).read().decode())
        return
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("mode", choices=["serve"])
    ap.add_argument("url")
    ap.add_argument("scenarios", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--build", required=True)
    ap.add_argument("--run-id", required=True)
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--route")
    ap.add_argument("--gpu", choices=["metal", "swiftshader"], default="metal" if sys.platform == "darwin" else "swiftshader")
    serve(ap.parse_args())


if __name__ == "__main__":
    main()
