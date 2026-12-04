"""Project the quest property tables into private/quests.inc for src/flyff/quests.h.

Reference: NukeZero/Flyff-v15 937ca24f966410e13a1a8f8330261b49d5751c51.

- CProject::LoadPropQuest (_Common/Project.cpp L1373-2520) reads each quest block; the files load in
  Masquerade.prj order (L116-123): propQuest, RequestBox, Scenario, RequestBox2, DungeonandPK. A later
  block with the same id replaces an earlier one (m_aPropQuest.SetAtGrow).
- SetCharacter appends the quest to that character's m_awSrcQuest (L1477-1484) in load order, which is
  the order __QuestEnd walks; SetEndCondCharacter (L1959-1975) names the turn-in character, else the
  single SetCharacter key (L2443-2452).
- Text arguments go through GetLangScript, so titles and SetDialog lines resolve against the quest
  file's own .txt.txt string table.
"""

from .guide_npcs import _symbols
from .items import _symbols as server_symbols
from .npcs import _text_client
from .play_data import _need
from .tutorial_data import _strings
from .world import _cstring

FILES = ("propQuest.inc", "propQuest-RequestBox.inc", "propQuest-Scenario.inc", "propQuest-RequestBox2.inc",
         "propQuest-DungeonandPK.inc")
MAX_DIALOG, MAX_STATE, MAX_REMOVE_QUEST = 32, 15, 12
ITEM_LISTS = ("begin_items", "begin_not", "end_one", "end_items", "rewards")


def _id(ref):
    return ref["id"] if isinstance(ref, dict) else int(ref)


def _numbered(fields, prefix):
    out, i = [], 0
    while f"{prefix}{i}" in fields:
        out.append(_id(fields[f"{prefix}{i}"]))
        i += 1
    return out


def _quest_id(name, quest_ids):
    if name.lstrip("-").isdigit():
        return int(name)
    _need(name in quest_ids, f"unknown quest symbol {name}")
    return int(quest_ids[name])


def _blank(qid, symbol):
    return {"id": qid, "symbol": symbol, "title": "", "chars": [], "end_char": None, "prev_type": 0, "prev": [],
            "excl": [], "jobs": [], "level": (0, 0), "party": (0, 0, 0, 0), "sex": -1, "skill": (0, 0), "pk": 0,
            "disguise": 0, "pet_exp": 0, "pet_level": -1, "tutorial": -1, "add_items": [(0, 0)] * 4, "add_gold": 0,
            "set_disguise": 0, "limit_time": 0, "patrol": (0, 0, 0, 0, 0), "kill": [(0, 0), (0, 0)],
            "end_skill": (0, 0), "end_gold": 0, "end_level": (0, 0), "end_exp": (0, 0), "end_pet_exp": 0,
            "end_pet_level": -1, "end_disguise": 0, "end_state": 0, "complete_oper": 0, "complete": [],
            "end_party": (0, 0, 0, 0), "gold": (0, 0), "exp": (0, 0), "skill_point": 0, "pk_reward": (0, 0),
            "teleport": (0, 0, 0, 0), "remove_items": [(0, 0)] * 8, "remove_gold": 0, "remove_quest": [],
            "repeat": 0, "hide": 0, "head": 0, "dialog": [None] * MAX_DIALOG, "states": {},
            **{k: [] for k in ITEM_LISTS}}


def _item(f, defines):
    job = f["jobOrItem"]
    if isinstance(job, dict):
        job = _id(job)
    elif isinstance(job, str) and not job.lstrip("-").isdigit():
        _need(job in defines, f"unknown job or item symbol {job}")
        job = defines[job]
    return f["sex"], f["type"], int(job), _id(f["item"]), f["count"]


# SetBeginCondParty / SetEndCondParty (Project.cpp L1596-1606, L1740-1750): the party rule, the size comparison, the
# size and the leader rule
def _party(f):
    return f["party"], f.get("comparison", 0), f.get("count", 0), f.get("leader", 0)


def _slot(values, slot, value):
    values = list(values)
    values[slot] = value
    return values


