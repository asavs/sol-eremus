from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.flyff.build_data import prepare_build
from tools.flyff.play_data import SCHEMA, _emit


ROOT = Path(__file__).resolve().parents[3]
SKILL_COLUMNS = ["dwItemKind1", "dwItemKind2", "dwItemJob", "dwReqDisLV", "ExpertMax", "dwExpertLV", "dwSubDefine",
                 "dwReSkill1", "dwReSkillLevel1", "dwReSkill2", "dwReSkillLevel2", "szName", "dwComboStyle", "dwHanded"]
RANK_COLUMNS = ["dwName", "dwSkillLvl", "dwDestParam1", "dwDestParam2", "nAdjParamVal1", "nAdjParamVal2"]
BUFFS = [("SI_ASS_HEAL_PATIENCE", 46, "DST_HP_MAX", 80), ("SI_ASS_CHEER_QUICKSTEP", 114, "DST_SPEED", 16),
         ("SI_ASS_CHEER_HASTE", 20, "DST_ATTACKSPEED", 240), ("SI_ASS_CHEER_CATSREFLEX", 115, "DST_BLOCK_MELEE", 4),
         ("SI_ASS_CHEER_CANNONBALL", 50, "DST_DEX", 7), ("SI_ASS_CHEER_MENTALSIGN", 52, "DST_INT", 7),
         ("SI_ASS_CHEER_HEAPUP", 49, "DST_STA", 14), ("SI_ASS_CHEER_BEEFUP", 53, "DST_STR", 7),
         ("SI_ASS_CHEER_ACCURACY", 116, "DST_ADJ_HITRATE", 7)]


