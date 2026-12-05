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
# the first jobs the port changes into (call-path specs 06 and 08); their JTYPE_EXPERT skills join the Vagrant's
EXPERT_JOBS = ("JOB_MERCENARY", "JOB_ASSIST")
# dwExeTarget, dwSkillType and dwReferTarget values the skill casts tell apart (MoverSkill.cpp:288-887,
# Ctrl.cpp:1133-1210)
EXES = ("EXT_MELEEATK", "EXT_ANOTHERWITH", "EXT_SELFCHGPARAMET", "EXT_OBJCHGPARAMET")
SKILL_TYPES = ("KT_SKILL", "KT_MAGIC")
REFERS = ("RT_ATTACK", "RT_TIME", "RT_HEAL")
REFER_STATS = ("DST_STR", "DST_STA", "DST_DEX", "DST_INT")
# CMover::GetAttackRange (MoverMsg.cpp:140-150), metres
RANGES = {"AR_SHORT": 2.0, "AR_LONG": 3.0, "AR_FAR": 4.0, "AR_RANGE": 10.0, "AR_WAND": 15.0, "AR_HRANGE": 6.0}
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
    definitions = {k: v for (side, _), doc in pack.tables.items()
                   if side == "server" and doc.get("category") == "definitions" and doc.get("status") == "parsed"
                   for k, v in doc["data"].get("symbols", {}).items()}
    # CProject::LoadSkill (Project.cpp:381) lists each job's skills by dwReqDisLV; the SI_GEN_EVE_* rows carry none.
    # The Vagrant's come first, as m_aJobSkill's first MAX_JOB_SKILL slots (Mover.cpp:1487-1498), then each first
    # job's own JTYPE_EXPERT skills, which SetJobSkill adds after them on the job change
    tree = [s for s, (_, f, _r) in skills.items() if f["dwItemKind2"] == "JOB_VAGRANT" and f["dwItemKind1"] == "JTYPE_BASE"
            and f["dwReqDisLV"] is not None]
    tree.sort(key=lambda s: (skills[s][1]["dwReqDisLV"], skills[s][0]))
    _need(tree and set(tree) <= set(ICONS), "Vagrant skill tree outside the native icon slots")
    for job in EXPERT_JOBS:
        _need(job in definitions, f"unknown {job}")
        own = [s for s, (_, f, _r) in skills.items() if f["dwItemKind2"] == job and f["dwItemKind1"] == "JTYPE_EXPERT"
               and f["dwReqDisLV"] is not None]
        tree += sorted(own, key=lambda s: (skills[s][1]["dwReqDisLV"], skills[s][0]))
    lines = [
        "#ifndef FF_BUILD_INC",
        "#define FF_BUILD_INC",
        "typedef struct { u32 id; const char *symbol; i32 kind, points, req_level, expert_max, "
        "re_skill1, re_level1, re_skill2, re_level2, combo; const char *icon; i32 handed, job, link_kind; "
        "} FfJobSkill;",
        "enum { " + ", ".join(f"FF_{k}" for k, _ in sorted(KINDS.items(), key=lambda kv: kv[1][1])) + " };",
        # dwComboStyle, the order CWndTaskBar::CheckAddSkill keeps in the Action Slot (WndTaskBar.cpp:1665-1782)
        "enum { FF_COMBO_NONE, " + ", ".join(f"FF_COMBO_{c[3:]}" for c in COMBOS) + " };",
        "typedef struct { u32 id; const char *symbol; i32 level, min_level, max_level, expert_lv, expert_max; "
        "u32 time_ms; i32 dst[2], adj[2]; const char *dst_symbol[2]; const char *owner; u32 blocked_by; const char *name; } FfNpcBuff;",
        "enum { " + ", ".join(f"FF_B{d}" for d in DSTS) + ", FF_BDST_OTHER };",
        "enum { FF_EXT_OTHER, " + ", ".join(f"FF_{e}" for e in EXES) + " };",
        "enum { " + ", ".join(f"FF_{k}" for k in SKILL_TYPES) + " };",
        "enum { FF_RT_NONE, " + ", ".join(f"FF_{r}" for r in REFERS) + " };",
        # a job skill's propSkill fields a cast reads, in ff_job_skills order
        "typedef struct { i32 type, exe, now; f32 range; i32 refer_stat[2], refer_target[2], refer_value[2], "
        "evildoing; } FfJobSkillCast;",
        # one learned level's propSkillAdd row: -1 for an unset time; heal is the DST_HP amount
        "typedef struct { u32 skill; i32 rank, row_level, mp, fp, casting_ms, cooldown_ms, skill_time_ms, heal; "
        "} FfJobSkillRank;",
    ]
    # dwHanded, the hold DoUseSkill asks of the active hand (MoverSkill.cpp:600-619); NULL_ID asks none. dwLinkKind,
    # the IK3 it asks of that hand or the shield (:470-570); NULL_ID asks none
    hands = {k: v for k, v in definitions.items() if k.startswith("HD_")}
    rows = []
    for symbol in tree:
        ident, f, _ = skills[symbol]
        handed, link = f.get("dwHanded"), f.get("dwLinkKind")
        _need(handed is None or handed in hands, f"{symbol}: unknown dwHanded")
        _need(link is None or (link.startswith("IK3_") and link in definitions), f"{symbol}: unknown dwLinkKind")
        _need(f["dwItemKind2"] in definitions, f"{symbol}: unknown job")
        pre = []
        for n in (1, 2):
            req = f.get(f"dwReSkill{n}")
            _need(req is None or req in tree[:tree.index(symbol)], f"{symbol}: prerequisite outside the tree before it")
            pre += [tree.index(req) if req else -1, _integer(f.get(f"dwReSkillLevel{n}") or 0, 0, 20, "req level")]
        rows.append("{" + ",".join([f"{ident}u", _cstring(symbol), str(KINDS[f["dwItemKind1"]][1]),
                                    str(points[f["dwItemKind1"]]), str(_integer(f["dwReqDisLV"], 1, 200, "level")),
                                    str(_integer(f["ExpertMax"], 1, 20, "ExpertMax")), *map(str, pre),
                                    str(COMBOS.index(f["dwComboStyle"]) + 1 if f.get("dwComboStyle") in COMBOS else 0),
                                    _cstring(ICONS[symbol]) if symbol in ICONS else "NULL",
                                    str(-1 if handed is None else _integer(int(hands[handed]), 0, 16, "handed")),
                                    str(_integer(int(definitions[f["dwItemKind2"]]), 0, 31, "job")),
                                    str(-1 if link is None else _integer(int(definitions[link]), 0, 0xffff, "link"))])
                    + "},")
    names = _strings(pack, ("server", "propSkill.txt.txt"))
    casts, rank_rows, skill_buffs = [], [], []
    for i, symbol in enumerate(tree):
        ident, f, refs = skills[symbol]
        _need(f["dwSkillType"] in SKILL_TYPES, f"{symbol}: unknown dwSkillType")
        _need(f.get("dwAttackRange") is None or f["dwAttackRange"] in RANGES, f"{symbol}: unknown dwAttackRange")
        refer = []
        for n in (1, 2):
            stat, target = f.get(f"dwReferStat{n}"), f.get(f"dwReferTarget{n}")
            _need(target is None or (target in REFERS and stat in REFER_STATS), f"{symbol}: unknown refer {n}")
            refer.append((REFER_STATS.index(stat) if target else -1, REFERS.index(target) + 1 if target else 0,
                          _integer(f.get(f"dwReferValue{n}") or 0, 0, 0x7fffffff, "refer value") if target else 0))
        casts.append("{" + ",".join([str(SKILL_TYPES.index(f["dwSkillType"])),
                                     str(EXES.index(f["dwExeTarget"]) + 1 if f["dwExeTarget"] in EXES else 0),
                                     str(int(f["dwUseChance"] == "WUI_NOW")),
                                     f"{RANGES.get(f.get('dwAttackRange'), 0.0)}f",
                                     "{" + ",".join(str(r[0]) for r in refer) + "}",
                                     "{" + ",".join(str(r[1]) for r in refer) + "}",
                                     "{" + ",".join(str(r[2]) for r in refer) + "}",
                                     str(int(f.get("nEvildoing") or 0))]) + "},")
        if f["dwItemKind1"] != "JTYPE_EXPERT":
            continue
        # GetAddSkillProp reads row dwSubDefine + level - 1 (Project.cpp:884-900), whatever its own dwSkillLvl says
        # (SA_CIRCLEHEALING_L02 says 1); the refer formulas read that dwSkillLvl (MoverActEvent.cpp:179, 378)
        sub = f["dwSubDefine"] if type(f["dwSubDefine"]) is int else refs["dwSubDefine"]["id"]
        for level in range(1, f["ExpertMax"] + 1):
            rank = ranks.get(sub + level - 1)
            _need(rank and rank["dwName"] == symbol, f"{symbol}: no level {level} row")
            dst = [rank[f"dwDestParam{n}"] for n in (1, 2)]
            adj = [int(rank[f"nAdjParamVal{n}"] or 0) for n in (1, 2)]
            time = rank["dwSkillTime"]
            # an unset dwCooldown takes the skill's dwSkillReady, and a skill row older than version 9 then keeps a
            # quarter of its dwCastingTime (Project.cpp:2594-2600)
            cooldown, casting = rank["dwCooldown"], _integer(rank["dwCastingTime"] or 0, 0, 600000, "casting")
            if cooldown is None:
                cooldown = f.get("dwSkillReady")
                casting = casting // 4 if _integer(f["ver"], 0, 99, "ver") < 9 else casting
            rank_rows.append("{" + ",".join([f"{i}u", str(level), str(_integer(rank["dwSkillLvl"], 0, 20, "row level")),
                                             str(_integer(rank["dwReqMp"] or 0, 0, 99999, "mp")),
                                             str(_integer(rank["dwRepFp"] or 0, 0, 99999, "fp")),
                                             str(casting),
                                             str(-1 if cooldown is None
                                                 else _integer(cooldown, 0, 3600000, "cooldown")),
                                             str(-1 if time is None else _integer(time, 0, 0x7fffffff, "skill time")),
                                             str(adj[dst.index("DST_HP")] if "DST_HP" in dst else 0)]) + "},")
            # a skill that holds a buff for its time, as CBuffMgr keeps it (Ctrl.cpp:1153-1187)
            if time is not None and "DST_HP" not in dst and f["dwExeTarget"] in EXES[1:]:
                _need(names.get(f.get("szName")), f"{symbol}: no name")
                skill_buffs.append("{" + ",".join([f"{ident}u", _cstring(symbol), str(level), str(f["dwReqDisLV"]),
                                                   "0", str(f["dwExpertLV"]), str(f["ExpertMax"]), f"{time}u",
                                                   "{" + ",".join(f"FF_B{d}" if d in DSTS else
                                                                  ("FF_BDST_OTHER" if d else "-1") for d in dst) + "}",
                                                   "{" + ",".join(map(str, adj)) + "}",
                                                   "{" + ",".join(_cstring(d) if d else "0" for d in dst) + "}",
                                                   "NULL", "0u", _cstring(names.get(f.get("szName")))]) + "},")
    buffs = []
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
    # DoUseItemFood's reduced heal (MoverSkill.cpp:3096-3108), DoUseSkill's wrong hold, missing element and higher
    # buff (MoverSkill.cpp:470-596), a timed item used in flight (Mover.cpp:2817-2822) and a Blinkwing under its level
    # (MoverSkill.cpp:1783-1788)
    tids = ("TID_GAME_NPCBUFF_LEVELLIMIT", "TID_GAME_NPCBUFF_FAILED", "TID_GAME_REQFP", "TID_GAME_BLOCKTARGETING",
            "TID_RESKILLPOINT_ERROR", "TID_PK_BLINK_LIMIT", "TID_GAME_LIMITHP", "TID_GAME_LIMITMP", "TID_GAME_LIMITFP",
            "TID_GAME_WRONGITEM", "TID_SKILL_NOTELEWEAPON", "TID_GAME_DONOTUSEBUFF", "TID_PK_FLIGHT_NOUSE",
            "TID_GAME_USINGNOTLEVEL")
    said = _text_client(pack, {k: text_ids[k] for k in tids})
    texts = [said.get(text_ids[k]) for k in tids]
    _need(all(texts) and texts[0].count("%s") == 2 and texts[1].count("%s") == 1 and "%%" not in "".join(texts),
          "missing NPC buff texts")
    lines += [
        f"enum {{ FF_JOB_SKILL_COUNT = {len(rows)}, FF_NPC_BUFF_COUNT = {len(buffs)}, "
        f"FF_JOB_SKILL_RANK_COUNT = {len(rank_rows)}, FF_SKILL_BUFF_COUNT = {len(skill_buffs)} }};",
        f"#define FF_MMI_NPC_BUFF {neuz['MMI_NPC_BUFF']}u",
        "static const FfJobSkill ff_job_skills[] = {\n" + "\n".join(rows) + "\n};",
        "static const FfNpcBuff ff_npc_buffs[] = {\n" + "\n".join(buffs) + "\n};",
        "static const FfJobSkillCast ff_job_skill_casts[] = {\n" + "\n".join(casts) + "\n};",
        "static const FfJobSkillRank ff_job_skill_ranks[] = {\n" + "\n".join(rank_rows or ["{0}"]) + "\n};",
        "static const FfNpcBuff ff_skill_buffs[] = {\n" + "\n".join(skill_buffs or ["{0}"]) + "\n};",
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
        "static const char *const ff_skill_noteleweapon_text = " + _cstring(texts[10]) + ";",
        "static const char *const ff_skill_donotusebuff_text = " + _cstring(texts[11]) + ";",
        "static const char *const ff_flight_nouse_text = " + _cstring(texts[12]) + ";",
        "static const char *const ff_using_not_level_text = " + _cstring(texts[13]) + ";",
        "#endif",
    ]
    return "\n".join(lines) + "\n"
