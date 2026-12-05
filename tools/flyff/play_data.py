"""Compile a bounded ordinary-ground-monster encounter from a verified US-v15 pack.

Runtime rules use the v15 reference at NukeZero/Flyff-v15, 937ca24:
WorldFile::ReadRespawn and CRespawner::Add for wave clocks, CWorldMng for
revival destinations, CObj::GetRadius for reach, CMover::SetMotion for
weapon offsets, and MoverAttack.cpp for neutral gear vs. native elements.
All resource IDs, bindings and table values are resolved from the input.
"""

import re
from copy import deepcopy
from math import floor, isfinite

from .models import _glb, _motion_times, typed_key
from .world import CELLS, _cstring, _float, _integer, _vector, selected_tile

MOTIONS = ("MTI_STAND", "MTI_WALK", "MTI_RUN", "MTI_ATK1", "MTI_DMG1", "MTI_DIE1")
# the avatar also backs with MTI_BACK and jumps through MTI_JUMP1..4 (ActionMoverState.cpp:254-262, 370-409;
# ActionMoverMsg.cpp:516-519)
PLAYER_MOTIONS = MOTIONS + ("MTI_BACK", "MTI_JUMP1", "MTI_JUMP2", "MTI_JUMP3", "MTI_JUMP4")
# a mob flung by a force death flies in MTI_DMGFLY and lies in MTI_DMGDIE (ActionMoverMsg.cpp:953-960;
# ActionMoverState.cpp:478-497)
MOB_MOTIONS = MOTIONS + ("MTI_DMGFLY", "MTI_DMGDIE")
# the first-job skills whose cast this port runs (call-path spec 09)
CAST_SKILLS = ("SI_ASS_HEAL_HEALING", "SI_ASS_CHEER_MENTALSIGN", "SI_ASS_CHEER_HEAPUP", "SI_ASS_CHEER_QUICKSTEP",
               "SI_ASS_CHEER_BEEFUP", "SI_ASS_CHEER_HASTE", "SI_ASS_CHEER_STONEHAND", "SI_MER_SUP_SWORDMASTER",
               "SI_MER_SUP_IMPOWERWEAPON")
SCHEMA = {
    "Mob": {
        "unsigned": "id item_id",
        "const char *": "model_key name attack3_motion",
        "int": "level hp str sta dex hr er armor atk_min atk_max atk3_min atk3_max reattack_ms xp scan "
        "npc_atk_bp pc_def_bp pc_atk_bp npc_def_bp gold_min gold_max max_item random_opts correction unowned "
        "kind_once fly_by_attack near_split gold_row berserk_hp flying",
        "float": "speed radius scale attack_range berserk_mul",
    },
    "Spawn": {"int": "spec count rgn_time seconds attack_count", "float": "x y z xmin zmin xmax zmax angle"},
    "ItemSpawn": {"unsigned": "item", "int": "count rgn_time seconds item_min item_max rated",
                  "float": "x y z xmin zmin xmax zmax"},
    "Job": {
        "unsigned": "id item_id",
        "const char *": "symbol name attack_motion attack2_motion attack3_motion attack4_motion",
        "float": "hp mp fp defense block critical sword axe staff stick knuckle wand yoyo reach speed weapon_speed hp_recovery "
        "mp_recovery fp_recovery",
        "int": "atk_min atk_max add_skill_min add_skill_max weapon_type",
    },
    "Skill": {
        "unsigned": "id",
        "const char *": "motion",
        "int": "level rank min max fp mp cooldown_ms cast_ms refer",
        "float": "range reach",
    },
    "SkillRank": {"unsigned": "skill", "int": "rank min max fp mp"},
    "SkillCast": {"unsigned": "id", "const char *": "motion loop fire"},
    "MobDrop": {"unsigned": "item probability", "int": "spec count counted option"},
    "MobKind": {"unsigned": "item", "int": "spec kind luck option"},
    "Luck": {"unsigned": "chance"},
    "Hand": {"unsigned": "item", "int": "job"},
    "Level": {"long long": "xp cap", "int": "points"},
    "PartyLevel": {"int": "exp point"},
    "Player": {"unsigned": "id", "float": "speed radius"},
    "Revival": {"float": "x y z"},
    "RevivalRect": {"float": "xmin zmin xmax zmax x y z"},
    "SafetyRect": {"float": "xmin zmin xmax zmax"},
}


def _need(ok, message):
    if not ok:
        raise ValueError(message)


def _one(rows, label):
    matches = list(rows)
    _need(len(matches) == 1, f"expected exactly one {label}, found {len(matches)}")
    return matches[0]


def _num(value):
    _need(type(value) in (int, float) and abs(value) < 3.4e38 and isfinite(value), "invalid native float")
    return float(value)


def _uint(value):
    return _integer(value, 0, 0xFFFFFFFF, "native id")


def _count(value):
    return _integer(value, 0, 0x7FFFFFFF, "native integer")


def _optional_count(value):
    return 0 if value is None else _count(value)


def _table(pack, path, category):
    doc = pack.tables["server", path]
    _need(doc["category"] == category and doc["status"] == "parsed", f"missing authoritative {path}")
    return doc["data"]


def _job_names(pack):
    # LoadEtc's job block: symbol, name text, base job, type (Project.cpp:908-930); GetJobString shows that name
    # (MoverParam.cpp:353-359)
    texts = _table(pack, "etc.txt.txt", "locale")["strings"]
    names = {}
    for record in _table(pack, "etc.inc", "miscGameplayGroups")["records"]:
        v = record["values"]
        if len(v) == 4 and v[0].startswith("JOB_") and v[1] in texts:
            names.setdefault(v[0], texts[v[1]])
    return names


def _row(sheet, domain, key):
    col = "symbol" if isinstance(key, str) else "id"
    record = _one((r for r in sheet["records"] if r["key"].get(col) == key), f"{domain} {key}")
    ident = record["key"]
    _need(ident["domain"] == domain, f"invalid {domain} row")
    ident_id = _uint(ident["id"])
    if col == "symbol":
        _one((r for r in sheet["records"] if r["key"]["id"] == ident_id), f"{domain} ID {ident_id}")
    fields = dict(zip(sheet["columns"], record["values"], strict=True))
    return fields, record["references"], ident


