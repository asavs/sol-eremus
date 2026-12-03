"""Jev (TypeSafe System One) as a fast typed check inside skills, with machine-wide metered spend.

  python3 tools/flyff/player/skills/tactics.py calibrate RUN --budget-usd 0.01
"""

import json
import os
import threading
import time
import urllib.request


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kw):
        return None


OPENER = urllib.request.build_opener(_NoRedirect)
TYPESAFE_URL = "https://api.typesafe.ai/v1/systemone"
TYPESAFE_PRICE_PER_MTOK = 0.042


class SpendMeter:
    """A running TypeSafe spend total shared by every run on this machine, kept outside any checkout.

    The file holds dollars and call counts only. Once `cap_usd` is reached, `allow()` is false for good."""

    def __init__(self, path=None, cap_usd=4.0):
        self.path = path or os.path.join(os.path.expanduser("~"), ".flyff-player", "typesafe-spend.json")
        self.cap, self.lock = cap_usd, threading.Lock()
        os.makedirs(os.path.dirname(self.path), exist_ok=True)

    def total(self):
        try:
            with open(self.path) as f:
                return json.load(f)
        except (OSError, ValueError):
            return {"usd": 0.0, "calls": 0}

    def allow(self):
        return self.total()["usd"] < self.cap

    def add(self, input_tokens):
        with self.lock:
            t = self.total()
            t = {"usd": t["usd"] + input_tokens * TYPESAFE_PRICE_PER_MTOK / 1e6, "calls": t["calls"] + 1}
            tmp = self.path + ".tmp"
            with open(tmp, "w") as f:
                json.dump(t, f)
            os.replace(tmp, self.path)
            return t


class Tactics:
    """Optional once-a-second tactical check on TypeSafe Jev: retreat now, eat now, switch target.

    Runs beside the policy, never instead of it: code applies an answer only above its threshold and only while
    it is fresh; otherwise the reflex rule stands. Stops for good at the meter's cap."""

    THRESHOLDS = {"retreat": 0.5, "eat": 0.45, "switch": 0.7}
    FRESH_S = 1.5

    def __init__(self, meter, model="jev-latest", every_s=1.0, url=TYPESAFE_URL, ask=None):
        self.meter, self.model, self.every, self.url = meter, model, every_s, url
        self.ask = ask or self._http
        if ask is None and not os.environ.get("TYPESAFE_API_KEY"):
            raise RuntimeError("TYPESAFE_API_KEY must be set for tactics")
        self.lock, self.busy, self.last_post, self.answer = threading.Lock(), False, -1e9, None
        self.stopped, self.calls = False, 0

    @staticmethod
    def questions(brief):
        q = {"retreat": {"type": "noul", "instructions": "Should the player break off and retreat right now to survive?"},
             "eat": {"type": "noul", "instructions": "Should the player eat food right now?"}}
        opts = {f"i:{m['i']}": f"{m['key']} level {m.get('level')} at {m['dist']} m" for m in brief.get("movers_i") or []}
        if len(opts) > 1:
            q["switch"] = {"type": "choice", "instructions": "Which monster should the player be attacking now?",
                           "criteria": dict(opts, keep="keep the current target")}
        return q

    def due(self, now):
        return not self.stopped and not self.busy and now - self.last_post >= self.every

    def post(self, now, brief, policy):
        if not self.meter.allow():
            self.stopped = True
            return False
        self.busy, self.last_post = True, now
        threading.Thread(target=self._run, args=(now, brief, policy), daemon=True).start()
        return True

    def _run(self, t, brief, policy):
        try:
            reply = self.ask({"model": self.model, "state": {"player": brief, "policy": policy},
                              "questions": self.questions(brief)})
            tokens = (reply.get("usage") or {}).get("input_tokens") or 0
            total = self.meter.add(tokens)
            with self.lock:
                self.calls += 1
                self.answer = {"t": t, "answers": reply.get("answers") or {}, "spent_usd": total["usd"]}
        except Exception as error:
            with self.lock:
                self.answer = {"t": t, "answers": {}, "error": repr(error)[:200]}
        finally:
            self.busy = False

    def _http(self, body):
        req = urllib.request.Request(self.url, json.dumps(body).encode(), {
            "Content-Type": "application/json", "Authorization": f"Bearer {os.environ['TYPESAFE_API_KEY']}"})
        return json.loads(OPENER.open(req, timeout=10).read().decode())

    def verdict(self, now):
        """The fresh answers that clear their thresholds: {"retreat": True, "eat": True, "switch": "i:4"}."""
        with self.lock:
            a = self.answer
        if not a or now - a["t"] > self.FRESH_S:
            return {}
        out, ans = {}, a["answers"]
        for k in ("retreat", "eat"):
            if (ans.get(k) or {}).get("noul", 0) >= self.THRESHOLDS[k]:
                out[k] = True
        sw = ans.get("switch") or {}
        if sw.get("choice", "keep") != "keep" and (sw.get("confidence") or 0) >= self.THRESHOLDS["switch"]:
            out["switch"] = sw["choice"]
        return out