class BuildPack:
    """The few parsed tables prepare_build reads, authored with the reference values the scenarios check."""

    def __init__(self):
        skills, ranks, names = [], [], {"IDS_PROPSKILL_TXT_000300": "Haste (Event)", "IDS_PROPSKILL_TXT_000049": "Heap Up"}

        def skill(symbol, ident, kind, job, req, prev=None, sub=0, ref=None, combo=None):
            skills.append({"key": {"domain": "skill", "id": ident, "symbol": symbol},
                           "values": [kind, job, job, req, 10 if kind == "JTYPE_BASE" else 20, 1, sub,
                                      prev, 3 if prev else None, None, None, f"IDS_PROPSKILL_TXT_{ident:06d}", combo,
                                      "HD_ONE" if combo else None],
                           "references": {"dwSubDefine": {"domain": "skillRank", "id": ref}} if ref else {}})
            names.setdefault(f"IDS_PROPSKILL_TXT_{ident:06d}", symbol.split("_")[-1].title())

        skill("SI_VAG_ONE_CLEANHIT", 1, "JTYPE_BASE", "JOB_VAGRANT", 3, combo="CT_STEP")
        skill("SI_VAG_ONE_BRANDISH", 2, "JTYPE_BASE", "JOB_VAGRANT", 5, "SI_VAG_ONE_CLEANHIT", combo="CT_CIRCLE")
        skill("SI_VAG_ONE_OVERCUTTER", 3, "JTYPE_BASE", "JOB_VAGRANT", 10, "SI_VAG_ONE_BRANDISH", combo="CT_FINISH")
        skill("SI_GEN_EVE_HASTE", 300, "JTYPE_BASE", "JOB_VAGRANT", None, sub=2000)
        skill("SI_GEN_FLASH", 301, "JTYPE_COMMON", "JOB_VAGRANT", None)
        skill("SI_GEN_EVE_HEAPUP", 302, "JTYPE_COMMON", "JOB_VAGRANT", None, sub="SA_EVE_HEAPUP_LV01", ref=2100)
        ranks.append({"key": {"domain": "skillRank", "id": 2001}, "values": ["SI_GEN_EVE_HASTE", 2, "DST_ATTACKSPEED",
                                                                            None, 300, None]})
        ranks.append({"key": {"domain": "skillRank", "id": 2100}, "values": ["SI_GEN_EVE_HEAPUP", 1, "DST_STA",
                                                                            None, 10, None]})
        tokens = ["MaFl_Helper", "{", "setting", "{", "AddMenu", "(", "MMI_NPC_BUFF", ")", ";",
                  "SetBuffSkill", "(", "SI_GEN_EVE_HASTE", ",", "2", ",", "1", ",", "30", ",", "3600000", ")", ";",
                  "SetBuffSkill", "(", "SI_GEN_EVE_HEAPUP", ",", "1", ",", "1", ",", "30", ",", "3600000", ")", ";",
                  "}", "}"]
        tokens += ["MaFl_Helper_ver12", "{", "setting", "{", "AddMenu", "(", "MMI_NPC_BUFF", ")", ";"]
        for n, (symbol, ident, dst, adj) in enumerate(BUFFS):
            skill(symbol, ident, "JTYPE_EXPERT", "JOB_ASSIST", 20, sub=1000 + 20 * n)
            ranks.append({"key": {"domain": "skillRank", "id": 1000 + 20 * n + 6},
                          "values": [symbol, 7, dst, None, adj, None]})
            tokens += ["SetBuffSkill", "(", symbol, ",", "7", ",", "1", ",", "60", ",", "3600000", ")", ";"]
        tokens += ["}", "}"]

        def table(category, data):
            return {"category": category, "status": "parsed", "data": data}

        self.tables = {
            ("server", "Constant.inc"): table("constants", {"tokens": ["lang", "{", "dwVagSP", "=", "1", "dwExpertSP",
                                                                       "=", "2", "dwProSP", "=", "3", "}"]}),
            ("server", "propSkill.txt"): table("skills", {"columns": SKILL_COLUMNS, "records": skills}),
            ("server", "propSkillAdd.csv"): table("skillRanks", {"columns": RANK_COLUMNS, "records": ranks}),
            ("server", "character.inc"): table("characters", {"tokens": tokens}),
            ("client", "defineNeuz.h"): table("definitions", {"symbols": {"MMI_NPC_BUFF": 74}}),
            ("server", "defineItemkind.h"): table("definitions", {"symbols": {"HD_ONE": 1, "HD_TWO": 2}}),
            ("server", "propSkill.txt.txt"): table("locale", {"strings": names}),
            ("client", "defineText.h"): table("definitions", {"symbols": {"TID_GAME_NPCBUFF_LEVELLIMIT": 3573,
                                                                          "TID_GAME_NPCBUFF_FAILED": 3500,
                                                                          "TID_GAME_REQFP": 615,
                                                                          "TID_GAME_BLOCKTARGETING": 2069,
                                                                          "TID_RESKILLPOINT_ERROR": 3001,
                                                                          "TID_PK_BLINK_LIMIT": 1606,
                                                                          "TID_GAME_LIMITHP": 1601,
                                                                          "TID_GAME_LIMITMP": 1602,
                                                                          "TID_GAME_LIMITFP": 1603,
                                                                          "TID_GAME_WRONGITEM": 245,
                                                                          "TID_PK_FLIGHT_NOUSE": 2498,
                                                                          "TID_GAME_USINGNOTLEVEL": 1151}}),
            ("client", "textClient.inc"): table("resourceDeclarations", {"tokens": [
                "TID_GAME_NPCBUFF_FAILED", "0xffffffff", "{", "IDS_TEXTCLIENT_INC_003500", "}",
                "TID_GAME_NPCBUFF_LEVELLIMIT", "0xffffffff", "{", "IDS_TEXTCLIENT_INC_003573", "}",
                "TID_GAME_REQFP", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_000169", "}",
                "TID_GAME_BLOCKTARGETING", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_002069", "}",
                "TID_RESKILLPOINT_ERROR", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_003001", "}",
                "TID_PK_BLINK_LIMIT", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_001606", "}",
                "TID_GAME_LIMITHP", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_001601", "}",
                "TID_GAME_LIMITMP", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_001602", "}",
                "TID_GAME_LIMITFP", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_001603", "}",
                "TID_GAME_WRONGITEM", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_000245", "}",
                "TID_PK_FLIGHT_NOUSE", "0xffffffff", "{", "IDS_TEXTCLIENT_INC_001113", "}",
                "TID_GAME_USINGNOTLEVEL", "0xffff0000", "{", "IDS_TEXTCLIENT_INC_001151", "}"]}),
            ("client", "textClient.txt.txt"): table("locale", {"strings": {
                "IDS_TEXTCLIENT_INC_003500": "You cannot use %s right now.",
                "IDS_TEXTCLIENT_INC_003573": "Only level %s~%s character can get buffs.",
                "IDS_TEXTCLIENT_INC_000169": "Not enough FP.",
                "IDS_TEXTCLIENT_INC_002069": "Blocked.",
                "IDS_TEXTCLIENT_INC_003001": "Skill points error.",
                "IDS_TEXTCLIENT_INC_001606": "Cannot be used while casting.",
                "IDS_TEXTCLIENT_INC_001601": "HP is near its limit.",
                "IDS_TEXTCLIENT_INC_001602": "MP is near its limit.",
                "IDS_TEXTCLIENT_INC_001603": "FP is near its limit.",
                "IDS_TEXTCLIENT_INC_000245": "Wrong item.",
                "IDS_TEXTCLIENT_INC_001113": "Unable to use while flying.",
                "IDS_TEXTCLIENT_INC_001151": "Your level is too low."}}),
        }


