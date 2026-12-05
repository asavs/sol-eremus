"""Compile the character build tables: stat points, the job skill tree and the Buff Pang's buff list.

Reference: NukeZero/Flyff-v15 937ca24. CProject::GetSkillPoint (Project.cpp:5148) prices one skill
level by dwItemKind1 from Constant.inc dwVagSP/dwExpertSP/dwProSP. CWndSkillTreeEx::GetSkillPoint
(WndField.cpp:7131) places the Vagrant icons on WIDC_CUSTOM2-4. character.inc SetBuffSkill gives the
NPC buff lists, per character key, that CDPSrvr::OnNPCBuff (DPSrvr.cpp:11117) casts, each at propSkillAdd row
dwSubDefine + level - 1.
"""

from .guide_npcs import _symbols
from .npcs import _text_client
from .tutorial_data import _strings
from .world import _cstring, _integer

KINDS = {"JTYPE_BASE": ("dwVagSP", 0), "JTYPE_EXPERT": ("dwExpertSP", 1), "JTYPE_PRO": ("dwProSP", 2)}
COMBOS = ("CT_STEP", "CT_CIRCLE", "CT_FINISH", "CT_GENERAL")
ICONS = {"SI_VAG_ONE_CLEANHIT": "WIDC_CUSTOM2", "SI_VAG_ONE_BRANDISH": "WIDC_CUSTOM3",
         "SI_VAG_ONE_OVERCUTTER": "WIDC_CUSTOM4"}
DSTS = ["DST_STR", "DST_STA", "DST_DEX", "DST_INT", "DST_HP_MAX", "DST_MP_MAX", "DST_FP_MAX", "DST_SPEED", "DST_ATTACKSPEED",
        "DST_BLOCK_MELEE", "DST_ADJ_HITRATE"]
CHARACTER_FILES = ("character.inc", "character-etc.inc", "character-school.inc")
# CDPSrvr::OnNPCBuff (DPSrvr.cpp:11131) skips an event buff while the player holds the matching Assist buff
EVENT_BLOCKERS = {"SI_GEN_EVE_QUICKSTEP": "SI_ASS_CHEER_QUICKSTEP", "SI_GEN_EVE_HASTE": "SI_ASS_CHEER_HASTE",
                  "SI_GEN_EVE_HEAPUP": "SI_ASS_CHEER_HEAPUP", "SI_GEN_EVE_ACCURACY": "SI_ASS_CHEER_ACCURACY"}


def _need(ok, message):
    if not ok:
        raise ValueError(message)


def _sheet(pack, path, category):
    doc = pack.tables["server", path]
    _need(doc["category"] == category and doc["status"] == "parsed", f"missing authoritative {path}")
    return doc["data"]


def _rows(sheet):
    return {r["key"]["symbol"]: (r["key"]["id"], dict(zip(sheet["columns"], r["values"], strict=True)),
                                 r.get("references", {})) for r in sheet["records"]}


def _constant(tokens, name):
    values = {tokens[i + 2] for i, t in enumerate(tokens[:-2]) if t == name and tokens[i + 1] == "="}
    _need(len(values) == 1, f"Constant.inc {name} must have one value")
    return _integer(int(values.pop()), 1, 100, name)


def _buff_calls(tokens):
    """(owner, skill, level, min level, max level, ms) for every SetBuffSkill, owner being the top-level block."""
    depth, owner, calls = 0, None, []
    for i, t in enumerate(tokens):
        if t == "{":
            owner = tokens[i - 1] if depth == 0 else owner
            depth += 1
        elif t == "}":
            depth -= 1
        elif t == "SetBuffSkill":
            _need(depth > 0 and tokens[i + 1] == "(" and tokens[i + 11] == ")", "malformed SetBuffSkill")
            args = tokens[i + 2:i + 11:2]
            calls.append((owner, args[0], *[int(a) for a in args[1:]]))
    return calls


