"""Bind the Flaris town NPCs: their native mover menus, dialog window and translated scripts.

Reference: NukeZero/Flyff-v15 937ca24f966410e13a1a8f8330261b49d5751c51.

- Placement and idle: the world's DYO movers already stand at their native positions with their
  own models. CMover::SetIndex (_Common/Mover.cpp L8910-8911) sets m_dwMotion = -1 and then
  SetMotion(MTI_STAND), so every NPC model gets its MTI_STAND clip bound here.
- Menu: CWndWorld::ShowMoverMenu (_Interface/WndWorld.cpp L6517-6709) lists the character's
  m_abMoverMenu in MMI id order with prj.GetText(TID_MMI_DIALOG + i), and runs the single entry
  directly when there is at most one. Project.cpp L3027-3041 fills m_abMoverMenu from AddMenu and
  from AddMenuLang only for the running language (the US client: LANG_ENG, LANG_SUB_USA).
- Dialog: MMI_DIALOG (WndWorld.cpp L5163-5179) opens APP_DIALOG_EX and asks the server for the
  empty key, which CDPSrvr::OnScriptDialogReq (WORLDSERVER/DPSrvr.cpp L885-930) turns into
  "#init" on the script named by the server character's m_szDialog, lower-cased without its
  extension (CNpcProperty::LoadDialog, _Common/NpcProperty.cpp L40-52).
- Quests: LaunchQuest runs __QuestEnd (_Common/ScriptHelper.cpp L518-662). Its greeting depends
  on the character's source quests (Project.cpp L1469-1515, SetCharacter/SetMultiCharacter); a
  character with none always ends in "#noQuest". Characters with source quests need the quest
  conditions, which this build does not evaluate, so their greeting is recorded as not run.
"""

import json
from pathlib import Path

from .guide_npcs import _image, _symbols, window_movers
from .media_runtime import _derived, _lookup, _need, _presentation, _size, _window_entries
from .play_hud import _sprite_cells
from .tutorial_data import _strings
from .world import _cstring, _float, _integer, running_language

SCRIPTS = Path(__file__).with_name("npc_scripts.json")
OPS = {"say": 0, "addkey": 1, "speak": 2, "exit": 3, "launchquest": 4, "removeallkey": 5, "removekey": 6}
QUEST_TABLES = ("propQuest.inc", "propQuest-Scenario.inc", "propQuest-RequestBox.inc",
                "propQuest-RequestBox2.inc", "propQuest-DungeonandPK.inc")


def _text_client(pack, defines):
    tokens = pack.tables["client", "textClient.inc"]["data"]["tokens"]
    strings = _strings(pack, ("client", "textClient.txt.txt"))
    ids = {}
    for i in range(0, len(tokens) - 4):
        if tokens[i + 2] == "{" and tokens[i + 4] == "}" and tokens[i] in defines:
            ids.setdefault(defines[tokens[i]], strings.get(tokens[i + 3]))
    return ids


def _source_quests(pack):
    counts = {}
    for name in QUEST_TABLES:
        if ("server", name) not in pack.tables:
            continue
        for row in pack.tables["server", name]["data"]["records"]:
            if row["op"] in ("SetCharacter", "SetMultiCharacter"):
                for value in row["fields"].values():
                    if isinstance(value, str):
                        counts[value.strip('"')] = counts.get(value.strip('"'), 0) + 1
    return counts


def _language(pack, fields):
    symbols = pack.tables["server", "lang.h"]["data"]["symbols"]
    sub = fields.get("sublang") or "LANG_SUB_DEFAULT"
    return symbols.get(fields.get("lang")), sub if isinstance(sub, int) else symbols[sub]


def _blocks(pack, side):
    data = pack.tables[side, "character.inc"]["data"]
    blocks = {}
    for row in data["records"]:
        blocks.setdefault(row["blockPath"][0], {"records": [], "dialog": None})["records"].append(row)
    for row in data["assignments"]:
        if row["field"] == "m_szDialog":
            blocks.setdefault(row["blockPath"][0], {"records": [], "dialog": None})["dialog"] = row["value"]
    return blocks


def _script_name(dialog):
    if not dialog or len(dialog) <= 4:
        return None
    return dialog[:-4].lower()