def _apply(q, op, f, text, defines):
    simple = {
        "SetBeginCondLevel": ("level", lambda: (f["min"], f["max"])), "SetBeginCondParty": ("party", lambda: _party(f)),
        "SetBeginCondJob": ("jobs", lambda: _numbered(f, "job")), "SetBeginCondExclusiveQuest": ("excl", lambda: _numbered(f, "quest")),
        "SetBeginCondSex": ("sex", lambda: f["sex"]), "SetBeginCondSkillLvl": ("skill", lambda: (_id(f["skill"]), f["level"])),
        "SetBeginCondPKValue": ("pk", lambda: f["value"]), "SetBeginCondDisguise": ("disguise", lambda: _id(f["mover"])),
        "SetBeginSetDisguise": ("set_disguise", lambda: _id(f["mover"])), "SetBeginCondPetExp": ("pet_exp", lambda: f["exp"]),
        "SetBeginCondPetLevel": ("pet_level", lambda: f["level"]), "SetBeginCondTutorialState": ("tutorial", lambda: f["state"]),
        "SetEndCondParty": ("end_party", lambda: _party(f)), "SetEndCondState": ("end_state", lambda: f["state"]),
        "SetEndCondSkillLvl": ("end_skill", lambda: (_id(f["skill"]), f["level"])), "SetEndCondLevel": ("end_level", lambda: (f["min"], f["max"])),
        "SetEndCondExpPercent": ("end_exp", lambda: (f["min"], f["max"])), "SetEndCondGold": ("end_gold", lambda: f["amount"]),
        "SetEndCondPetLevel": ("end_pet_level", lambda: f["level"]), "SetEndCondPetExp": ("end_pet_exp", lambda: f["exp"]),
        "SetEndCondDisguise": ("end_disguise", lambda: _id(f["mover"])), "SetEndRewardGold": ("gold", lambda: (f["min"], f["max"])),
        "SetEndRewardExp": ("exp", lambda: (f["min"], f["max"])), "SetEndRewardSkillPoint": ("skill_point", lambda: f["amount"]),
        "SetEndRewardPKValue": ("pk_reward", lambda: (f["min"], f["max"])), "SetEndRewardHide": ("hide", lambda: f["enabled"]),
        "SetEndRewardTeleport": ("teleport", lambda: (_id(f["world"]), f["x"], f["y"], f["z"])),
        "SetEndRemoveGold": ("remove_gold", lambda: f["amount"]), "SetRepeat": ("repeat", lambda: f["enabled"]),
        "SetHeadQuest": ("head", lambda: _id(f["quest"])), "SetTitle": ("title", lambda: text(f["text"])),
        "SetEndCondCharacter": ("end_char", lambda: f["character"].strip('"')),
    }
    lists = {"SetBeginCondItem": "begin_items", "SetBeginCondNotItem": "begin_not", "SetEndCondOneItem": "end_one",
             "SetEndCondItem": "end_items", "SetEndRewardItem": "rewards", "SetEndRewardItemWithAbilityOption": "rewards"}
    if op == "SetCharacter":
        # Project.cpp L1477-1491: a language-tagged registration only counts on that language and sublanguage
        if f.get("lang", "LANG_USA") == "LANG_USA" and int(f.get("sublang", 0) or 0) == 0:
            q["chars"].append(f["character"].strip('"'))
    elif op in simple:
        key, value = simple[op]
        q[key] = value()
    elif op in lists:
        q[lists[op]].append(_item(f, defines))
    elif op == "SetBeginCondPreviousQuest":
        q["prev_type"], q["prev"] = f["type"], _numbered(f, "quest")
    elif op == "SetEndCondCompleteQuest":
        q["complete_oper"], q["complete"] = f["type"], _numbered(f, "quest")
    elif op == "SetBeginSetAddItem":
        q["add_items"] = _slot(q["add_items"], f["slot"], (_id(f["item"]), f["count"]))
    elif op == "SetEndCondKillNPC":
        q["kill"] = _slot(q["kill"], f["slot"], (_id(f["mover"]), f["count"]))
    elif op == "SetEndRemoveItem":
        q["remove_items"] = _slot(q["remove_items"], f["slot"], (_id(f["item"]), f["count"]))
    elif op == "SetEndCondPatrolZone":
        left, right = sorted((f["left"], f["right"]))
        top, bottom = sorted((f["top"], f["bottom"]))
        q["patrol"] = (_id(f["world"]), left, top, right, bottom)
    elif op == "SetDialog":
        slot = f["slot"] if isinstance(f["slot"], int) else int(defines[f["slot"]])
        if slot < MAX_DIALOG:
            q["dialog"][slot] = text(f["text"])


def load_quests(pack):
    """Every quest property in load order: (quests by id, source-quest lists by character)."""
    quest_ids = _symbols(pack, "server", "definequest.h")
    defines = server_symbols(pack)
    quests, sources, drops = {}, {}, []
    for name in FILES:
        if ("server", name) not in pack.tables:
            continue
        strings = _strings(pack, ("server", name.replace(".inc", ".txt.txt")))
        text = lambda key: strings.get(key, key)
        current, loaded = None, []
        for row in pack.tables["server", name]["data"]["records"]:
            path = row["blockPath"]
            qid = _quest_id(path[0], quest_ids)
            if current is None or current["id"] != qid:
                current = quests[qid] = _blank(qid, path[0])
                loaded.append(current)
            if row["op"] == "QuestItem":
                state = int(path[1].split()[1]) if len(path) > 1 and path[1].startswith("state ") else 0
                f = row["fields"]
                drops.append((_id(f["mover"]), qid, state, _id(f["item"]), int(f["probability"]), int(f["count"])))
                continue
            if len(path) > 1 and path[1].startswith("state "):
                state = int(path[1].split()[1])
                current["states"].setdefault(state, "")
                if row["op"] == "SetDesc":
                    current["states"][state] = text(row["fields"]["text"])
                continue
            _apply(current, row["op"], row["fields"], text, defines)
        for q in loaded:
            for c in q["chars"]:
                if c and q["id"] not in sources.setdefault(c, []):
                    sources[c].append(q["id"])
    for q in quests.values():
        if q["end_char"] is None and len(q["chars"]) == 1:
            q["end_char"] = q["chars"][0]
    return quests, sources, sorted(drops)