# the world server's language and sub-language (WORLDSERVER/WorldServer.rc:137-138: IDS_LANG 1, IDS_SUBLANG 0)
SERVER_LANGUAGE = (1, 0)
LANGUAGES = {"LANG_KOR": 0, "LANG_ENG": 1, "LANG_JAP": 2, "LANG_CHI": 3, "LANG_THA": 4, "LANG_TWN": 5, "LANG_GER": 6,
             "LANG_SPA": 7, "LANG_FRE": 8, "LANG_HK": 9, "LANG_POR": 10, "LANG_VTN": 11, "LANG_RUS": 12}


def _world_drop_except(pack):
    """CProject::m_setExcept (LoadExcept, Project.cpp:4646-4730): items whose worldDrop is 0 in the server's language"""
    out, lang, item = set(), None, None
    for record in _table(pack, "except.txt", "regionalExceptions")["records"]:
        values = record["values"]
        if values and values[0] in LANGUAGES and len(values) > 1:
            lang = (LANGUAGES[values[0]], values[1])
        elif record.get("references", {}).get("0", {}).get("domain") == "item":
            item = record["references"]["0"]["id"]
        elif values and values[0] == "worldDrop" and lang == SERVER_LANGUAGE and values[2] == 0:
            out.add(item)
    return out


def mover_drop_items(pack, movers):
    """(id, symbol) of every item the movers can drop: their DropItem, DropKind and QuestItem rows and the level-range event rows
    LoadDropEvent adds to their generator (Project.cpp:3612-3654)"""
    drops = pack.catalog("tables")["drops"]["monsters"]
    out = {(row["item"]["id"], row["item"]["symbol"]) for m in drops.values() if m["symbol"] in movers
           for row in [*m["items"], *m["questItems"]]}
    out |= {(c["id"], c["symbol"]) for m in drops.values() if m["symbol"] in movers for k in m["kinds"]
            for c in k["candidates"]}
    mover_sheet, item_sheet = _table(pack, "propMover.txt", "movers"), _table(pack, "propItem.txt", "items")
    levels = [_row(mover_sheet, "mover", symbol)[0]["dwLevel"] for symbol in movers]
    out |= {(e["id"], e["symbol"]) for e in _event_drops(pack, item_sheet) if any(e["low"] <= l <= e["high"] for l in levels)}
    return sorted(out)


def _event_drops(pack, item_sheet):
    """CProject::LoadDropEvent (Project.cpp:3612-3654): each DropItem(item, probability, level, number, min, max) in
    file order, the Buff Breaker's probability halved outside Korea, items in m_setExcept skipped"""
    tokens = _table(pack, "propDropEvent.inc", "eventDrops")["tokens"]
    excepted = _world_drop_except(pack)
    out, i = [], 0
    while i < len(tokens):
        if tokens[i] != "DropItem":
            i += 1
            continue
        args = tokens[i + 2 : i + 13 : 2]
        _need(tokens[i + 1] == "(" and tokens[i + 13] == ")", "malformed DropItem event row")
        item, _, iid = _row(item_sheet, "item", args[0])
        probability = int(args[1])
        if iid["symbol"] == "II_GEN_SKILL_BUFFBREAKER" and SERVER_LANGUAGE[0] != 0:
            probability = int(probability * 0.5)
        if iid["id"] not in excepted:
            out.append(dict(item=item, id=_uint(iid["id"]), symbol=iid["symbol"], probability=probability, number=int(args[3]),
                            low=int(args[4]), high=int(args[5])))
        i += 14
    return out


def _ref(fields, refs, field, domain):
    r = refs[field]
    _need(
        r["domain"] == domain and r.get("symbol", r["id"]) == fields[field],
        f"{field} disagrees with {domain} reference",
    )
    return _uint(r["id"])


def _motion(binding, token):
    m = binding["motions"].get(token)
    _need(
        m and m.get("asset") and m.get("source") and not m.get("ambiguous"),
        f"{binding['symbol']}: missing native {token}",
    )
    return _uint(m["id"])


def _hit_motion(pack, binding, token):
    """the clip's earliest MA_HIT key in seconds, where the swing deals its blow (ActionMoverState.cpp:1080, 1123-1125);
    a key at 0 is a hit on the first frame, a clip with none is refused"""
    _motion(binding, token)
    duration, hit = _motion_times(*_glb(pack.path(binding["motions"][token]["asset"])))
    _need(duration > 0 and hit >= 0, f"{binding['symbol']}: {token} has no hit event")
    return hit


def _radius(pack, models, parts, scale):
    bounds = []
    for part in parts:
        mesh = _one(
            (
                m
                for m in models["meshes"].values()
                if m["sourceRoot"] == "client"
                and m["source"].casefold() == part["source"].casefold()
                and any(v["asset"] == part["asset"] for v in m["variants"])
            ),
            "bound native geometry",
        )
        geom = pack.json(mesh["geometry"])
        _need(geom["source"] == mesh["source"], "geometry source mismatch")
        box = _vector(geom, "bounds", 6)
        _need(all(box[i] <= box[i + 3] for i in range(3)), "inverted model bounds")
        bounds.append(box)
    radius = scale * sum(max(b[i + 3] for b in bounds) - min(b[i] for b in bounds) for i in range(3)) / 6
    _need(radius > 0, "empty native model bounds")
    return radius


def _attributes(pack):
    code = _table(pack, "ItemUpgrade.lua", "inertLua")
    _need(code["interpreted"] is False, "expected inert upgrade declarations")
    values = {}
    for decl in code["declarations"]:
        if (decl["kind"], decl["name"]) != ("call-site", "AddAttribute"):
            continue
        i = decl["token"]
        seq = code["tokens"][i : i + 12]
        _need(
            len(seq) == 12
            and seq[:2] == ["AddAttribute", "("]
            and seq[3::2] == [",", ",", ",", ",", ")"]
            and all(re.fullmatch(r"[0-9]{1,9}", v) for v in seq[2::2]),
            "nonliteral AddAttribute",
        )
        level, _, damage, defense, _ = map(int, seq[2::2])
        _need(level not in values and level > 0, "duplicate/invalid enchant level")
        values[level] = damage, defense
    _need(values and sorted(values) == list(range(1, len(values) + 1)), "incomplete attribute factors")
    return values