def authored(label, **fields):
    row = {key: ("fixture" if kind == "const char *" else 0)
           for kind, names in SCHEMA[label].items() for key in names.split()}
    row.update(fields)
    return row


class BuildDataTests(unittest.TestCase):
    def test_tables(self):
        inc = prepare_build(BuildPack())
        self.assertIn("FF_JOB_SKILL_COUNT = 3, FF_NPC_BUFF_COUNT = 11", inc)
        self.assertIn('{2u,"SI_VAG_ONE_BRANDISH",0,1,5,10,0,3,-1,0,2,"WIDC_CUSTOM3",1}', inc)
        self.assertIn('{3u,"SI_VAG_ONE_OVERCUTTER",0,1,10,10,1,3,-1,0,3,"WIDC_CUSTOM4",1}', inc)
        self.assertIn("enum { FF_COMBO_NONE, FF_COMBO_STEP, FF_COMBO_CIRCLE, FF_COMBO_FINISH, FF_COMBO_GENERAL };", inc)
        self.assertIn('{49u,"SI_ASS_CHEER_HEAPUP",7,1,60,1,20,3600000u,{FF_BDST_STA,-1},{14,0},{"DST_STA",0},'
                      '"MaFl_Helper_ver12",0u,"Heap Up"}', inc)
        self.assertIn('{300u,"SI_GEN_EVE_HASTE",2,1,30,1,10,3600000u,{FF_BDST_ATTACKSPEED,-1},{300,0},{"DST_ATTACKSPEED",0},'
                      '"MaFl_Helper",20u,"Haste (Event)"}', inc)
        self.assertIn('{302u,"SI_GEN_EVE_HEAPUP",1,1,30,1,20,3600000u,{FF_BDST_STA,-1},{10,0},{"DST_STA",0},'
                      '"MaFl_Helper",49u,"Heapup"}', inc)
        self.assertIn('ff_npc_buff_level_text = "Only level %~% character can get buffs.";', inc)
        self.assertIn('ff_npc_buff_failed_text = "You cannot use % right now.";', inc)
        self.assertIn("#define FF_MMI_NPC_BUFF 74u", inc)
        self.assertIn('ff_skill_reqfp_text = "Not enough FP.";', inc)
        self.assertIn('ff_skill_wrongitem_text = "Wrong item.";', inc)
        self.assertIn('ff_flight_nouse_text = "Unable to use while flying.";', inc)
        self.assertIn('ff_using_not_level_text = "Your level is too low.";', inc)
        self.assertNotIn('"SI_GEN_EVE_HASTE",0', inc)

    def test_missing_name_is_refused(self):
        pack = BuildPack()
        del pack.tables["server", "propSkill.txt.txt"]["data"]["strings"]["IDS_PROPSKILL_TXT_000049"]
        with self.assertRaises(ValueError):
            prepare_build(pack)

    def test_missing_rank_is_refused(self):
        pack = BuildPack()
        pack.tables["server", "propSkillAdd.csv"]["data"]["records"].pop()
        with self.assertRaises(ValueError):
            prepare_build(pack)


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and Kaigen math headers")
class BuildProbeTests(unittest.TestCase):
    def test_stats_skills_buffs(self):
        job = authored("Job", id=31, item_id=402, hp=.9, mp=.3, fp=.3, critical=1, sword=2, knuckle=2, reach=2,
                       atk_min=3, atk_max=7, attack_motion="fixture-swing")
        rows = dict(Mob=[authored("Mob", id=71, name="m", level=2, hp=100, reattack_ms=2000, speed=3, radius=.5,
                                  scale=1, attack_range=2)],
                    Spawn=[authored("Spawn", spec=0, count=1, seconds=2)],
                    Job=[job, dict(job, id=33, item_id=404)],
                    Skill=[authored("Skill", id=1, level=3, motion="fixture-skill", reach=2)],
                    SkillRank=[authored("SkillRank", skill=1, rank=1)],
                    Level=[authored("Level", xp=30 + i, cap=25, points=2) for i in range(61)],
                    Player=[authored("Player", id=55, radius=.5, speed=6)])
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/play.inc").write_text(_emit(rows, [(12, 0, -49), (14, 0, -53)]))
            (root / "private/build.inc").write_text(prepare_build(BuildPack()))
            for name in ("play_data.h", "combat.h", "play_sim.h", "player_motion.h", "build_rules.h", "stats.h", "skills.h", "buffs.h"):
                shutil.copyfile(ROOT / "src/flyff" / name, root / name)
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("build_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            subprocess.run([root / "probe"], check=True)
