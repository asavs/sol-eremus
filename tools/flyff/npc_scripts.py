"""Translate the v15 WorldDialog NPC scripts into the op lists the web build runs.

Reference: NukeZero/Flyff-v15 937ca24f966410e13a1a8f8330261b49d5751c51, Source/Source/WORLDDIALOG.

WorldDialog.cpp RunDialog builds a CNpcScript and DoExec (NpcScript.cpp L260) calls the
function registered as "<script>_<key index>" in NpcScriptHelper.cpp's table, where the key
index is the WorldDialog.txt line whose text equals the key (MakeKeyIndex/GetKeyIndex over
g_nKeys; std::map::insert keeps the first line with a given text). The helpers this file
translates are the NpcScriptHelper.cpp bodies:

  Say/AddSay(n)        -> Functions::Say with GetDialogText(n)            (L2879, L2892)
  Speak(NpcId(), n)    -> Functions::Speak, the NPC's chat line           (L2902)
  AddKey(w[, k[, p]])  -> Functions::AddKey(word, key or "", p)           (L3150-3174)
  RemoveKey(k), RemoveAllKey(), Exit(), LaunchQuest()                     (L3193-3409)
  SetScriptTimer, EndSay, SayName, SpeakName do nothing in the DLL        (L2887-2915, L3144)
  switch (Random(n)) { case i: PlaySound(s); break; ... } only picks a voice clip for the client (L2915,
  L3271), so it is dropped: the web build plays no NPC voices

A body with control flow, assignments or any other call reads server state (quests, level,
inventory, events) and is recorded with the calls it needs instead of being run.

The job instructors' #questEndComplete bodies (mafl_hyuit_8, mafl_kidmen_8, masa_lopaze_8, mada_tailer_8:
NpcScript.cpp L7218-7231, L8125-8137, L11784-11796, L4733-4746) are one
if (GetQuestState(q) == QS_END && GetPlayerJob() == j && GetPlayerLvl() == l) { ChangeJob(n); InitStat(); } else Exit();
each such body is also listed under "job_changes" for the server to run.
"""

import json
import re
import sys
from pathlib import Path

SOURCE = "NukeZero/Flyff-v15 937ca24f966410e13a1a8f8330261b49d5751c51"
# Flaris, Saint Morning and Darkon's NPCs: the first-job instructors stand in all three towns
PREFIXES = ("mafl_", "masa_", "mada_")
NOOPS = {"SetScriptTimer", "EndSay", "SayName", "SpeakName"}
VOICE = re.compile(r"switch\s*\(\s*Random\s*\(\s*\d+\s*\)\s*\)\s*\{(?:\s*case\s+\d+\s*:\s*PlaySound\s*\(\s*\d+\s*\)\s*;\s*break\s*;)*\s*\}")
JOB_CHANGE = re.compile(
    r"if\s*\(\s*GetQuestState\s*\(\s*(QUEST_\w+)\s*\)\s*==\s*QS_END\s*&&\s*GetPlayerJob\s*\(\s*\)\s*==\s*(\d+)\s*&&"
    r"\s*GetPlayerLvl\s*\(\s*\)\s*==\s*(\d+)\s*\)\s*\{\s*ChangeJob\s*\(\s*(\d+)\s*\)\s*;\s*InitStat\s*\(\s*\)\s*;\s*\}"
    r"\s*else\s*\{\s*Exit\s*\(\s*\)\s*;\s*\}")
FLOW = re.compile(r"\b(if|else|for|while|switch|return|case|goto)\b|[^=!<>]=[^=]")


def _strip(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _bodies(text):
    out = {}
    for m in re.finditer(r"void\s+CNpcScript::(\w+?)_(\d+)\s*\(\s*\)\s*\{", text):
        i, depth = m.end(), 1
        while depth:
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
        out[(m.group(1), int(m.group(2)))] = text[m.end():i - 1]
    return out


def _calls(body):
    return sorted({c for c in re.findall(r"\b([A-Za-z_]\w*)\s*\(", body)
                   if c not in ("if", "for", "while", "switch", "return")})


def _ints(args):
    return [int(a) for a in args] if all(re.fullmatch(r"\d+", a) for a in args) else None


def _op(stmt):
    m = re.fullmatch(r"(\w+)\s*\((.*)\)", stmt, flags=re.S)
    if not m:
        return None
    name, raw = m.group(1), m.group(2).strip()
    args = [a.strip() for a in raw.split(",")] if raw else []
    if name in NOOPS:
        return []
    if name == "Speak" and len(args) == 2 and re.fullmatch(r"NpcId\s*\(\s*\)", args[0]) and _ints(args[1:]):
        return [["speak", int(args[1])]]
    n = _ints(args)
    if n is None:
        return None
    if name in ("Say", "AddSay") and len(n) == 1:
        return [["say", n[0]]]
    if name == "AddKey" and 1 <= len(n) <= 3:
        return [["addkey", n[0], n[1] if len(n) > 1 else -1]]
    if name == "RemoveKey" and len(n) == 1:
        return [["removekey", n[0]]]
    if name in ("Exit", "LaunchQuest", "RemoveAllKey") and not n:
        return [[name.lower()]]
    return None


def translate(script_cpp, helper_cpp, prefixes):
    text = _strip(script_cpp)
    keys = re.search(r"int\s+g_nKeys\s*\[\s*\]\s*=\s*\{(.*?)\};", text, flags=re.S)
    if not keys:
        raise ValueError("g_nKeys not found")
    registered = set(re.findall(r'\{\s*"(\w+)"\s*,\s*&CNpcScript::(\w+)\s*\}', _strip(helper_cpp)))
    registered = {name for name, target in registered if name == target}
    scripts, job_changes = {}, []
    for (name, key), body in sorted(_bodies(text).items()):
        if not name.startswith(prefixes) or f"{name}_{key}" not in registered:
            continue
        entry = None
        body = VOICE.sub("", body)
        change = JOB_CHANGE.fullmatch(body.strip())
        if change:
            job_changes.append({"script": name, "key": key, "quest": change.group(1), "job": int(change.group(2)),
                                "level": int(change.group(3)), "to": int(change.group(4))})
        if not FLOW.search(body):
            ops = []
            for stmt in (s.strip() for s in body.split(";")):
                if not stmt:
                    continue
                op = _op(stmt)
                if op is None:
                    ops = None
                    break
                ops.extend(op)
            if ops is not None:
                entry = {"ops": ops}
        scripts.setdefault(name, {})[str(key)] = entry or {"needs": _calls(body)}
    return {"source": SOURCE, "keys": [int(v) for v in re.findall(r"-?\d+", keys.group(1))], "scripts": scripts,
            "job_changes": job_changes}


def main(argv):
    if len(argv) != 2:
        raise SystemExit("usage: python -m tools.flyff.npc_scripts <Flyff-v15 checkout> <out.json>")
    root = Path(argv[0]) / "Source" / "Source" / "WORLDDIALOG"
    read = lambda name: (root / name).read_text(encoding="cp949", errors="replace")
    doc = translate(read("NpcScript.cpp"), read("NpcScriptHelper.cpp"), PREFIXES)
    Path(argv[1]).write_text(json.dumps(doc, indent=1, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main(sys.argv[1:])
