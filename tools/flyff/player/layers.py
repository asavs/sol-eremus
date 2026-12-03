"""Sub-goals, standing obligations, wake triggers, and the provider interface the model layers sit behind."""

import json
import os
import threading
import time
import urllib.request

KNOWN_WINDOWS = {"APP_STATUS1", "APP_NAVIGATOR", "APP_GUIDE", "APP_GUIDE_TEXT", "APP_WORLD", "APP_TASKBAR1024",
                 "APP_COMMUNICATION_CHAT", "APP_WORLD.m_wndMenuMover", "APP_DIALOG", "APP_DIALOG_EX", "APP_MESSENGER_EX", "APP_BUFF_STATUS"}
LAYERS = ("decision", "sight", "planner")


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kw):
        return None


OPENER = urllib.request.build_opener(_NoRedirect)


def holds(pred, s, base):
    """Evaluate a sub-goal's `until` predicate on a State. `base` holds values captured when the sub-goal began."""
    if not pred:
        return False
    for k, v in pred.items():
        if k == "buffs":
            ms = s.buff_ms
            if not s.buffs or (ms and min(ms.values()) < v):
                return False
        elif k == "bag":
            if any(s.bag.get(i, 0) < n for i, n in v.items()):
                return False
        elif k == "taskbar":
            if any(s.taskbar.get(slot) != want for slot, want in v.items()):
                return False
        elif k == "near":
            if s.dist(v[0], v[1]) > v[2]:
                return False
        elif k == "kills":
            if any(s.kills.get(m, 0) - base.get("kills", {}).get(m, 0) < n for m, n in v.items()):
                return False
        elif k == "level":
            if s.level < v:
                return False
        elif k == "quest_active":
            if v not in s.quests_active and v not in s.quests_completed:
                return False
        elif k == "quest_completed":
            if v not in s.quests_completed:
                return False
        elif k == "window_open":
            if v not in s.windows:
                return False
        elif k == "alive":
            if s.dead == bool(v):
                return False
        elif k == "dialog_npc":
            if s.dialog_npc != v:
                return False
        else:
            raise ValueError(f"unknown predicate {k}")
    return True


def subgoal(key, do, until=None, **args):
    """do: travel (x, z), hunt (kind, count, x?, z?), ui (at?: [x, z]), buffs (at: [x, z])."""
    return {"key": key, "do": do, "args": args, "until": until or {}}


def get_buffs(places, below_ms):
    at = places.get("buff")
    return subgoal("get_buffs", "ui", {"buffs": below_ms}, at=at, replay="get_buffs", obligation="buffs")


def restock(places, item, to):
    return subgoal(f"restock:{item}", "ui", {"bag": {item: to}}, at=places.get("food"), replay=f"restock:{item}",
                   obligation="food")


class Queue:
    """The planner's sub-goal list plus the standing obligations, which code re-inserts without a model call."""

    def __init__(self, places=None):
        self.places = places or {}
        self.plan, self.items, self.version, self.current_item = {}, [], 0, None
        self.obligations = set()
        self.base, self.started, self.attempts, self.suppressed = {}, None, {}, set()

    def load(self, plan, s):
        """A new plan from the planner: its sub-goals replace the queue, its obligations become standing."""
        self.plan, self.version = plan, plan.get("version", self.version + 1)
        self.obligations = set(plan.get("obligations") or [])
        self.items = [dict(g, until={k: v for k, v in (g.get("until") or {}).items() if k not in s.unreported()})
                      for g in plan.get("subgoals") or []]
        self.started, self.current_item, self.suppressed = None, None, set()

    def oblige(self, s, policy):
        """Insert get_buffs / restock at the front when a standing obligation lapses. Returns the inserted keys."""
        out = []
        keys = {g["key"] for g in self.items}
        keys |= self.suppressed
        if "buffs" in self.obligations and "get_buffs" not in keys:
            ms = s.buff_ms
            if not s.buffs or (ms and min(ms.values()) < policy["rebuff_below_ms"]):
                self.items.insert(0, get_buffs(self.places, policy["rebuff_below_ms"]))
                out.append("get_buffs")
        food = policy.get("food")
        if "food" in self.obligations and food and f"restock:{food}" not in keys and s.bag.get(food, 0) < policy["restock_below"]:
            self.items.insert(0 if not out else 1, restock(self.places, food, policy["restock_to"]))
            out.append(f"restock:{food}")
        return out

    def current(self, s):
        """The active sub-goal, dropping finished ones. Returns (subgoal, ended) where ended lists finished keys.

        Each sub-goal keeps the baseline taken when it first reached the front, so relative checks (kills) count
        from there and survive an obligation pre-empting it."""
        ended = []
        while self.items:
            g = self.items[0]
            g.setdefault("_base", {"kills": s.kills, "level": s.level})
            if not holds(g.get("until"), s, g["_base"]):
                break
            ended.append(self.items.pop(0)["key"])
        g = self.items[0] if self.items else None
        if g is not self.current_item:
            self.started, self.current_item = (s.t if g is not None else None), g
        self.base = g["_base"] if g is not None else {}
        return g, ended

    def complete(self, g):
        """End one sub-goal instance that has no code check, on sight's word."""
        self.items = [x for x in self.items if x is not g]

    def fail(self, key):
        """Drop a sub-goal the planner must look at again; it stays failed until a new plan arrives."""
        self.attempts[key] = self.attempts.get(key, 0) + 1
        self.items = [g for g in self.items if g["key"] != key]
        self.suppressed.add(key)