BREAD = "II_GEN_FOO_INS_BREAD"


def _moment(hp, movers, food=10, target=None):
    """An authored state brief for calibration: level 5, 300 max HP, movers as (i, key, level, dist, chasing)."""
    return {"level": 5, "hp": hp, "hp_max": 300, "bag": {BREAD: food}, "target": target or {"kind": "none"},
            "movers_i": [{"i": i, "key": k, "level": lv, "dist": d} for i, k, lv, d, _ in movers],
            "movers": [{"key": k, "level": lv, "dist": d, "targeting": c} for _, k, lv, d, c in movers]}


CALIBRATION = [
    ("retreat", True, _moment(60, [(1, "MI_AIBATT1", 1, 2, True), (2, "MI_AIBATT1", 1, 2, True), (3, "MI_AIBATT1", 1, 3, True)], food=0)),
    ("retreat", True, _moment(80, [(1, "MI_LAWOLF4", 17, 3, True)], food=0)),
    ("retreat", False, _moment(280, [(1, "MI_AIBATT1", 1, 2, True)])),
    ("retreat", False, _moment(200, [(1, "MI_AIBATT1", 1, 6, False)])),
    ("eat", True, _moment(70, [(1, "MI_AIBATT1", 1, 2, True), (2, "MI_AIBATT1", 1, 2, True)])),
    ("eat", True, _moment(90, [(1, "MI_MUSHPANG1", 3, 2, True)])),
    ("eat", False, _moment(290, [(1, "MI_AIBATT1", 1, 2, True)])),
    ("eat", False, _moment(300, [])),
    ("switch", "i:2", _moment(200, [(1, "MI_AIBATT1", 1, 14, False), (2, "MI_AIBATT1", 1, 2, True)],
                              target={"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 100})),
    ("switch", "keep", _moment(250, [(1, "MI_AIBATT1", 1, 2, True), (2, "MI_AIBATT1", 1, 12, False)],
                               target={"kind": "mover", "key": "MI_AIBATT1", "i": 1, "hp_pct": 20})),
]


def calibrate(out, budget_usd):
    """Jev's raw answers on labelled moments, to set THRESHOLDS. About 1.1k input tokens per moment."""
    meter = SpendMeter()
    tac = Tactics(SpendMeter(cap_usd=meter.total()["usd"] + budget_usd))
    rows = []
    for q, want, brief in CALIBRATION:
        t0 = time.monotonic()
        tac._run(t0, brief, {"targets": ["MI_AIBATT1"], "eat_hp": 0.5, "flee_hp": 0.2})
        a = tac.answer["answers"].get(q) or {}
        rows.append({"q": q, "want": want, "ms": int((time.monotonic() - t0) * 1000), "got": a.get("noul", a.get("choice")),
                     "confidence": a.get("confidence"), "error": tac.answer.get("error")})
    result = {"thresholds": Tactics.THRESHOLDS, "rows": rows, "machine_total_usd": round(tac.meter.total()["usd"], 6)}
    with open(out, "w") as f:
        json.dump(result, f, indent=1)
    print(json.dumps(result, indent=1))


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("mode", choices=["calibrate"])
    ap.add_argument("out")
    ap.add_argument("--budget-usd", type=float, default=0.01)
    a = ap.parse_args()
    calibrate(a.out, a.budget_usd)