def _rules(data, ident):
    block = _one((b for b in data["blocks"] if b["owner"] == ident), "mover rules block")
    owner = ident["symbol"]
    _need(not any(r.get("owner") == owner for r in data["malformedBlocks"]), "malformed mover rules")
    tokens = data["tokens"]
    i = block["token"]
    _need(i > 0 and tokens[i - 1 : i + 1] == [owner, "{"], "mover rules token/provenance mismatch")
    depth, scan, berserk = 1, None, None
    while depth:
        i += 1
        _need(i < len(tokens), "unterminated mover rules")
        t = tokens[i]
        if depth == 1 and t == "m_nAttackFirstRange":
            _need(
                scan is None
                and i + 3 < len(tokens)
                and tokens[i + 1] == "="
                and tokens[i + 3] == ";"
                and re.fullmatch(r"[0-9]{1,2}", tokens[i + 2]),
                "nonliteral/duplicate scan range",
            )
            scan = _integer(int(tokens[i + 2]), 1, 10, "attack-first range")
        # AICMD_BERSERK: the HP percent at or under which the NPC's damage takes the multiplier (ProjectLux.cpp:338-342)
        if depth > 1 and t == "berserk":
            _need(berserk is None and i + 2 < len(tokens) and re.fullmatch(r"[0-9]{1,3}", tokens[i + 1])
                  and re.fullmatch(r"[0-9]+(\.[0-9]+)?", tokens[i + 2]), "nonliteral/duplicate berserk")
            berserk = _integer(int(tokens[i + 1]), 1, 100, "berserk HP percent"), float(tokens[i + 2])
            _need(0 < berserk[1] < 20, "berserk damage multiplier out of range")
        depth += (t == "{") - (t == "}")
    berserk = berserk or (0, 1.0)
    golds = [r["fields"] for r in data["records"] if r["blockPath"] == [owner] and r["op"] == "DropGold"]
    _need(len(golds) <= 1, "more than one native gold interval")
    # a block with no DropGold row, MI_BABARI's, gives the generator no gold row at all (Project.cpp:2807-2871)
    if not golds:
        return scan if scan is not None else 10, None, None, berserk
    gold = golds[0]
    _need(_count(gold["min"]) <= _count(gold["max"]), "reversed gold endpoints")
    return scan if scan is not None else 10, gold["min"], gold["max"], berserk


