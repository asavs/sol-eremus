"""Session smoke test for the FlyFF town on a dedicated server, driven by timed engine `--commands` input.

  python3 tools/flyff/session_smoke.py OUT_DIR [--project .flyff-build/project] [--checks 12,3] [--tries 6]

Every action is a scripted engine command at a fixed time (touch, key, screenshot); nothing reads the
screen and decides what to do next. Run it in a private prepared project (see README.md): it starts
--server --offscreen on a fresh roster in OUT_DIR, joins clients on its tickets and judges the
run from the server log and the clients' "Flaris: parity" lines. Its logs and screenshots show pack
content, so keep OUT_DIR private.

Checks (each needs fresh level-one characters, which a fresh roster gives):
  12  dragging a sword into the bag at 0 Penya opens the funds dialog; dismiss it, then sell the
      biscuit (+8), buy the Wooden Sword (-8), restart the server on the same roster and rejoin on a new
      ticket: the same character comes back with the sword and 0 Penya
  13  dragging a Long Sword at 0 Penya opens the dismissible funds dialog without confirming or buying
  3   client A kills a Small Aibatt and both clients see its Penya; client B clicks it inside the 7 s loot
      priority and is refused with "Another player has priority on this item.", then takes it after 7 s

Client B is a copy of the binary named <binary>-b: the engine keeps app data per executable name, so the
copy has its own guest key and joins as a second character. Click positions assume a 1280x720 canvas and
the native Flaris start. Check 3 runs both clients with --fixed-dt, whose game time runs about twice real
time on a 120 Hz display, while loot priority and combat run on the server's real-time clock and dice; so
it retries and prints every try.
"""

import argparse
import json
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path


def taps(*points):
    return ";".join(f"{t}:touch_start:{x},{y};{round(t + .1, 1)}:touch_end" for t, x, y in points)


def drag(t, start, *moves):
    steps = [f"{t}:touch_start:{start[0]},{start[1]}"]
    steps += [f"{round(t + .2 * (i + 1), 1)}:touch_move:{x},{y}" for i, (x, y) in enumerate(moves)]
    return ";".join(steps + [f"{round(t + .2 * (len(moves) + 1), 1)}:touch_end"])


# guide Next, land clicks to Luda at the Flaris start, a click on Luda and the Trade menu item
SHOP = taps((3.0, 841, 305), (7.3, 664, 302), (11.5, 640, 302), (15.7, 640, 302), (19.9, 1063, 336),
            (23.6, 1198, 367), (28.0, 992, 343), (30.5, 1101, 326))
SWORD, TO_BAG, BUY_OK = (790, 368), [(850, 390), (1000, 420), (1100, 450)], (588, 412)
BISCUIT, TO_SHOP, SELL_OK = (1084, 576), [(1000, 500), (900, 450), (850, 450)], (584, 408)
FUNDS_OK = (638, 404)
SCRIPT_1 = ";".join([
    SHOP, "32.5:screenshot:shots/c1_shop.png",
    drag(33, SWORD, *TO_BAG), "34.6:screenshot:shots/c1_refused.png", taps((35.0, *FUNDS_OK)),
    drag(37, BISCUIT, *TO_SHOP), "38.8:screenshot:shots/c2_sellconfirm.png",
    taps((39.5, *SELL_OK)), "40.8:screenshot:shots/c2_sold.png",
    drag(41.5, SWORD, *TO_BAG), "43.2:screenshot:shots/c2_buyconfirm.png",
    taps((43.5, *BUY_OK)), "45:screenshot:shots/c2_bought.png", "46:quit"])
SCRIPT_2 = "8:screenshot:shots/c2_rejoin.png;9:quit"
# check 13: the guide, then Luda's shop, then the Long Sword dragged into the bag at 0 Penya
SCRIPT_13 = ";".join([SHOP, "32.5:screenshot:shots/c13_shop.png", drag(33, (822, 368), *TO_BAG),
                     "34.6:screenshot:shots/c13_refused.png", taps((35.0, *FUNDS_OK)),
                     "36:screenshot:shots/c13_dismissed.png", "37:quit"])

