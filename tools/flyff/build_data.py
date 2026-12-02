"""Compile the character build tables: stat points, the job skill tree and the Buff Pang's buff list.

Reference: NukeZero/Flyff-v15 937ca24. CProject::GetSkillPoint (Project.cpp:5148) prices one skill
level by dwItemKind1 from Constant.inc dwVagSP/dwExpertSP/dwProSP. CWndSkillTreeEx::GetSkillPoint
(WndField.cpp:7131) places the Vagrant icons on WIDC_CUSTOM2-4. character.inc SetBuffSkill gives the
NPC buff list that CDPSrvr::OnNPCBuff (DPSrvr.cpp:11117) casts, each at propSkillAdd row
dwSubDefine + level - 1.
"""

from .guide_npcs import _symbols
from .world import _cstring, _integer

KINDS = {"JTYPE_BASE": ("dwVagSP", 0), "JTYPE_EXPERT": ("dwExpertSP", 1), "JTYPE_PRO": ("dwProSP", 2)}
ICONS = {"SI_VAG_ONE_CLEANHIT": "WIDC_CUSTOM2", "SI_VAG_ONE_BRANDISH": "WIDC_CUSTOM3",
         "SI_VAG_ONE_OVERCUTTER": "WIDC_CUSTOM4"}
DSTS = ["DST_STR", "DST_STA", "DST_DEX", "DST_INT", "DST_HP_MAX", "DST_MP_MAX", "DST_FP_MAX"]
BUFF_NPC = "MaFl_Helper_ver12"


def _need(ok, message):
    if not ok:
        raise ValueError(message)


def _sheet(pack, path, category):
    doc = pack.tables["server", path]
    _need(doc["category"] == category and doc["status"] == "parsed", f"missing authoritative {path}")
    return doc["data"]


def _rows(sheet):
    return {r["key"]["symbol"]: (r["key"]["id"], dict(zip(sheet["columns"], r["values"], strict=True)))
            for r in sheet["records"]}


def _constant(tokens, name):
    values = {tokens[i + 2] for i, t in enumerate(tokens[:-2]) if t == name and tokens[i + 1] == "="}
    _need(len(values) == 1, f"Constant.inc {name} must have one value")
    return _integer(int(values.pop()), 1, 100, name)


def _buff_calls(tokens, owner):
    starts = [i for i, t in enumerate(tokens[:-1]) if t == owner and tokens[i + 1] == "{"]
    _need(len(starts) == 1, f"character.inc must define {owner} once")
    depth, calls, i = 0, [], starts[0] + 1
    while True:
        depth += {"{": 1, "}": -1}.get(tokens[i], 0)
        if depth == 0:
            return calls
        if tokens[i] == "SetBuffSkill":
            _need(tokens[i + 1] == "(" and tokens[i + 11] == ")", "malformed SetBuffSkill")
            args = tokens[i + 2:i + 11:2]
            calls.append((args[0], *[int(a) for a in args[1:]]))
        i += 1


def prepare_build(pack):
    """Return private/build.inc for stats.h, skills.h and buffs.h."""
    constants = pack.tables["server", "Constant.inc"]["data"]["tokens"]
    points = {kind: _constant(constants, name) for kind, (name, _) in KINDS.items()}
    skills = _rows(_sheet(pack, "propSkill.txt", "skills"))
    add = _sheet(pack, "propSkillAdd.csv", "skillRanks")
    ranks = {r["key"]["id"]: dict(zip(add["columns"], r["values"], strict=True)) for r in add["records"]}
    # CProject::LoadSkill (Project.cpp:381) lists job skills by dwReqDisLV; the SI_GEN_EVE_* rows carry none
    tree = [s for s, (_, f) in skills.items() if f["dwItemKind2"] == "JOB_VAGRANT" and f["dwItemKind1"] == "JTYPE_BASE"
            and f["dwReqDisLV"] is not None]
    tree.sort(key=lambda s: (skills[s][1]["dwReqDisLV"], skills[s][0]))
    _need(tree and set(tree) <= set(ICONS), "Vagrant skill tree outside the native icon slots")
    lines = [
        "#ifndef FF_BUILD_INC",
        "#define FF_BUILD_INC",
        "typedef struct { u32 id; const char *symbol; i32 kind, points, req_level, expert_max, "
        "re_skill1, re_level1, re_skill2, re_level2; const char *icon; } FfJobSkill;",
        "typedef struct { u32 id; const char *symbol; i32 level, min_level, max_level, expert_lv, expert_max; "
        "u32 time_ms; i32 dst[2], adj[2]; const char *dst_symbol[2]; } FfNpcBuff;",
        "enum { " + ", ".join(f"FF_B{d}" for d in DSTS) + ", FF_BDST_OTHER };",
    ]
    rows = []
    for symbol in tree:
        ident, f = skills[symbol]
        pre = []
        for n in (1, 2):
            req = f.get(f"dwReSkill{n}")
            _need(req is None or req in tree, f"{symbol}: prerequisite outside the tree")
            pre += [tree.index(req) if req else -1, _integer(f.get(f"dwReSkillLevel{n}") or 0, 0, 20, "req level")]
        rows.append("{" + ",".join([f"{ident}u", _cstring(symbol), str(KINDS[f["dwItemKind1"]][1]),
                                    str(points[f["dwItemKind1"]]), str(_integer(f["dwReqDisLV"], 1, 200, "level")),
                                    str(_integer(f["ExpertMax"], 1, 20, "ExpertMax")), *map(str, pre),
                                    _cstring(ICONS[symbol])]) + "},")
    buffs = []
    calls = _buff_calls(_sheet(pack, "character.inc", "characters")["tokens"], BUFF_NPC)
    _need(calls, f"{BUFF_NPC} has no SetBuffSkill")
    for symbol, level, lo, hi, time_ms in calls:
        _need(symbol in skills, f"unknown buff skill {symbol}")
        ident, f = skills[symbol]
        rank = ranks.get(f["dwSubDefine"] + level - 1)
        _need(rank and rank["dwName"] == symbol and rank["dwSkillLvl"] == level, f"{symbol}: no propSkillAdd row")
        dst = [rank[f"dwDestParam{n}"] for n in (1, 2)]
        adj = [int(rank[f"nAdjParamVal{n}"] or 0) for n in (1, 2)]
        buffs.append("{" + ",".join([f"{ident}u", _cstring(symbol), str(level), str(lo), str(hi),
                                     str(f["dwExpertLV"]), str(f["ExpertMax"]),
                                     f"{_integer(time_ms, 1, 0x7fffffff, 'buff time')}u",
                                     "{" + ",".join(f"FF_B{d}" if d in DSTS else ("FF_BDST_OTHER" if d else "-1")
                                                    for d in dst) + "}",
                                     "{" + ",".join(map(str, adj)) + "}",
                                     "{" + ",".join(_cstring(d) if d else "0" for d in dst) + "}"]) + "},")
    neuz = _symbols(pack, "client", "defineNeuz.h")
    lines += [
        f"enum {{ FF_JOB_SKILL_COUNT = {len(rows)}, FF_NPC_BUFF_COUNT = {len(buffs)} }};",
        f"#define FF_MMI_NPC_BUFF {neuz['MMI_NPC_BUFF']}u",
        f"static const char ff_npc_buff_owner[] = {_cstring(BUFF_NPC)};",
        "static const FfJobSkill ff_job_skills[] = {\n" + "\n".join(rows) + "\n};",
        "static const FfNpcBuff ff_npc_buffs[] = {\n" + "\n".join(buffs) + "\n};",
        "#endif",
    ]
    return "\n".join(lines) + "\n"