def _regions(pack, selection, ot_region, begin, revival, safety):
    cat = pack.catalog("worlds")
    entry = cat["registry"][str(_uint(selection["world_id"]))]
    _need(
        entry["id"] == selection["world_id"]
        and entry["symbol"] == "WI_WORLD_MADRIGAL"
        and selection.get("world_key", entry["worldKey"]) == entry["worldKey"],
        "play requires registered Madrigal",
    )
    world = _one((w for w in cat["worlds"] if w["key"] == entry["worldKey"]), "world descriptor")
    span = CELLS * _integer(world["descriptor"]["mpu"], 1, 256, "MPU")
    tiles = {tuple(t["tile"]) for t in world["tiles"] if t.get("asset") and selected_tile(selection, t["tile"])}
    side = world["sidecars"][".rgn"]
    rows = pack.json(side["asset"])
    _need(len(rows) == side["count"], "region count mismatch")
    marks = [r for r in rows if r["kind"] == "region" and r["type_id"] == ot_region]
    start = _one((r for r in marks if r["index"] == begin), "Madrigal RI_BEGIN")
    # worldmng.cpp:515-524,627-657 separates key points from rects and scans both in file order.
    normal = [r for r in marks if r["index"] == revival and r["requirements"]["chao_key"] == 0]
    points = [r for r in normal if r["target_key"] == 0]
    lodestar = _one((r for r in points if r["region_key"] == "flaris"), "normal Flaris revival destination")

    def position(row):
        x, y, z = _vector(row, "position", 3)
        p = _vector(row, "position_gltf", 3)
        _need(p == (x, y, -z), "incorrectly reflected RGN position")
        return p

    def rect(row):
        left, top, right, bottom = _vector(row, "rect", 4)
        _need(left < right and top < bottom, "degenerate region rectangle")
        return dict(xmin=left, zmin=-bottom, xmax=right, zmax=-top)

    point_rows = [dict(zip(("x", "y", "z"), position(r))) for r in points]
    keyed = {}
    for r, p in zip(points, point_rows):
        keyed.setdefault(r["region_key"], p)  # worldmng.cpp:615-624 takes the first matching key.
    revival_rects = []
    for r in normal:
        if r["target_key"]:
            _need(r["region_key"] in keyed, "revival rectangle has no destination")
            revival_rects.append({**rect(r), **keyed[r["region_key"]]})
    # AIMonster.cpp:1610-1615 checks the target's RA_SAFETY bit (define.h:140).
    safety_rects = [rect(r) for r in marks if _uint(r["attributes"]) & safety]

    anchors = [position(r) for r in (start, lodestar)]
    _need(
        all((floor(x / span), floor(-z / span)) in tiles for x, _, z in anchors),
        "start/revival outside prepared terrain",
    )

    def group(key, item=False):
        candidates = []
        for r in rows:
            if r["kind"] != "respawn" or r["modelKey"] != key:
                continue
            _need((r["type_id"], r["index"]) == typed_key(key), "RGN modelKey disagrees with native id")
            p = position(r)
            l, t, h, b = (_count(n) for n in r["rect"])
            _need(l < h and t < b, "unsupported degenerate spawn rectangle")
            if (floor(p[0] / span), floor(-p[2] / span)) not in tiles:
                continue
            if not (l <= p[0] < h and t <= -p[2] < b):
                continue
            if any(
                (x, z) not in tiles
                for x in range(l // span, (h - 1) // span + 1)
                for z in range(t // span, (b - 1) // span + 1)
            ):
                continue
            if (
                r["ai_state"],
                r["patrol_index"],
                r["patrol_cycle"],
                r["day_min"],
                r["day_max"],
                r["hour_min"],
                r["hour_max"],
            ) != (2, -1, 0, 1, 30, 1, 24):
                continue
            dist = (p[0] - anchors[0][0]) ** 2 + (p[2] - anchors[0][2]) ** 2
            candidates.append((dist, len(candidates), r, p, (l, -b, h, -t)))
        _need(candidates, f"no complete ordinary ground spawn group for {key} in prepared tiles")
        _, _, r, p, rect = min(candidates)
        count = _integer(r["count"], 1, 4096, "spawn count")
        if item:
            _need(len(candidates) == 1, f"{key} has more than one region row in the prepared tiles")
            # m_nItemMin + xRandom(m_nItemMax - m_nItemMin + 1) of the item each spawn (Respawn.cpp:516)
            low = _integer(r["item_min"], 1, 32767, "item spawn minimum")
            # m_nGMIndex is the row's place in the region vector (CRespawner::Add, Respawn.cpp:237-244), and only index 0
            # takes Madrigal's rates (:452-475); rows CWorld::ReadRespawn drops before Add (WorldFile.cpp:609-626,
            # 758-769) would only move a later row nearer 0, so any earlier row in the file keeps it unrated unless all of
            # them are dropped
            first = next(x for x in rows if x["kind"] == "respawn") is r
            extra = dict(item_min=low, item_max=_integer(r["item_max"], low, 32767, "item spawn maximum"), rated=int(first))
        else:
            extra = dict(attack_count=_integer(r["attack_count"], 0, count, "active allocation"), angle=_num(r["angle"]))
        return dict(
            count=count,
            rgn_time=_integer(r["time"], 1, 32767, "raw RGN interval"),
            **extra,
            **dict(zip(("x", "y", "z"), p)),
            **dict(zip(("xmin", "zmin", "xmax", "zmax"), rect)),
        )

    return anchors, group, {"Revival": point_rows, "RevivalRect": revival_rects, "SafetyRect": safety_rects}


def _emit(rows, anchors):
    lines = []
    for label in SCHEMA:
        values = rows.get(label, [])
        types = {k: t for t, names in SCHEMA[label].items() for k in names.split()}
        typename, var = f"Ff{label}Spec", f"ff_{label.lower()}_spec"
        if label.endswith("Rect"):
            typename, var = f"Ff{label}", f"ff_{label[:-4].lower()}_rect"
        lines.append("typedef struct { " + " ".join(f"{t} {k};" for k, t in types.items()) + f" }} {typename};")
        items = []
        for fields in values:
            _need(fields.keys() == types.keys(), f"incomplete {label} spec")
            item = []
            for k, t in types.items():
                x = fields[k]
                if t == "const char *":
                    _need(isinstance(x, str) and x and "\0" not in x, "unbound string")
                    literal = _cstring(x)
                elif t == "long long":
                    literal = str(_integer(x, 0, 2**63 - 1, k)) + "LL"
                elif t == "unsigned":
                    literal = str(_uint(x)) + "u"
                elif t == "int":
                    literal = str(_count(x))
                else:
                    literal = _float(_num(x))
                item.append(f".{k}={literal}")
            items.append("{" + ",".join(item) + "}")
        if label == "Player":
            lines.append(f"static const {typename} {var} = {items[0]};")
        elif not items:
            # C has no empty array: a selection without such rows gets a null table of count 0
            lines.append(f"static const {typename} *const {var}s = ({typename} *)0;")
        else:
            lines.append(f"static const {typename} {var}s[] = {{\n" + ",\n".join(items) + "\n};")
        if label != "Player":
            lines.append(f"#define {var.upper()}_COUNT {len(items)}")
    lines.append("#define FF_SPAWN_POPULATION " + str(sum(r["count"] for r in rows["Spawn"])))
    for name, p in zip(("start", "revival"), anchors):
        lines.append(f"static const v3 ff_play_{name} = {{" + ",".join(map(_float, p)) + "};")
    return "\n".join(lines) + "\n"


def prepare_play(pack, selection):
    """Return the augmented cook selection and a private data-only C include."""
    result = deepcopy(selection)
    cfg = result["gameplay"]
    _need(
        isinstance(cfg, dict) and set(cfg) - {"items"} == {"movers", "sword", "knuckle"},
        "gameplay expects movers, sword and knuckle, and optional items",
    )
    ground_items = cfg.get("items", [])
    _need(
        isinstance(ground_items, list)
        and len(ground_items) <= 16
        and all(isinstance(s, str) and re.fullmatch(r"II_[A-Z0-9_]+", s) for s in ground_items)
        and len(set(ground_items)) == len(ground_items),
        "select up to 16 distinct native item symbols",
    )
    symbols = cfg["movers"]
    _need(
        isinstance(symbols, list)
        and 0 < len(symbols) <= 32
        and all(isinstance(s, str) and re.fullmatch(r"MI_[A-Z0-9_]+", s) for s in symbols)
        and len(set(symbols)) == len(symbols),
        "select 1..32 distinct native mover symbols",
    )
    defs = _table(pack, "define.h", "definitions")["symbols"]
    region_ids = _table(pack, "defineObj.h", "definitions")["symbols"]
    anchors, group, region_rows = _regions(pack, result, defs["OT_REGION"], region_ids["RI_BEGIN"],
                                            region_ids["RI_REVIVAL"], defs["RA_SAFETY"])
    result["focus_gltf"] = list(anchors[0])
    mover_sheet = _table(pack, "propMover.txt", "movers")
    item_sheet = _table(pack, "propItem.txt", "items")
    job_table = _table(pack, "propJob.inc", "jobs")
    job_names = _job_names(pack)
    skill_sheet = _table(pack, "propSkill.txt", "skills")
    ranks = _table(pack, "propSkillAdd.csv", "skillRanks")
    names = _table(pack, "propMover.txt.txt", "locale")["strings"]
    rules = _table(pack, "propMoverEx.inc", "moverRules")
    drops = pack.catalog("tables")["drops"]
    event_drops = _event_drops(pack, item_sheet)
    # m_anIndex[MAX_MONSTER_LEVEL] as CRandomOptItemGen::Arrange builds it (Project.cpp:4465-4515)
    option_index = drops["randomOptions"]["indexByLevel"]
    _need(len(option_index) == 160, "randomOptions.indexByLevel is not m_anIndex[MAX_MONSTER_LEVEL]")
    # m_adwExpDropLuck[122][11] (Project.cpp:3414-3426), row-major
    luck = drops["dropLuck"]["rows"]
    _need(len(luck) == 122 and all(len(r) == 11 for r in luck), "dropLuck is not m_adwExpDropLuck[122][11]")
    _need(all(v == 1.0 for k, v in drops["rates"].items() if k != "source"), "a drop rate other than 1.0 is not ported")
    _need(drops["probabilityDenominator"] == 3000000000, "drop probabilities are not out of xRandom(3000000000)")
    elements = _attributes(pack)
    models = pack.catalog("models")
    bindings = models["bindings"]
    player_key = result["player"]
    typ, player_id = typed_key(player_key)
    player = bindings[player_key]
    p, _, pid = _row(mover_sheet, "mover", player_id)
    _need(
        typ == defs["OT_MOVER"]
        and pid["symbol"] == player["symbol"]
        and player.get("modular")
        and player["symbol"] in ("MI_MALE", "MI_FEMALE")
        and (player["type"], player["index"]) == (typ, player_id),
        "player must be a registered native modular player",
    )
    parts = []
    for part in result.get("parts", ["Hair01", "Head01", "Upper", "Lower", "Hand", "Foot"]):
        owner, slot = (player_key, part) if isinstance(part, str) else (part["binding"], part["slot"])
        part_row = bindings[owner]["parts"][slot]
        _need(
            part_row["motionBinding"] == player_key and part_row["chrSource"] == player["chrSource"],
            "incompatible native player part",
        )
        parts.append(part_row)
    _need(parts, "select native player parts")
    rows = {label: [] for label in SCHEMA}
    rows.update(region_rows)
    rows["Luck"] = [{"chance": _uint(v)} for r in luck for v in r]
    rows["Player"].append(
        {
            "id": player_id,
            "speed": _num(p["fSpeed"]),
            "radius": _radius(pack, models, parts, _num(player["scale"])),
        }
    )
    clips = result.setdefault("model_motions", {})
    _need(isinstance(clips, dict), "model_motions must map keys to MTI lists")

    def add_clips(key, required):
        old = clips.get(key, [])
        _need(isinstance(old, list), "selected motions must be an array")
        all_clips = old + list(required)
        if key == player_key:
            _need(isinstance(result.get("motions", []), list), "player motions must be an array")
            all_clips = result.get("motions", []) + all_clips
        for token in all_clips:
            _motion(bindings[key], token)
        clips[key] = list(dict.fromkeys(all_clips))
        if key == player_key:
            result["motions"] = list(clips[key])

    for n, symbol in enumerate(symbols):
        m, refs, mid = _row(mover_sheet, "mover", symbol)
        key = f"{typ}:{mid['id']}"
        binding = bindings[key]
        _need(
            binding["type"] == typ
            and binding["index"] == mid["id"]
            and binding["symbol"] == symbol
            and binding["status"] in ("ready", "incomplete")
            and binding["asset"]
            and binding["chrSource"]
            and binding["textureVariants"].get(str(binding["textureEx"])) == binding["asset"]
            and not binding.get("ambiguous"),
            f"incomplete native binding for {symbol}",
        )
        _need(
            (m["dwAI"], m["dwBelligerence"], m["bKillable"], m["bFlying"])
            in (("AII_MONSTER", "BELLI_MELEE2X", 1, 0), ("AII_MONSTER", "BELLI_MELEE", 1, 0)),
            f"{symbol}: unsupported AI or mover class",
        )
        spawn = group(key)
        _need(
            m["dwClass"] not in ("RANK_GUARD", "RANK_MATERIAL", "RANK_BOSS") and m["dwClass"],
            "unsupported spawn rank",
        )
        starter = symbol in {
            f"MI_{family}{tier}" for family in ("AIBATT", "MUSHPANG", "BURUDENG") for tier in (1, 2, 3)
        }
        spawn["seconds"] = int(spawn["rgn_time"] * (0.5 if starter else 0.7)) // 2
        rows["Spawn"].append(dict(spec=n, **spawn))
        item_id = _ref(m, refs, "dwAtk1", "item")
        item, _, iid = _row(item_sheet, "item", item_id)
        attack3, refs3, iid3 = _row(item_sheet, "item", _ref(m, refs, "dwAtk3", "item"))
        _need(iid3["symbol"] == m["dwAtk3"], "monster ATK3 item ID mismatch")
        # methods 1 and 2 send OBJMSG_ATK1, which plays MTI_ATK1 whatever the item (AIMonster.cpp:1293-1298,
        # ActionMoverMsg.cpp:665-667); the deathblow's DoAttackSP plays its item's dwUseMotion, MTI_ATK1 when it names
        # none (MoverSkill.cpp:3399-3407, ActionMoverMsg.cpp:711-728)
        use = _one((k for k in attack3 if k.startswith("dwUseMotion")), "item use motion")
        attack3_motion = attack3[use] or "MTI_ATK1"
        _need(
            not attack3[use] or _ref(attack3, refs3, use, "motionSlot") == _motion(binding, attack3_motion),
            f"{symbol}: ATK3 motion slot ID mismatch",
        )
        for token in ("MTI_ATK1", attack3_motion):
            _hit_motion(pack, binding, token)
        # the port's corpse lasts the default m_nDeadCnt, so no dwHoldingTime (ActionMoverMsg.cpp:974-984)
        _need(not _optional_count(m["dwHoldingTime"]), "unsupported monster holding time")
        _need(
            iid["symbol"] == m["dwAtk1"] and item["dwAttackRange"] == "AR_SHORT", "unsupported monster attack item"
        )
        scan, lo, hi, berserk = _rules(rules, mid)
        # m_DropItemGenerator (LoadPropMoverEx, Project.cpp:2807-2871): Maxitem, then its DropItem rows in file order;
        # DropGold heads every Flaris mover's list (propMoverEx.inc), so the gold roll comes first
        drop = drops["monsters"].get(str(mid["id"]))
        if drop is None:
            # no drop rows: nothing but LoadDropEvent's level-range rows ever drops
            _need(lo is None, f"{symbol}: gold without a drop table")
            drop = {"symbol": symbol, "gold": None, "maxItem": 0, "correctionValue": 0, "rank": m["dwClass"], "kinds": [],
                    "items": []}
        _need(
            drop["symbol"] == symbol and drop["gold"] == (None if lo is None else {"min": lo, "max": hi}),
            f"{symbol}: drop table does not match its rules block",
        )
        # GenRandomOptItem reads m_anIndex[nLevel] at the mover's level itself, clamped to 159 (Project.cpp:4525-4530):
        # it draws among that index + 1 options, none when it is -1
        random_opts = option_index[min(m["dwLevel"], 159)] + 1
        # m_DropKindGenerator in file order (Mover.cpp:7939-8072): each row's candidates are the GetMinIdx..GetMaxIdx
        # slice of its kind's rarity-sorted array (Project.cpp:4582-4640), a row with none is skipped without a draw
        for k, row in enumerate(r for r in drop["kinds"] if r["candidates"]):
            for c in row["candidates"]:
                _need(c["itemLevel"] >= 1, f"{symbol}: DropKind candidate {c['symbol']} has no item level")
                rows["MobKind"].append(
                    {
                        "spec": n,
                        "kind": k,
                        "item": _uint(c["id"]),
                        # m_adwExpDropLuck[dwItemLV > 120 ? 119 : dwItemLV - 1] (Mover.cpp:7985)
                        "luck": 119 if c["itemLevel"] > 120 else c["itemLevel"] - 1,
                        "option": int(c["kind1"] in ("IK1_WEAPON", "IK1_ARMOR")),
                    }
                )
        # LoadDropEvent appends each row to every mover whose level is in its range, after propMoverEx's own rows
        events = [
            {"count": e["number"], "item": {"id": e["id"]}, "probability": e["probability"], "kind": e["item"]["dwItemKind1"]}
            for e in event_drops
            if e["low"] <= m["dwLevel"] <= e["high"]
        ]
        for row in drop["items"] + events:
            _need(row["count"] == -1 or row["count"] >= 1, f"{symbol}: invalid drop count")
            # GenRandomOptItem draws for weapons and armour only (Project.cpp:4517-4523)
            kind = row.get("kind") or _row(item_sheet, "item", _uint(row["item"]["id"]))[0]["dwItemKind1"]
            rows["MobDrop"].append(
                {
                    "spec": n,
                    "item": _uint(row["item"]["id"]),
                    "probability": _uint(row["probability"]),
                    # dwNumber -1 drops one and is not counted toward Maxitem (Mover.cpp:7750-7752, 7834)
                    "count": 1 if row["count"] == -1 else row["count"],
                    "counted": int(row["count"] != -1),
                    "option": int(kind in ("IK1_WEAPON", "IK1_ARMOR")),
                }
            )
        level = _count(m["wElementAtk"])
        _integer(m["eElementType"], 0, 5, "element")
        npc = pc = 10000
        if m["eElementType"] != 0:
            if level:
                npc += elements[min(level, len(elements))][0]
            if level > 3:
                pc -= elements[min(level - 3, len(elements))][1]
        atk_min = _count(m["dwAtkMin"]) + _count(item["dwAbilityMin"])
        atk_max = _count(m["dwAtkMax"]) + _count(item["dwAbilityMax"])
        # MoverAttack.cpp:473-486 adds the chosen item's ability; MoverActEvent.cpp:1897-1898 selects ATK3.
        atk3_min = _count(m["dwAtkMin"]) + _count(attack3["dwAbilityMin"])
        atk3_max = _count(m["dwAtkMax"]) + _count(attack3["dwAbilityMax"])
        _need(
            atk_min <= atk_max
            and atk3_min <= atk3_max
            and m["dwLevel"]
            and m["dwAddHp"]
            and m["fSpeed"] > 0
            and m["dwReAttackDelay"] >= 1000,
            "invalid ordinary combat stats",
        )
        scale = _num(binding["scale"])
        rows["Mob"].append(
            {
                "id": mid["id"],
                "item_id": item_id,
                "model_key": key,
                "name": names[m["szName"]],
                "attack3_motion": attack3_motion,
                "level": m["dwLevel"],
                "hp": m["dwAddHp"],
                "str": m["dwStr"],
                "sta": m["dwSta"],
                "dex": m["dwDex"],
                "hr": m["dwHR"],
                "er": m["dwER"],
                "armor": m["dwNaturealArmor"],
                "atk_min": atk_min,
                "atk_max": atk_max,
                "atk3_min": atk3_min,
                "atk3_max": atk3_max,
                "reattack_ms": m["dwReAttackDelay"],
                "xp": m["dwExpValue"],
                "scan": scan,
                # GetDamageMultiplier's berserk factor (MoverAttack.cpp:903-907); 0 percent is none
                "berserk_hp": berserk[0],
                "berserk_mul": berserk[1],
                # CreateObj halves an AII_MONSTER's fSpeed once (CreateObj.cpp:637-652); metres a 16 ms step
                "speed": _num(m["fSpeed"]) / 2,
                "radius": _radius(pack, models, [binding], scale),
                "scale": scale,
                "attack_range": 2.0,
                "flying": m["bFlying"],
                "npc_atk_bp": npc,
                "pc_def_bp": npc,
                "pc_atk_bp": pc,
                "npc_def_bp": pc,
                "gold_row": int(lo is not None),
                "gold_min": lo or 0,
                "gold_max": hi or 0,
                "max_item": _count(drop["maxItem"]),
                "random_opts": random_opts,
                "correction": drop["correctionValue"],
                # bJJim: nobody owns a RANK_SUPER or a MI_DEMIAN5/KEAKOON5/MUFFRIN5 drop (Mover.cpp:7797-7802, 7898-7902, 8027-8032)
                "unowned": int(drop["rank"] == "RANK_SUPER" or symbol in ("MI_DEMIAN5", "MI_KEAKOON5", "MI_MUFFRIN5")),
                # a RANK_SUPER mover stops after its first DropKind drop (Mover.cpp:8068-8072)
                "kind_once": int(drop["rank"] == "RANK_SUPER"),
                # CanFlyByAttack: a walking mover outside RANK_SUPER, RANK_MATERIAL and RANK_MIDBOSS (MoverAttack.cpp:141-154)
                "fly_by_attack": int(m["dwClass"] not in ("RANK_SUPER", "RANK_MATERIAL", "RANK_MIDBOSS")),
                # GetAtkMethod_Near's first-method share: BELLI_MELEE2X 60, BELLI_MELEE 80 (AIMonster.cpp:1207-1218)
                "near_split": 60 if m["dwBelligerence"] == "BELLI_MELEE2X" else 80,
            }
        )
        add_clips(key, (*MOB_MOTIONS, attack3_motion))

    # an OT_ITEM respawn row of the region file is a CItem the respawner lays on the ground (Respawn.cpp:512-528); a
    # region row's m_uTime is halved on load (CRespawner::Add, Respawn.cpp:241), and only a mover's is also scaled
    # (WorldFile.cpp:609-643)
    for symbol in ground_items:
        _, _, ident = _row(item_sheet, "item", symbol)
        spawn = group(f"{defs['OT_ITEM']}:{_uint(ident['id'])}", item=True)
        rows["ItemSpawn"].append(dict(item=_uint(ident["id"]), seconds=spawn["rgn_time"] // 2, **spawn))

    add_clips(player_key, PLAYER_MOTIONS)
    # one melee skill of a job: its propSkill row, its rank rows and its use motion (MoverAttack.cpp:1459-1539)
    def add_skill(job, j, slot, kind, weapon, skill, region):
        s, srefs, sid = _row(skill_sheet, "skill", skill)
        _need(
            s["dwItemJob"] == job
            and _ref(s, srefs, "dwItemJob", "job") == j["job"]["id"]
            and (
                s["dwExeTarget"],
                s["dwUseChance"],
                s["dwSpellRegion"],
                s["dwReferStat1"],
                s["dwReferTarget1"],
                s["dwReferStat2"],
                s["dwAttackRange"],
            )
            == ("EXT_MELEEATK", "WUI_TARGETINGOBJ", region, "DST_STR", "RT_ATTACK", None, "AR_SHORT"),
            "unsupported native skill formula",
        )
        _need(slot != "knuckle" or s["dwLinkKind"] == kind, "skill weapon mismatch")
        _need(
            _count(weapon["dwLimitLevel1"]) <= (1 if slot == "sword" else s["dwReqDisLV"]),
            "weapon exceeds loadout equip level",
        )
        motion_field = _one((k for k in s if k.startswith("dwUseMotion")), "skill use motion")
        motion = s[motion_field]
        _need(
            _ref(s, srefs, motion_field, "motionSlot") == _motion(player, motion), "skill motion slot ID mismatch"
        )
        rank_key = _count(s["dwSubDefine"])
        rank, rrefs, rident = _row(ranks, "skillRank", rank_key + 5 if rank_key < 5 else rank_key)
        _need(
            rank["dwSkillLvl"] == 1
            and rank["dwName"] == skill
            and _ref(rank, rrefs, "dwName", "skill") == sid["id"],
            "rank does not belong to selected skill",
        )
        rows["Skill"].append(
            {
                "id": sid["id"],
                "motion": motion,
                "level": s["dwReqDisLV"],
                "rank": rank["dwSkillLvl"],
                "min": rank["dwAbilityMin"],
                "max": rank["dwAtkAbilityMax"],
                "fp": _optional_count(rank["dwRepFp"]),
                "mp": _optional_count(rank["dwReqMp"]),
                "cooldown_ms": _optional_count(rank["dwCooldown"]),
                "cast_ms": _optional_count(rank["dwCastingTime"]),
                "refer": s["dwReferValue1"],
                "range": _optional_count(rank["dwSkillRange"]),
                "reach": 2.0,
            }
        )
        _need(region == "SRO_DIRECT" or rows["Skill"][-1]["range"] > 0, "missing area skill radius")
        # every learned level's row (AddSkillProp by dwSubDefine and level, MoverAttack.cpp:1474): the rows after
        # the first that name the same skill at the next level
        level_row, ids = rank, {r["key"].get("id") for r in ranks["records"]}
        next_id = _uint(rident["id"])
        while True:
            rows["SkillRank"].append(
                {
                    "skill": sid["id"],
                    "rank": level_row["dwSkillLvl"],
                    "min": level_row["dwAbilityMin"],
                    "max": level_row["dwAtkAbilityMax"],
                    "fp": _optional_count(level_row["dwRepFp"]),
                    "mp": _optional_count(level_row["dwReqMp"]),
                }
            )
            next_id += 1
            if next_id not in ids:
                break
            level_row, _, _ = _row(ranks, "skillRank", next_id)
            if level_row["dwName"] != skill or level_row["dwSkillLvl"] != rows["SkillRank"][-1]["rank"] + 1:
                break
        # a learned level without its row would fall back to the first (combat.h): every level to ExpertMax is here
        learned = [r["rank"] for r in rows["SkillRank"] if r["skill"] == sid["id"]]
        _need(learned == list(range(1, _count(s["ExpertMax"]) + 1)), f"{skill}: rank rows short of ExpertMax")
        return motion

    vagrant = None
    # GetWeaponATK switches on dwWeaponType (MoverAttack.cpp:371-404); its values are defineAttribute.h's
    weapon_types = {}
    for (side, _), doc in pack.tables.items():
        if side == "server" and doc.get("category") == "definitions" and doc.get("status") == "parsed":
            for key, value in doc["data"].get("symbols", {}).items():
                if key.startswith("WT_"):
                    weapon_types.setdefault(key, value)
    factors = ("sword", "axe", "staff", "stick", "knuckle", "wand", "yoyo")
    for job, slot, kind, offset, skill, region, wtype in (
        ("JOB_VAGRANT", "sword", "IK3_SWD", 200, "SI_VAG_ONE_CLEANHIT", "SRO_DIRECT", "WT_MELEE_SWD"),
        ("JOB_ASSIST", "knuckle", "IK3_KNUCKLEHAMMER", 700, "SI_ASS_KNU_BURSTCRACK", "SRO_REGION", "WT_MELEE_KNUCKLE"),
    ):
        jrow = _one((r for r in job_table["records"] if r[0].get("symbol") == job), job)
        j = dict(zip(job_table["columns"], jrow, strict=True))
        weapon, wrefs, wid = _row(item_sheet, "item", cfg[slot])
        _need(
            j["job"]["domain"] == "job"
            and _ref(weapon, wrefs, "dwItemJob", "job") == j["job"]["id"]
            and weapon["dwItemJob"] == job
            and weapon["dwItemKind3"] == kind
            and weapon["dwAttackRange"] == "AR_SHORT"
            and weapon["eItemType"] == "_NONE"
            and (slot != "sword" or weapon["dwHanded"] == "HD_ONE")
            and weapon["dwWeaponType"] == wtype
            and wtype in weapon_types,
            "incompatible player weapon",
        )
        # CMover::SetMotion moves MTI_ATK1..MTI_ATK4 to the weapon's combat slots (Mover.cpp:4864-4898)
        combo = [
            _one(
                (k for k, v in player["motions"].items() if v["id"] == _motion(player, f"MTI_ATK{n}") + offset),
                f"{job} combat attack {n} slot",
            )
            for n in range(1, 5)
        ]
        attack = combo[0]
        rows["Job"].append(
            {
                "id": j["job"]["id"],
                "symbol": job,
                "name": _one((job_names[k] for k in [job] if k in job_names), f"{job} name"),
                "item_id": wid["id"],
                "hp": j["hp"],
                "mp": j["mp"],
                "fp": j["fp"],
                "defense": j["defense"],
                "block": j["block"],
                "critical": j["critical"],
                **{k: j[k] for k in factors},
                "reach": 0.0,
                "atk_min": weapon["dwAbilityMin"],
                "atk_max": weapon["dwAbilityMax"],
                "speed": j["attackSpeed"],
                "weapon_speed": weapon["dwAttackSpeed"],
                "hp_recovery": j["recoverHP"],
                "mp_recovery": j["recoverMP"],
                "fp_recovery": j["recoverFP"],
                "add_skill_min": _optional_count(weapon["dwAddSkillMin"]),
                "add_skill_max": _optional_count(weapon["dwAddSkillMax"]),
                "weapon_type": _count(weapon_types[wtype]),
                "attack_motion": attack,
                "attack2_motion": combo[1],
                "attack3_motion": combo[2],
                "attack4_motion": combo[3],
            }
        )
        # every weapon of this kind the job wields with the same factor, speed, range and skill bonus resolves as this
        # row (GetWeaponATK, GetAttackSpeed, GetMeleeSkillPower: MoverAttack.cpp:371-380, 156-189, 1514-1518)
        same = ("dwItemJob", "dwItemKind3", "dwAttackRange", "eItemType", "dwHanded", "dwAttackSpeed", "dwAddSkillMin",
                "dwAddSkillMax", "dwWeaponType")
        # dwItemJob only gates who wears it (IsInteriorityJob): a Mercenary's sword swings as the Vagrant's
        jobs = {job, "JOB_MERCENARY"} if slot == "sword" else {job}
        for record in item_sheet["records"]:
            other = dict(zip(item_sheet["columns"], record["values"], strict=True))
            if other["dwItemJob"] in jobs and all(other[k] == weapon[k] for k in same if k != "dwItemJob"):
                rows["Hand"].append({"job": len(rows["Job"]) - 1, "item": _uint(record["key"]["id"])})
        motion = add_skill(job, j, slot, kind, weapon, skill, region)
        add_clips(player_key, [*combo, motion])
        vagrant = vagrant or (job, j, slot, kind, weapon)
    # the other first jobs' factors over the Vagrant's sword row: GetWeaponATK takes its constants from the weapon type
    # and only its factor from the job (MoverAttack.cpp:371-375), and the job changes every other propJob column
    for symbol in ("JOB_MERCENARY", "JOB_MAGICIAN", "JOB_ACROBAT"):
        mrow = _one((r for r in job_table["records"] if r[0].get("symbol") == symbol), symbol)
        m = dict(zip(job_table["columns"], mrow, strict=True))
        _need(m["job"]["domain"] == "job", f"{symbol} is not a job row")
        rows["Job"].append(
            {
                **rows["Job"][0],
                "id": m["job"]["id"],
                "symbol": symbol,
                "name": _one((job_names[k] for k in [symbol] if k in job_names), f"{symbol} name"),
                **{k: m[k] for k in ("hp", "mp", "fp", "defense", "block", "critical")},
                **{k: m[k] for k in factors},
                "speed": m["attackSpeed"],
                "hp_recovery": m["recoverHP"],
                "mp_recovery": m["recoverMP"],
                "fp_recovery": m["recoverFP"],
            }
        )
    # the Vagrant's other job skills after the jobs' first, so ff_skill_specs keeps its first two rows
    for skill in ("SI_VAG_ONE_BRANDISH", "SI_VAG_ONE_OVERCUTTER"):
        add_clips(player_key, [add_skill(*vagrant, skill, "SRO_DIRECT")])
    # the Mercenary's sword chain on the Vagrant's sword row, which a Mercenary swings as its own (call-path spec 09)
    _, _, vslot, vkind, vweapon = vagrant
    mrow = _one((r for r in job_table["records"] if r[0].get("symbol") == "JOB_MERCENARY"), "JOB_MERCENARY")
    merc = dict(zip(job_table["columns"], mrow, strict=True))
    for skill in ("SI_MER_ONE_SPLMASH", "SI_MER_ONE_KEENWHEEL", "SI_MER_ONE_BLINDSIDE"):
        add_clips(player_key, [add_skill("JOB_MERCENARY", merc, vslot, vkind, vweapon, skill, "SRO_DIRECT")])
    # the first jobs' buffs and heal: a KT_MAGIC raises the arm on dwUseMotion, holds the cast on the next motion and
    # lets go on the one after (OBJMSG_MAGICCASTING, ActionMoverMsg.cpp:775-811; ActionMoverState.cpp:686-713); a
    # KT_SKILL plays dwUseMotion alone (MoverSkill.cpp:769, 827-828)
    for skill in CAST_SKILLS:
        s, srefs, sid = _row(skill_sheet, "skill", skill)
        motion_field = _one((k for k in s if k.startswith("dwUseMotion")), "skill use motion")
        base = _motion(player, s[motion_field])
        _need(_ref(s, srefs, motion_field, "motionSlot") == base, "skill motion slot ID mismatch")
        steps = 3 if s["dwSkillType"] == "KT_MAGIC" else 1
        tokens = [_one((k for k, v in player["motions"].items() if v["id"] == base + n), f"{skill} motion {n}")
                  for n in range(steps)]
        add_clips(player_key, tokens)
        tokens += [tokens[0]] * (3 - steps)
        rows["SkillCast"].append({"id": sid["id"], "motion": tokens[0], "loop": tokens[1], "fire": tokens[2]})
    exp = _table(pack, "expTable.inc", "experience")
    _need(
        exp["levelColumns"] == ["entryExp", "pxp", "statPoints", "limitExp"]
        and len(exp["levels"]) > 2
        and exp["levels"][:1] == [[0, 0, 0, 0]],
        "incomplete native XP table",
    )
    for index, (xp, _, points, cap) in enumerate(exp["levels"]):
        _need(index < 2 or xp > 0, "empty destination XP")
        rows["Level"].append({"xp": xp, "points": points, "cap": cap})
    # expParty (expTable.inc, Project.cpp:3385-3396): Exp and Point pairs, indexed by the party's level
    tokens = exp.get("tokens", [])
    _need(tokens.count("expParty") == 1, "missing native party XP table")
    at = tokens.index("expParty")
    _need(tokens[at + 1] == "{" and "}" in tokens[at + 2 :], "malformed native party XP table")
    pairs = tokens[at + 2 : tokens.index("}", at + 2)]
    # the runtime reads rows 1-9, a regular party's levels below MAX_PARTYLEVEL 10 (ProjectCmn.h:28)
    _need(len(pairs) >= 2 * 10 and len(pairs) % 2 == 0, "incomplete native party XP table")
    for i in range(0, len(pairs), 2):
        rows["PartyLevel"].append({"exp": _count(int(pairs[i])), "point": _count(int(pairs[i + 1]))})
    return result, _emit(rows, anchors)
