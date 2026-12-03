"""The policy record the reflex code runs against, and the run directory the layers share."""

import json
import os
import time
from pathlib import Path

DEFAULT_POLICY = {
    "targets": [],
    "avoid": [{"above_level": 2}],
    "eat_hp": 0.5,
    "flee_hp": 0.2,
    "swarm_flee": 3,
    "food": "II_GEN_FOO_INS_BREAD",
    "food_key": None,
    "escalate": False,
    "aid": None,
    "rebuff_below_ms": 120000,
    "restock_below": 3,
    "restock_to": 15,
    "pickup_key": None,
    "known_windows": [],
    "safe": None,
    "note": "",
}

POLICY_KEYS = set(DEFAULT_POLICY)


def check_policy(p):
    """A policy record with unknown keys refused and missing keys defaulted."""
    extra = set(p) - POLICY_KEYS - {"version", "answers", "written_by", "t"}
    if extra:
        raise ValueError(f"unknown policy keys {sorted(extra)}")
    out = {**DEFAULT_POLICY, **p}
    for k in ("eat_hp", "flee_hp"):
        out[k] = float(out[k])
        if not 0 <= out[k] <= 1:
            raise ValueError(f"{k} must be a fraction of max HP")
    for k in ("rebuff_below_ms", "restock_below", "restock_to", "swarm_flee"):
        out[k] = int(out[k])
    return out


def avoided(policy, mover, level):
    """True when the policy's avoid list covers this mover for a player of this level."""
    for rule in policy.get("avoid") or []:
        if rule.get("kind") and rule["kind"] == mover.get("key"):
            return True
        if "above_level" in rule and mover.get("level") is not None and mover["level"] > level + rule["above_level"]:
            return True
    return False


class RunDir:
    """Files the engine and the agent layers share. Writes are atomic renames; appends are single lines."""

    def __init__(self, path):
        self.path = Path(path)
        self.path.mkdir(parents=True, exist_ok=True)
        (self.path / "replays").mkdir(exist_ok=True)

    def p(self, name):
        """A path in the run directory; ':' in replay names becomes '_' because Windows refuses it."""
        return self.path / name.replace(":", "_")

    def read(self, name, default=None):
        try:
            return json.loads(self.p(name).read_text())
        except (OSError, ValueError):
            return default

    def write(self, name, value):
        tmp = self.p(name + f".{os.getpid()}.tmp")
        tmp.write_text(json.dumps(value, indent=1, sort_keys=True))
        os.replace(tmp, self.p(name))

    def append(self, name, rec):
        with open(self.p(name), "a") as f:
            f.write(json.dumps(rec, sort_keys=True) + "\n")

    def lines(self, name):
        try:
            return [json.loads(l) for l in open(self.p(name)) if l.strip()]
        except OSError:
            return []

    def bump(self, name, value, by, answers=None):
        """Write a versioned record (policy.json, plan.json), stamping who wrote it and which trigger it answers."""
        old = self.read(name, {}) or {}
        value = dict(value, version=old.get("version", 0) + 1, written_by=by, answers=answers, t=time.time())
        self.write(name, value)
        return value