class Provider:
    """One model layer behind one interface: post a trigger, poll for the record it writes.

    Responses are {"policy": {...}} for decision, {"plan": {...}} for planner, {"sight": "done"|"failed"} for sight.
    """

    def post(self, layer, trigger, context):
        raise NotImplementedError

    def poll(self, layer):
        raise NotImplementedError


class AgentProvider(Provider):
    """The default: Capy agents woken through the run directory (`player.py wait`), writing policy.json/plan.json."""

    def __init__(self, run):
        self.run = run
        self.seen = {"policy.json": (run.read("policy.json") or {}).get("version", 0),
                     "plan.json": (run.read("plan.json") or {}).get("version", 0)}
        self.sight_seen = len(run.lines("sight.jsonl"))

    def post(self, layer, trigger, context):
        self.run.append("triggers.jsonl", dict(trigger, context=context))

    def poll(self, layer):
        if layer == "sight":
            done = self.run.lines("sight.jsonl")
            if len(done) > self.sight_seen:
                self.sight_seen = len(done)
                return {"sight": done[-1]["result"], "answers": done[-1].get("answers")}
            return None
        name = "policy.json" if layer == "decision" else "plan.json"
        rec = self.run.read(name)
        if rec and rec.get("version", 0) > self.seen[name]:
            self.seen[name] = rec["version"]
            return {("policy" if layer == "decision" else "plan"): rec, "answers": rec.get("answers")}
        return None


class ScriptedProvider(Provider):
    """Tests and stub dry runs: a function per layer answers each trigger at once, and every call is counted."""

    def __init__(self, answer=None):
        self.answer = answer or {}
        self.calls = {l: [] for l in LAYERS}
        self.out = {l: [] for l in LAYERS}

    def post(self, layer, trigger, context):
        self.calls[layer].append(trigger)
        fn = self.answer.get(layer)
        if fn:
            r = fn(trigger, context)
            if r is not None:
                self.out[layer].append(dict(r, answers=trigger["n"]))

    def poll(self, layer):
        return self.out[layer].pop(0) if self.out[layer] else None


class DirectProvider(Provider):
    """The comparison path: a direct chat-completions call per decision trigger, with keys from the environment only.

    PLAYER_MODEL_API_KEY and PLAYER_MODEL_BASE_URL are read here and never written anywhere.
    """

    def __init__(self, model, reasoning="low", fast=False, prompt=""):
        self.model, self.reasoning, self.fast, self.prompt = model, reasoning, fast, prompt
        self.out, self.lock = [], threading.Lock()
        self.busy = False
        if not os.environ.get("PLAYER_MODEL_API_KEY") or not os.environ.get("PLAYER_MODEL_BASE_URL"):
            raise RuntimeError("PLAYER_MODEL_API_KEY and PLAYER_MODEL_BASE_URL must be set for the direct provider")
        if not os.environ["PLAYER_MODEL_BASE_URL"].startswith("https://"):
            raise RuntimeError("PLAYER_MODEL_BASE_URL must be https")

    def post(self, layer, trigger, context):
        if layer != "decision" or self.busy:
            return
        self.busy = True
        threading.Thread(target=self._ask, args=(trigger, context), daemon=True).start()

    def _ask(self, trigger, context):
        key, base = os.environ["PLAYER_MODEL_API_KEY"], os.environ["PLAYER_MODEL_BASE_URL"]
        body = {"model": self.model, "reasoning_effort": self.reasoning, "response_format": {"type": "json_object"},
                "messages": [{"role": "system", "content": self.prompt},
                             {"role": "user", "content": json.dumps({"trigger": trigger, "context": context})}]}
        if self.fast:
            body["service_tier"] = "priority"
        t0 = time.monotonic()
        req = urllib.request.Request(base.rstrip("/") + "/chat/completions", json.dumps(body).encode(),
                                     {"Content-Type": "application/json", "Authorization": f"Bearer {key}"})
        try:
            reply = json.loads(OPENER.open(req, timeout=60).read().decode())
            policy = json.loads(reply["choices"][0]["message"]["content"]).get("policy")
            usage = reply.get("usage") or {}
        except Exception as error:
            policy, usage = None, {"error": repr(error)[:200]}
        with self.lock:
            if policy is not None:
                self.out.append({"policy": policy, "answers": trigger["n"], "latency_ms": int((time.monotonic() - t0) * 1000),
                                 "usage": usage})
            self.busy = False

    def poll(self, layer):
        if layer != "decision":
            return None
        with self.lock:
            return self.out.pop(0) if self.out else None