def _pad(values, n):
    return (list(values) + [0] * n)[:n]


def _join(values):
    return "{" + ",".join(map(str, values)) + "}"


def prepare_quests(pack):
    """Return private/quests.inc."""
    quests, sources, drops = load_quests(pack)
    text_ids = _symbols(pack, "client", "defineText.h")
    captions = _text_client(pack, text_ids)
    items, rows = [], []
    for qid in sorted(quests):
        q = quests[qid]
        lists = {}
        for key in ITEM_LISTS:
            lists[key] = f"{len(items)}u,{len(q[key])}u"
            items.extend(f"{{{s},{t},{j},{i}u,{c}}}," for s, t, j, i, c in q[key])
        jobs = 0
        for j in q["jobs"]:
            _need(0 <= j < 64, f"job id {j} out of range")
            jobs |= 1 << j
        states = sum(1 << s for s in q["states"] if s < MAX_STATE)
        dialogs = ",".join(_cstring(d) if d is not None else "NULL" for d in q["dialog"])
        descs = ",".join(_cstring(q["states"][s]) if s in q["states"] else "NULL" for s in range(MAX_STATE))
        rows.append(
            f"{{{qid}u,{_cstring(q['symbol'])},{_cstring(q['title'])},{_cstring(q['end_char'] or '')},"
            f"{q['prev_type']},{_join(_pad(q['prev'], 6))},{_join(_pad(q['excl'], 6))},"
            f"{len(q['jobs'])}u,{jobs}ull,{q['level'][0]},{q['level'][1]},{','.join(map(str, q['party']))},{q['sex']},"
            f"{q['skill'][0]},{q['skill'][1]},{q['pk']},{q['disguise']},{q['pet_exp']},{q['pet_level']},{q['tutorial']},"
            f"{lists['begin_items']},{lists['begin_not']},"
            f"{_join(i for i, _ in q['add_items'])},{_join(n for _, n in q['add_items'])},{q['add_gold']},{q['set_disguise']},"
            f"{q['limit_time']},{q['patrol'][0]},{_join(q['patrol'][1:])},"
            f"{_join(k for k, _ in q['kill'])},{_join(n for _, n in q['kill'])},"
            f"{q['end_skill'][0]},{q['end_skill'][1]},{q['end_gold']},{q['end_level'][0]},{q['end_level'][1]},"
            f"{q['end_exp'][0]},{q['end_exp'][1]},{q['end_pet_exp']},{q['end_pet_level']},{q['end_disguise']},"
            f"{q['end_state']},{q['complete_oper']},{_join(_pad(q['complete'], 6))},{','.join(map(str, q['end_party']))},"
            f"{lists['end_one']},{lists['end_items']},{lists['rewards']},"
            f"{q['gold'][0]},{q['gold'][1]},{q['exp'][0]},{q['exp'][1]},{q['skill_point']},"
            f"{q['pk_reward'][0]},{q['pk_reward'][1]},{q['teleport'][0]},"
            f"{_join(i for i, _ in q['remove_items'])},{_join(n for _, n in q['remove_items'])},"
            f"{q['remove_gold']},{_join(_pad(q['remove_quest'], MAX_REMOVE_QUEST))},"
            f"{q['repeat']},{q['hide']},{q['head']},{states}u,{{{dialogs}}},{{{descs}}}}},")
    srcs, src_ids = [], []
    for c in sorted(sources):
        srcs.append(f"{{{_cstring(c)},{len(src_ids)}u,{len(sources[c])}u}},")
        src_ids.extend(f"{i}u," for i in sources[c])
    caption = lambda name: _cstring(captions.get(text_ids[name]) or "")
    return "\n".join([
        f"enum {{ FF_QUEST_PROP_COUNT = {len(rows)}, FF_QUEST_SOURCE_COUNT = {len(srcs)}, FF_QUEST_DROP_COUNT = {len(drops)} }};",
        "static const FfQuestItem ff_quest_items[] = {", *(items or ["{0,0,0,0u,0},"]), "};",
        "static const FfQuestProp ff_quest_props[] = {", *rows, "};",
        "static const FfQuestSource ff_quest_sources[] = {", *(srcs or ["{NULL,0u,0u},"]), "};",
        "static const u16 ff_quest_source_ids[] = {", *(src_ids or ["0u,"]), "};",
        "static const FfQuestDrop ff_quest_drops[] = {",
        *([f"{{{qid}u,{state},{mover}u,{item}u,{prob}u,{count}}}," for mover, qid, state, item, prob, count in drops]
          or ["{0u,0,0u,0u,0u,0},"]), "};",
        f"static const FfQuestText ff_quest_text = {{{caption('TID_GAME_NEW_QUEST')},{caption('TID_GAME_CURRENT_QUEST')},"
        f"{caption('TID_GAME_EMPTY_NEW_QUEST')},{caption('TID_GAME_EMPTY_CURRENT_QUEST')},"
        f"{caption('TID_QUEST_NOINVENTORYSPACE')}}};",
        "",
    ])