def prepare_build(pack):
    """Return private/build.inc for stats.h, skills.h and buffs.h."""
    constants = pack.tables["server", "Constant.inc"]["data"]["tokens"]
    points = {kind: _constant(constants, name) for kind, (name, _) in KINDS.items()}
    skills = _rows(_sheet(pack, "propSkill.txt", "skills"))
    add = _sheet(pack, "propSkillAdd.csv", "skillRanks")
    ranks = {r["key"]["id"]: dict(zip(add["columns"], r["values"], strict=True)) for r in add["records"]}
    # CProject::LoadSkill (Project.cpp:381) lists job skills by dwReqDisLV; the SI_GEN_EVE_* rows carry none
    tree = [s for s, (_, f, _r) in skills.items() if f["dwItemKind2"] == "JOB_VAGRANT" and f["dwItemKind1"] == "JTYPE_BASE"
            and f["dwReqDisLV"] is not None]
    tree.sort(key=lambda s: (skills[s][1]["dwReqDisLV"], skills[s][0]))
    _need(tree and set(tree) <= set(ICONS), "Vagrant skill tree outside the native icon slots")
    lines = [
        "#ifndef FF_BUILD_INC",
        "#define FF_BUILD_INC",
        "typedef struct { u32 id; const char *symbol; i32 kind, points, req_level, expert_max, "
        "re_skill1, re_level1, re_skill2, re_level2, combo; const char *icon; i32 handed; } FfJobSkill;",
        # dwComboStyle, the order CWndTaskBar::CheckAddSkill keeps in the Action Slot (WndTaskBar.cpp:1665-1782)
        "enum { FF_COMBO_NONE, " + ", ".join(f"FF_COMBO_{c[3:]}" for c in COMBOS) + " };",
        "typedef struct { u32 id; const char *symbol; i32 level, min_level, max_level, expert_lv, expert_max; "
        "u32 time_ms; i32 dst[2], adj[2]; const char *dst_symbol[2]; const char *owner; u32 blocked_by; const char *name; } FfNpcBuff;",
        "enum { " + ", ".join(f"FF_B{d}" for d in DSTS) + ", FF_BDST_OTHER };",
    ]
    # dwHanded, the hold DoUseSkill asks of the active hand (MoverSkill.cpp:600-619); NULL_ID asks none
    hands = {k: v for (side, _), doc in pack.tables.items()
             if side == "server" and doc.get("category") == "definitions" and doc.get("status") == "parsed"
             for k, v in doc["data"].get("symbols", {}).items() if k.startswith("HD_")}
    rows = []
    for symbol in tree:
        ident, f, _ = skills[symbol]
        handed = f.get("dwHanded")
        _need(handed is None or handed in hands, f"{symbol}: unknown dwHanded")
        pre = []
        for n in (1, 2):
            req = f.get(f"dwReSkill{n}")
            _need(req is None or req in tree, f"{symbol}: prerequisite outside the tree")
            pre += [tree.index(req) if req else -1, _integer(f.get(f"dwReSkillLevel{n}") or 0, 0, 20, "req level")]
        rows.append("{" + ",".join([f"{ident}u", _cstring(symbol), str(KINDS[f["dwItemKind1"]][1]),
                                    str(points[f["dwItemKind1"]]), str(_integer(f["dwReqDisLV"], 1, 200, "level")),
                                    str(_integer(f["ExpertMax"], 1, 20, "ExpertMax")), *map(str, pre),
                                    str(COMBOS.index(f["dwComboStyle"]) + 1 if f.get("dwComboStyle") in COMBOS else 0),
                                    _cstring(ICONS[symbol]),
                                    str(-1 if handed is None else _integer(int(hands[handed]), 0, 16, "handed"))]) + "},")
    buffs = []
    names = _strings(pack, ("server", "propSkill.txt.txt"))
    calls = [c for name in CHARACTER_FILES if ("server", name) in pack.tables
             for c in _buff_calls(_sheet(pack, name, "characters")["tokens"])]
    _need(calls, "no character carries SetBuffSkill")
    for owner, symbol, level, lo, hi, time_ms in calls:
        _need(symbol in skills, f"unknown buff skill {symbol}")
        ident, f, refs = skills[symbol]
        sub = f["dwSubDefine"] if type(f["dwSubDefine"]) is int else refs["dwSubDefine"]["id"]
        rank = ranks.get(sub + level - 1)
        _need(rank and rank["dwName"] == symbol and rank["dwSkillLvl"] == level, f"{symbol}: no propSkillAdd row")
        _need(names.get(f.get("szName")), f"{symbol}: no name")
        dst = [rank[f"dwDestParam{n}"] for n in (1, 2)]
        adj = [int(rank[f"nAdjParamVal{n}"] or 0) for n in (1, 2)]
        buffs.append("{" + ",".join([f"{ident}u", _cstring(symbol), str(level), str(lo), str(hi),
                                     str(f["dwExpertLV"]), str(f["ExpertMax"]),
                                     f"{_integer(time_ms, 1, 0x7fffffff, 'buff time')}u",
                                     "{" + ",".join(f"FF_B{d}" if d in DSTS else ("FF_BDST_OTHER" if d else "-1")
                                                    for d in dst) + "}",
                                     "{" + ",".join(map(str, adj)) + "}",
                                     "{" + ",".join(_cstring(d) if d else "0" for d in dst) + "}",
                                     _cstring(owner), f"{skills[EVENT_BLOCKERS[symbol]][0]}u" if symbol in EVENT_BLOCKERS
                                     else "0u", _cstring(names.get(f.get("szName")))]) + "},")
    neuz = _symbols(pack, "client", "defineNeuz.h")
    # OnNPCBuff's AddDefinedText (DPSrvr.cpp:11142-11148, 11172-11177) as CDPClient shows it, %s as str_format's %
    text_ids = _symbols(pack, "client", "defineText.h")
    # DoUseSkill's FP refusal (MoverSkill.cpp:730-735), the arrival's blocked line (MoverMove.cpp:296-300) and
    # OnDoUseSkillPoint's refusal (DPSrvr.cpp:3282-3296), a second cast while one runs (Mover.cpp:8596-8598) and
    # DoUseItemFood's reduced heal (MoverSkill.cpp:3096-3108), a timed item used in flight (Mover.cpp:2817-2822) and
    # a Blinkwing under its level (MoverSkill.cpp:1783-1788)
    tids = ("TID_GAME_NPCBUFF_LEVELLIMIT", "TID_GAME_NPCBUFF_FAILED", "TID_GAME_REQFP", "TID_GAME_BLOCKTARGETING",
            "TID_RESKILLPOINT_ERROR", "TID_PK_BLINK_LIMIT", "TID_GAME_LIMITHP", "TID_GAME_LIMITMP", "TID_GAME_LIMITFP",
            "TID_GAME_WRONGITEM", "TID_PK_FLIGHT_NOUSE", "TID_GAME_USINGNOTLEVEL")
    said = _text_client(pack, {k: text_ids[k] for k in tids})
    texts = [said.get(text_ids[k]) for k in tids]
    _need(all(texts) and texts[0].count("%s") == 2 and texts[1].count("%s") == 1 and "%%" not in "".join(texts),
          "missing NPC buff texts")
    lines += [
        f"enum {{ FF_JOB_SKILL_COUNT = {len(rows)}, FF_NPC_BUFF_COUNT = {len(buffs)} }};",
        f"#define FF_MMI_NPC_BUFF {neuz['MMI_NPC_BUFF']}u",
        "static const FfJobSkill ff_job_skills[] = {\n" + "\n".join(rows) + "\n};",
        "static const FfNpcBuff ff_npc_buffs[] = {\n" + "\n".join(buffs) + "\n};",
        "static const char *const ff_npc_buff_level_text = " + _cstring(texts[0].replace("%s", "%")) + ";",
        "static const char *const ff_npc_buff_failed_text = " + _cstring(texts[1].replace("%s", "%")) + ";",
        "static const char *const ff_skill_reqfp_text = " + _cstring(texts[2]) + ";",
        "static const char *const ff_skill_block_text = " + _cstring(texts[3]) + ";",
        "static const char *const ff_skill_points_text = " + _cstring(texts[4]) + ";",
        "static const char *const ff_blink_limit_text = " + _cstring(texts[5]) + ";",
        "static const char *const ff_limit_hp_text = " + _cstring(texts[6]) + ";",
        "static const char *const ff_limit_mp_text = " + _cstring(texts[7]) + ";",
        "static const char *const ff_limit_fp_text = " + _cstring(texts[8]) + ";",
        "static const char *const ff_skill_wrongitem_text = " + _cstring(texts[9]) + ";",
        "static const char *const ff_flight_nouse_text = " + _cstring(texts[10]) + ";",
        "static const char *const ff_using_not_level_text = " + _cstring(texts[11]) + ";",
        "#endif",
    ]
    return "\n".join(lines) + "\n"