# check 3 in fixed-dt game time: guide Next, a half turn, then land clicks east to the Small Aibatt field
FIELD = ";".join(["0.2:max_dpr:1", "0.5:frame_rate:60", taps((1.5, 1068, 676)), "3:key_down:Left", "3.7:key_up:Left",
                  taps((5.0, 275, 388), (9.4, 227, 390), (14.0, 159, 400), (18.7, 208, 400), (23.2, 424, 370),
                       (27.5, 546, 361), (31.6, 659, 359), (35.7, 1025, 369), (40.5, 1039, 348), (45.8, 971, 349),
                       (50.9, 903, 350), (57, 1117, 391), (61, 1005, 362), (65, 900, 262))])
# A: select the Small Aibatt that stands alone at (6991,3416), click it again to auto-attack
SCRIPT_A = ";".join([FIELD, taps((70, 940, 302), (72, 940, 302)), "100:screenshot:shots/c3_A_ground.png",
                     "125:screenshot:shots/c3_A_after.png", "130:quit"])
# B joins A_DELAY s before A and waits at (6980,3403), off A's path; it clicks the Penya, then its own feet
SCRIPT_B = ";".join([FIELD, "176:screenshot:shots/c3_B_ground.png", taps((177.2, 970, 331)),
                     "184.5:screenshot:shots/c3_B_refused.png", taps((194, 655, 425)),
                     "198:screenshot:shots/c3_B_taken.png", "210:quit"])

PARITY = re.compile(r"Flaris: parity (\w+) (.*)$")
TICKET = re.compile(r"join \d+: .* --join ([0-9a-f]+)")


def parity(log, key):
    return [json.loads(m.group(2)) for m in map(PARITY.search, log.splitlines()) if m and m.group(1) == key]


def last(log, key):
    values = parity(log, key)
    return values[-1] if values else {}


def funds_box_dismissed(log):
    seen = False
    for sample in parity(log, "windows"):
        windows = sample["open"]
        if any(w.startswith("APP_CONFIRM_") for w in windows):
            return False
        if "APP_MESSAGEBOX" in windows and sample.get("message_box_text") == "Not enough penya.":
            seen = True
        elif seen and "APP_SHOP_" in windows and "APP_MESSAGEBOX" not in windows and not sample.get("message_box_text"):
            return True
    return False


class Session:
    def __init__(self, project, out):
        self.project, self.out, self.server = project, out, None
        system = {"Darwin": "macos", "Linux": "linux", "Windows": "windows"}[platform.system()]
        self.binary = project / "out" / system / "debug" / "sol-eremus"

    def start_server(self, name):
        log = self.out / f"{name}.log"
        self.server = subprocess.Popen([self.binary, "--server", "--offscreen", "--roster", self.out / "roster.hzt"],
                                       cwd=self.project, stdout=log.open("w"), stderr=subprocess.STDOUT)
        for _ in range(80):
            tickets = TICKET.findall(log.read_text(errors="replace"))
            if len(tickets) >= 2:
                return tickets
            time.sleep(.25)
        raise SystemExit(f"{name}: no join tickets in {log}")

    def stop_server(self):
        self.server.send_signal(signal.SIGTERM)
        self.server.wait(timeout=30)

    def client(self, name, binary, ticket, script, extra=()):
        return subprocess.Popen([binary, "--join", ticket, "--window-size", "1280x720", *extra, "--commands", script],
                                cwd=self.project, stdout=(self.out / f"{name}.log").open("w"),
                                stderr=subprocess.STDOUT)

    def text(self, name):
        return (self.out / f"{name}.log").read_text(errors="replace")