TYPESAFE_URL = "https://api.typesafe.ai/v1/systemone"
TYPESAFE_PRICE_PER_MTOK = 0.042


class TypeSafeProvider(Provider):
    """Decision layer on TypeSafe System One (Jev): typed choice/noul questions, assembled into a policy by code.

    Output is constrained to the declared options, so a reply is always a valid policy. TYPESAFE_API_KEY is read from
    the environment only. Billing is per input token; `spent_usd` meters every call and `budget_usd` stops calls.
    """

    def __init__(self, model="jev-latest", budget_usd=0.5, url=TYPESAFE_URL):
        self.model, self.budget, self.url = model, budget_usd, url
        self.spent, self.calls, self.out, self.busy = 0.0, 0, [], False
        self.lock = threading.Lock()
        if not os.environ.get("TYPESAFE_API_KEY"):
            raise RuntimeError("TYPESAFE_API_KEY must be set for the TypeSafe provider")

    def questions(self, context):
        kinds = sorted({m["key"] for m in context["state"].get("movers") or [] if m.get("key")})
        policy = context.get("policy") or {}
        q = {"flee": {"type": "noul", "instructions": "Should the player stop fighting and retreat to safety now?"},
             "escalate": {"type": "noul", "instructions": "Is the player stuck in a way that needs someone to look at the screen (an unknown window, a walk that keeps stalling, a step never solved)?"},
             "eat_hp": {"type": "choice", "instructions": "At what fraction of max HP should the player eat food during this sub-goal?",
                        "criteria": {"0.35": "low risk, weak monsters", "0.5": "normal", "0.65": "dangerous monsters or several attackers"}}}
        if kinds:
            q["target"] = {"type": "choice", "instructions": "Which monster kind should the player fight first toward the current sub-goal? Never pick one far above the player's level.",
                           "criteria": dict({k: f"fight {k}" for k in kinds}, none="fight nothing now")}
            for k in kinds:
                q[f"avoid:{k}"] = {"type": "noul", "instructions": f"Should the player avoid {k} (too strong, or not needed for the sub-goal)?"}
        return q, policy

    def post(self, layer, trigger, context):
        if layer != "decision" or self.busy:
            return
        if self.spent >= self.budget:
            return
        self.busy = True
        threading.Thread(target=self._ask, args=(trigger, context), daemon=True).start()

    def _ask(self, trigger, context):
        key = os.environ["TYPESAFE_API_KEY"]
        questions, policy = self.questions(context)
        body = {"model": self.model, "state": {"trigger": trigger, "subgoal": context.get("subgoal"),
                                                "policy": policy, "player": context["state"]}, "questions": questions}
        t0 = time.monotonic()
        req = urllib.request.Request(self.url, json.dumps(body).encode(),
                                     {"Content-Type": "application/json", "Authorization": f"Bearer {key}"})
        try:
            reply = json.loads(OPENER.open(req, timeout=30).read().decode())
            usage = reply.get("usage") or {}
            new = self.assemble(reply["answers"], policy)
        except Exception as error:
            new, usage = None, {"error": repr(error)[:200]}
        with self.lock:
            self.calls += 1
            self.spent += (usage.get("input_tokens") or 0) * TYPESAFE_PRICE_PER_MTOK / 1e6
            if new is not None:
                self.out.append({"policy": new, "answers": trigger["n"], "latency_ms": int((time.monotonic() - t0) * 1000),
                                 "usage": usage})
            self.busy = False

    @staticmethod
    def assemble(answers, policy):
        """Typed answers to a policy record; code, not the model, decides what each answer changes."""
        new = {k: v for k, v in policy.items() if k not in ("version", "answers", "written_by", "t")}
        if "eat_hp" in answers:
            new["eat_hp"] = float(answers["eat_hp"]["choice"])
        asked = {name[6:]: a.get("noul", 0) >= 0.5 for name, a in answers.items() if name.startswith("avoid:")}
        avoid = [r for r in new.get("avoid") or [] if r.get("kind") not in asked]
        avoid += [{"kind": k} for k, yes in asked.items() if yes]
        new["avoid"] = avoid
        t = (answers.get("target") or {}).get("choice")
        if t and t != "none" and {"kind": t} not in avoid:
            new["targets"] = [t] + [k for k in new.get("targets") or [] if k != t]
        if (answers.get("flee") or {}).get("noul", 0) >= 0.5:
            new["flee_hp"] = 1.0
        elif new.get("flee_hp", 0) >= 1.0:
            new["flee_hp"] = 0.2
        new["escalate"] = (answers.get("escalate") or {}).get("noul", 0) >= 0.5
        return new

    def poll(self, layer):
        if layer != "decision":
            return None
        with self.lock:
            return self.out.pop(0) if self.out else None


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