def prepare_npcs(pack, selection, textures):
    """Return (selection with NPC idle clips, private/npcs.inc, original refs, appended texture keys, report)."""
    from PIL import Image
    doc = json.loads(SCRIPTS.read_text(encoding="utf-8"))
    media = pack.catalog("media")
    ui = pack.json(media["uiCatalog"])
    layout = _lookup(ui["layouts"], ui["primary"], "UI layout")
    neuz = _symbols(pack, "client", "defineNeuz.h")
    text_ids = _symbols(pack, "client", "defineText.h")
    captions = _text_client(pack, text_ids)
    names = _strings(pack, ("client", "character.txt.txt"))
    lines = pack.tables["server", "WorldDialog.txt"]["data"]["lines"]
    _need(isinstance(lines, list) and lines[:3] == ["#auto", "#init", "#addKey"], "WorldDialog.txt is not the key table")
    client, server = _blocks(pack, "client"), _blocks(pack, "server")
    quests = _source_quests(pack)
    bindings = pack.catalog("models")["bindings"]
    world, mover, found = window_movers(pack, selection)
    base, local, refs = len(textures), {}, set()

    def index(key):
        return local.setdefault(key, base + len(local))

    selection = json.loads(json.dumps(selection))
    clips = selection.setdefault("model_motions", {})
    npcs, menus, scripts, fns, ops, changes, report = [], [], {}, [], [], [], []
    idle = set()
    for placement, row in sorted(found, key=lambda f: (f[0].model_key, f[0].position)):
        character = (row or {}).get("mover", {}).get("character_key")
        if not character:
            continue
        binding = bindings.get(placement.model_key, {})
        if binding.get("chrSource") and binding.get("motions", {}).get("MTI_STAND", {}).get("asset"):
            clips[placement.model_key] = list(dict.fromkeys(clips.get(placement.model_key, []) + ["MTI_STAND"]))
            idle.add(placement.model_key)
        block = client.get(character)
        first = len(menus)
        entries, symbols = [], {}
        name, portrait, pw, ph = character, -1, 0, 0
        if block:
            for r in block["records"]:
                f = r["fields"]
                if r["op"] == "AddMenu" or (r["op"] == "AddMenuLang" and _language(pack, f) == running_language(pack)):
                    entries.append(_integer(neuz[f["menu"]], 0, neuz["MAX_MOVER_MENU"] - 1, "MMI id"))
                    symbols[entries[-1]] = f["menu"]
            label = next((r["fields"]["text"] for r in block["records"] if r["op"] == "SetName"), None)
            name = names.get(label, character) if label else character
            image = next((r["fields"]["assetOrText"] for r in block["records"] if r["op"] == "SetImage"), None)
            if image in names:
                key, (pw, ph) = _image(pack, "client:char/" + names[image].casefold(), "NPC portrait")
                portrait = index(key)
                refs.add(key.removeprefix("flyff-local/"))
        for menu in sorted(set(entries)):
            caption = captions.get(text_ids["TID_MMI_DIALOG"] + menu)
            _need(caption is not None, f"missing native menu caption for MMI {menu}")
            menus.append(f"{{{_cstring(caption)},{menu}u,{_cstring(symbols[menu])}}},")
        script = _script_name((server.get(character) or {}).get("dialog"))
        if script and script not in scripts and script in doc["scripts"]:
            start = len(fns)
            for key, entry in sorted(doc["scripts"][script].items(), key=lambda kv: int(kv[0])):
                if "ops" in entry:
                    fns.append(f"{{{key}u,{len(ops)}u,{len(entry['ops'])}u,NULL}},")
                    for op in entry["ops"]:
                        args = (op[1:] + [0, 0])[:2]
                        ops.append(f"{{{OPS[op[0]]},{args[0]},{args[1]}}},")
                else:
                    fns.append(f"{{{key}u,0u,0u,{_cstring(','.join(entry['needs']))}}},")
            scripts[script] = (len(scripts), start, len(fns) - start)
            for change in (c for c in doc["job_changes"] if c["script"] == script):
                changes.append(f"{{{scripts[script][0]},{change['key']}u,{_cstring(change['quest'])},{change['job']},"
                               f"{change['level']},{change['to']}}},")
        sid = scripts[script][0] if script in scripts else -1
        report.append({"character": character, "menus": sorted(set(entries)), "script": script,
                       "translated": sid >= 0, "source_quests": quests.get(character, 0),
                       "idle": placement.model_key in idle, "portrait": portrait >= 0})
        npcs.append(f"{{{mover}u,{placement.index}u,{{{','.join(_float(v) for v in placement.position)}}},"
                    f"{_cstring(character)},{_cstring(name)},{portrait},{pw},{ph},{first}u,{len(menus) - first}u,"
                    f"{int(block is not None)},{sid},{quests.get(character, 0)}u}},")
    _need(npcs, "no character movers on the prepared tiles")
    # every character.inc character, menus or none (Project.cpp:2903-2927): CNpcChecker::AddNpc files any NPC mover the
    # world adds, a spawned one too (World.cpp:1443), under its character's m_abMoverMenu (npchecker.cpp:18-34)
    characters, character_menus = [], []
    for key, block in sorted(server.items()):
        rows = [r["fields"] for r in block["records"] if r["op"] == "AddMenu" or
                (r["op"] == "AddMenuLang" and _language(pack, r["fields"]) == running_language(pack))]
        ids = sorted({_integer(neuz[f["menu"]], 0, neuz["MAX_MOVER_MENU"] - 1, "MMI id") for f in rows})
        characters.append(f"{{{_cstring(key)},{len(character_menus)}u,{len(ids)}u}},")
        character_menus.extend(f"{i}u," for i in ids)
    _need(characters, "no NPC characters")

    win = _lookup(layout["windows"], "APP_DIALOG_EX", "dialog window")
    _need(win["id"] == 696 and win["parentId"] is None, "APP_DIALOG_EX is not the native root window")
    w, h = _size(win["size"])
    l, t, _, _ = win["clientInsets"]
    plan = _window_entries(pack, media, ui, {"window": "APP_DIALOG_EX", "at": [0, 0]})
    _need(plan and len(plan[0][0]) == 1, "native dialog plate unavailable")
    plate = index(plan[0][0][0])
    rects, enter = {}, []
    for ctrl in win["controls"]:
        a, b, c, d = ctrl["rect"]
        rects[ctrl["symbol"]] = (a + l, b + t, c - a, d - b)
        draw = ctrl.get("buttonDrawing")
        if ctrl["symbol"] == "WIDC_BUTTON1" and isinstance(draw, dict) and draw.get("profile") == "button4":
            states = _lookup(ui["buttonStripStates"], draw["profile"], "button strip profile")
            img = _lookup(media["images"], draw["imageId"], "enter button image")
            ref = _presentation(img, "ui")
            refs.add(ref)
            with Image.open(pack.path(ref.removeprefix("flyff-local/")), formats=["PNG"]) as source:
                cells = _sprite_cells(source, len(states), 0xffffffff)
            for i, cell in enumerate(cells):
                dst, key = _derived(pack, ["npc-dialog-enter", ref, len(states), i], ".png")
                cell.save(dst)
                enter.append(index(key))
    for symbol in ("WIDC_CUSTOM1", "WIDC_CUSTOM2", "WIDC_CUSTOM3", "WIDC_BUTTON1", "WIDC_GROUP_BOX_TITLE"):
        _need(symbol in rects, f"APP_DIALOG_EX lacks {symbol}")
    _need(len(enter) == 4, "native enter button strip unavailable")
    title_strings = ui["stringTables"][layout["stringTable"]]["values"]
    rect = lambda s: "{" + ",".join(map(str, rects[s])) + "}"
    out = [
        f"enum {{ FF_NPC_COUNT = {len(npcs)}, FF_NPC_MENU_RANGE = 20, FF_NPC_LINE_COUNT = {len(lines)}, "
        f"FF_NPC_CHARACTER_COUNT = {len(characters)} }};",
        f"#define FF_MMI_DIALOG {neuz['MMI_DIALOG']}u",
        f"#define FF_MMI_BANKING {neuz['MMI_BANKING']}u",
        f"#define FF_MMI_TRADE {neuz['MMI_TRADE']}u",
        f"#define FF_MMI_GUILDBANKING {neuz['MMI_GUILDBANKING']}u",
        f"#define FF_MMI_ARENA_ENTER {neuz['MMI_ARENA_ENTER']}u",
        "static const FfNpc ff_npcs[] = {", *npcs, "};",
        "static const FfNpcMenu ff_npc_menus[] = {", *(menus or ["{NULL,0u,NULL},"]), "};",
        "static const FfNpcCharacter ff_npc_characters[] = {", *characters, "};",
        "static const u32 ff_npc_character_menus[] = {", *(character_menus or ["0u,"]), "};",
        "static const FfNpcScript ff_npc_scripts[] = {",
        *[f"{{{_cstring(n)},{s}u,{c}u}}," for n, (_, s, c) in sorted(scripts.items(), key=lambda kv: kv[1][0])],
        "};" if scripts else "{NULL,0u,0u}};",
        "static const FfNpcFn ff_npc_fns[] = {", *(fns or ["{0u,0u,0u,NULL},"]), "};",
        "static const FfNpcOp ff_npc_ops[] = {", *(ops or ["{0,0,0},"]), "};",
        "static const FfNpcJobChange ff_npc_job_changes[] = {", *(changes or ["{-1,0u,NULL,0,0,0},"]), "};",
        f"#define FF_NPC_KEY_QUEST_END_COMPLETE {lines.index('#questEndComplete')}u",
        "static const u32 ff_npc_keys[] = {" + ",".join(f"{k}u" for k in doc["keys"]) + "};",
        "static const CString ff_npc_lines[] = {", *[_cstring(s) + "," for s in lines], "};",
        "static const FfNpcDialogWindow ff_npc_dialog = {",
        f"  {plate},{w},{h},{_cstring(title_strings.get((win.get('title') or {}).get('textId'), ''))},"
        f"{_cstring(captions.get(text_ids['TID_GAME_DIALOG'], ''))},",
        f"  {rect('WIDC_CUSTOM1')},{rect('WIDC_CUSTOM2')},{rect('WIDC_CUSTOM3')},{rect('WIDC_BUTTON1')},"
        f"{rect('WIDC_GROUP_BOX_TITLE')},{{{','.join(map(str, enter))}}}}};", ""]
    return selection, "\n".join(out), refs, list(local), report