def check_12(s):
    t1 = s.start_server("server1")
    s.client("client1", s.binary, t1[0], SCRIPT_1, ["--offscreen"]).wait()
    time.sleep(2)
    s.stop_server()
    t2 = s.start_server("server2")
    s.client("client2", s.binary, t2[1], SCRIPT_2, ["--offscreen"]).wait()
    time.sleep(1)
    s.stop_server()
    c1, c2 = s.text("client1"), s.text("client2")
    penya = [p["penya"] for p in parity(c1, "player")]
    return {
        "1 funds dialog opened and dismissed before the sale": funds_box_dismissed(c1),
        "2 sold the biscuit for 8": 8 in penya,
        "2 bought the sword back to 0": 8 in penya and penya[-1] == 0,
        "2 server1 kept the character": "character 0 kept (level 1, 0 Penya)" in s.text("server1"),
        "2 new ticket after the restart": t1[0] != t2[1],
        "2 server2 plays the same character": "plays character 0 (level 1, 0 Penya)" in s.text("server2"),
        "2 rejoined with the sword and 0 Penya":
            last(c2, "inventory").get("bag", {}).get("II_WEA_SWO_WOODEN") == 1 and last(c2, "player").get("penya") == 0,
    }


def check_13(s):
    t = s.start_server("server")
    s.client("client", s.binary, t[0], SCRIPT_13, ["--offscreen"]).wait()
    time.sleep(1)
    s.stop_server()
    c = s.text("client")
    opened = [app for w in parity(c, "windows") for app in w.get("open", [])]
    return {
        "13 funds dialog opened and dismissed at 0 Penya": funds_box_dismissed(c),
        "13 opened no buy confirm": not any(app.startswith("APP_CONFIRM_BUY") for app in opened),
        "13 nothing bought": all(p.get("penya", 0) == 0 for p in parity(c, "player")) and
                             last(c, "inventory").get("bag", {}).get("II_WEA_SWO_LONG") is None,
    }


def check_3(s, a_delay):
    b_binary = s.binary.with_name(s.binary.name + "-b")
    shutil.copy2(s.binary, b_binary)
    tickets = s.start_server("server")
    b = s.client("clientB", b_binary, tickets[1], SCRIPT_B, ["--fixed-dt"])
    time.sleep(a_delay)
    a = s.client("clientA", s.binary, tickets[0], SCRIPT_A, ["--fixed-dt"])
    a.wait()
    b.wait()
    time.sleep(1)
    s.stop_server()
    ca, cb = s.text("clientA"), s.text("clientB")
    coin = lambda log: any(g["item"] == 0 for ground in parity(log, "ground") for g in ground)
    return {
        "3 A killed the Small Aibatt": last(ca, "player").get("exp", 0) > 0,
        "3 A sees the Penya drop": coin(ca),
        "3 B sees the Penya drop": coin(cb),
        "3 B refused inside the priority": "notice Another player has priority on this item." in cb,
        "3 B took the Penya afterwards": last(cb, "player").get("penya", 0) > 0,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("--project", type=Path, default=Path(".flyff-build/project"))
    ap.add_argument("--checks", default="12,3")
    ap.add_argument("--tries", type=int, default=6, help="attempts for check 3")
    ap.add_argument("--a-delay", type=float, default=40, help="seconds client B runs before client A joins")
    args = ap.parse_args()
    project, results = args.project.resolve(), {}
    for check in args.checks.split(","):
        for attempt in range(1, (args.tries if check == "3" else 1) + 1):
            out = (args.out / f"check{check}-{attempt}").resolve()
            out.mkdir(parents=True, exist_ok=True)
            os.chmod(out, 0o700)
            for suffix in ("", ".bak", ".bad"):
                (out / f"roster.hzt{suffix}").unlink(missing_ok=True)
            s = Session(project, out)
            got = {"12": check_12, "13": check_13}.get(check, lambda s: check_3(s, args.a_delay))(s)
            (out / "shots").mkdir(exist_ok=True)
            for prefix in {"12": ("c1_", "c2_"), "13": ("c13_",), "3": ("c3_",)}[check]:
                for shot in (project / "shots").glob(prefix + "*.png"):
                    shutil.move(str(shot), str(out / "shots" / shot.name))
            print(json.dumps({"run": str(out), **got}), flush=True)
            results[check] = got
            if all(got.values()):
                break
    ok = all(all(got.values()) for got in results.values())
    print("PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
