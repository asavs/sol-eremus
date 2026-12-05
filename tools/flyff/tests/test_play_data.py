import copy
import shutil
import subprocess
import tempfile
import unittest
import weakref
from pathlib import Path

from tools.flyff import models
from tools.flyff.play_data import CAST_SKILLS, MOB_MOTIONS, MOTIONS, PLAYER_MOTIONS, prepare_play
from tools.flyff.tests import rig_fixture as rig
from tools.flyff.tests import smoke_pack as smoke


def ref(domain, symbol, ident):
    return {"domain": domain, "symbol": symbol, "id": ident}


def sheet(rows):
    columns = sorted({k for _, values, _ in rows for k in values})
    return {
        "columns": columns,
        "records": [
            {"key": key, "values": [values.get(k) for k in columns], "references": copy.deepcopy(refs)}
            for key, values, refs in rows
        ],
    }


class Authored:
    def __init__(self):
        self.tables, self.docs = {}, {}
        # each mob clip's MA_HIT key in seconds, None for a clip without one
        self.hits = {"out/MTI_ATK1": 0.45, "mob/MTI_ATK3": 0.25}
        self.clips = Path(tempfile.mkdtemp())
        weakref.finalize(self, shutil.rmtree, self.clips)

        def table(path, cat, data):
            self.tables["server", path] = {"category": cat, "status": "parsed", "data": data}

        t, player, mob = 47, 908, 931
        self.selection = {
            "world_id": 821,
            "tile": [0, 0],
            "tile_radius": 0,
            "focus_gltf": [2, 3, -4],
            "player": f"{t}:{player}",
            "parts": ["P"],
            "motions": ["MTI_AUTHORED"],
            "gameplay": {"movers": ["MI_AUTHORED"], "sword": "TEST_SWORD", "knuckle": "TEST_FIST"},
        }
        table("define.h", "definitions", {"symbols": {"OT_MOVER": t, "OT_REGION": 37, "RA_SAFETY": 128}})
        table("defineObj.h", "definitions", {"symbols": {"RI_BEGIN": 87, "RI_REVIVAL": 44}})
        table("defineAttribute.h", "definitions", {"symbols": {"WT_MELEE_SWD": 1, "WT_MELEE_KNUCKLE": 4}})
        world = {
            "key": "test",
            "tiles": [{"tile": [0, 0], "asset": "ground"}],
            "descriptor": {"mpu": 2},
            "sidecars": {".rgn": {"asset": "rgn", "count": 4}},
        }
        self.worlds = {
            "registry": {"821": {"id": 821, "symbol": "WI_WORLD_MADRIGAL", "worldKey": "test"}},
            "worlds": [world],
        }

        def pos(x, z):
            return {"position": [x, 7, z], "position_gltf": [x, 7, -z]}

        self.docs["rgn"] = [
            dict(
                kind="region",
                type_id=37,
                index=44,
                region_key="flaris",
                attributes=0,
                requirements={"chao_key": 1},
                target_key=0,
                **pos(4, 4),
            ),
            dict(kind="region", type_id=37, index=87, attributes=0, **pos(31, 41)),
            dict(
                kind="region",
                type_id=37,
                index=44,
                region_key="flaris",
                requirements={"chao_key": 0},
                attributes=0,
                target_key=0,
                **pos(42, 49),
            ),
            dict(
                kind="respawn",
                type_id=t,
                index=mob,
                modelKey=f"{t}:{mob}",
                rect=[60, 71, 87, 91],
                ai_state=2,
                patrol_index=-1,
                patrol_cycle=0,
                day_min=1,
                day_max=30,
                hour_min=1,
                hour_max=24,
                count=7,
                time=43,
                attack_count=2,
                angle=163,
                **pos(81, 83),
            ),
        ]
        self.models = {"bindings": {}, "meshes": {}}

        def binding(symbol, ident):
            key = f"{t}:{ident}"
            b = {
                "index": ident,
                "type": t,
                "symbol": symbol,
                "source": symbol + ".mesh",
                "chrSource": "bones",
                "asset": symbol,
                "scale": 1.25,
                "status": "ready",
                "textureEx": 0,
                "textureVariants": {"0": symbol},
                "motions": {
                    k: {"id": i + 502, "source": "clip/" + k, "asset": "out/" + k} for i, k in enumerate(MOB_MOTIONS)
                },
            }
            self.models["bindings"][key] = b
            self.models["meshes"]["client:" + b["source"]] = {
                "source": b["source"],
                "sourceRoot": "client",
                "geometry": symbol,
                "variants": [{"asset": symbol}],
            }
            self.docs[symbol] = {"source": b["source"], "bounds": [1, 2, 3, 4, 6, 8]}
            return b

        b = binding("MI_MALE", player)
        b.update(
            modular=True,
            parts={
                "P": {
                    "source": b["source"].lower(),
                    "asset": b["asset"],
                    "motionBinding": f"{t}:{player}",
                    "chrSource": b["chrSource"],
                }
            },
        )
        binding("MI_AUTHORED", mob)["motions"]["MTI_ATK3"] = {"id": 25, "source": "clip/mob3", "asset": "mob/MTI_ATK3"}
        pm = b["motions"]
        combo = [("MTI_ATK2", 601), ("MTI_ATK3", 602), ("MTI_ATK4", 603)]
        for token, ident in combo + [("MTI_BACK", 604), ("MTI_JUMP1", 605), ("MTI_JUMP2", 606), ("MTI_JUMP3", 607),
                                     ("MTI_JUMP4", 608)]:
            pm[token] = {"id": ident, "source": "clip/" + token, "asset": "out/" + token}
        for token, ident in [
            ("MTI_AUTHORED", 9021),
            ("MTI_TEST_SW", pm["MTI_ATK1"]["id"] + 200),
            ("MTI_TEST_KN", pm["MTI_ATK1"]["id"] + 700),
            *((f"MTI_TEST_SW{n}", i + 200) for n, (_, i) in enumerate(combo, 2)),
            *((f"MTI_TEST_KN{n}", i + 700) for n, (_, i) in enumerate(combo, 2)),
        ]:
            pm[token] = {"id": ident, "source": "clip/" + token, "asset": "out/" + token}
        item = ref("item", "TEST_VIRTUAL", 729)
        deathblow = ref("item", "TEST_DEATHBLOW", 734)
        monster = ref("mover", "MI_AUTHORED", mob)
        table(
            "propMover.txt",
            "movers",
            sheet(
                [
                    (ref("mover", "MI_MALE", player), {"fSpeed": 0.123}, {}),
                    (
                        monster,
                        {
                            "dwAI": "AII_MONSTER",
                            "dwBelligerence": "BELLI_MELEE2X",
                            "dwClass": "RANK_LOW",
                            "bKillable": 1,
                            "bFlying": 0,
                            "dwAtk1": item["symbol"],
                            "dwAtk3": deathblow["symbol"],
                            "dwHoldingTime": None,
                            "wElementAtk": 1,
                            "eElementType": 5,
                            "dwAtkMin": 23,
                            "dwAtkMax": 35,
                            "dwLevel": 6,
                            "dwAddHp": 190,
                            "dwReAttackDelay": 3701,
                            "dwStr": 27,
                            "dwSta": 31,
                            "dwDex": 37,
                            "dwHR": 41,
                            "dwER": 53,
                            "dwNaturealArmor": 47,
                            "dwExpValue": 79,
                            "fSpeed": 0.23,
                            "szName": "TEST_NAME",
                        },
                        {"dwAtk1": item, "dwAtk3": deathblow},
                    ),
                ]
            ),
        )
        table("propMover.txt.txt", "locale", {"strings": {"TEST_NAME": 'Spoke "runner"'}})
        table("etc.txt.txt", "locale", {"strings": {"IDS_J0": "Wanderer", "IDS_J1": "Sellsword", "IDS_J2": "Tumbler", "IDS_J3": "Helper", "IDS_J4": "Caster"}})
        table("etc.inc", "miscGameplayGroups", {"records": [
            {"values": ["job"]},
            {"values": ["JOB_VAGRANT", "IDS_J0", "JOB_VAGRANT", "JTYPE_BASE"]},
            {"values": ["JOB_MERCENARY", "IDS_J1", "JOB_VAGRANT", "JTYPE_EXPERT"]},
            {"values": ["JOB_ASSIST", "IDS_J3", "JOB_VAGRANT", "JTYPE_EXPERT"]},
            {"values": ["JOB_ACROBAT", "IDS_J2", "JOB_VAGRANT", "JTYPE_EXPERT"]},
            {"values": ["JOB_MAGICIAN", "IDS_J4", "JOB_VAGRANT", "JTYPE_EXPERT"]},
        ]})
        table(
            "propMoverEx.inc",
            "moverRules",
            {
                "blocks": [{"owner": monster, "token": 1}],
                "malformedBlocks": [],
                "tokens": ["MI_AUTHORED", "{", "m_nAttackFirstRange", "=", "7", ";", "AI", "{", "#battle", "{", "berserk",
                           "10", "1.5", "}", "}", "}"],
                "records": [{"op": "DropGold", "blockPath": ["MI_AUTHORED"], "fields": {"min": 21, "max": 31}}],
            },
        )
        table(
            "ItemUpgrade.lua",
            "inertLua",
            {
                "interpreted": False,
                "declarations": [{"kind": "call-site", "name": "AddAttribute", "token": 0}],
                "tokens": ["AddAttribute", "(", "1", ",", "7000", ",", "171", ",", "217", ",", "344", ")"],
            },
        )
        items = [(item, {"dwAttackRange": "AR_SHORT", "dwAbilityMin": 5, "dwAbilityMax": 9}, {}),
                 (deathblow, {"dwAbilityMin": 11, "dwAbilityMax": 12, "dwUseMotion": "MTI_ATK3"},
                  {"dwUseMotion": ref("motionSlot", "MTI_ATK3", 25)}),
                 (ref("item", "II_AUTHORED", 94001), {"dwItemKind1": "IK1_GENERAL"}, {})]
        skills, ranks, jobs = [], [], []
        for i, (job, weapon, kind, skill, region, wtype) in enumerate(
            [
                ("JOB_VAGRANT", "TEST_SWORD", "IK3_SWD", "SI_VAG_ONE_CLEANHIT", "SRO_DIRECT", "WT_MELEE_SWD"),
                ("JOB_ASSIST", "TEST_FIST", "IK3_KNUCKLEHAMMER", "SI_ASS_KNU_BURSTCRACK", "SRO_REGION",
                 "WT_MELEE_KNUCKLE"),
            ]
        ):
            j = ref("job", job, 113 + i)
            jobs.append([j] + [1.25 + i] * 16)
            items.append(
                (
                    ref("item", weapon, 320 + i),
                    {
                        "dwItemJob": job,
                        "dwItemKind3": kind,
                        "dwAttackRange": "AR_SHORT",
                        "eItemType": "_NONE",
                        "dwHanded": "HD_ONE",
                        "dwAbilityMin": 13,
                        "dwAbilityMax": 17,
                        "dwAttackSpeed": 0.13,
                        "dwLimitLevel1": 1 + i,
                        "dwAddSkillMin": None,
                        "dwAddSkillMax": None,
                        "dwWeaponType": wtype,
                    },
                    {"dwItemJob": j},
                )
            )
            k = ref("skill", skill, 739 + i)
            motion = f"MTI_TEST_SKILL{i}"
            pm[motion] = {"id": 3210 + i, "source": motion, "asset": motion}
            skills.append(
                (
                    k,
                    {
                        "dwItemJob": job,
                        "dwExeTarget": "EXT_MELEEATK",
                        "dwUseChance": "WUI_TARGETINGOBJ",
                        "dwSpellRegion": region,
                        "dwReferStat1": "DST_STR",
                        "dwReferTarget1": "RT_ATTACK",
                        "dwReferStat2": None,
                        "dwAttackRange": "AR_SHORT",
                        "dwUseMotion": motion,
                        "dwSubDefine": 93 + i,
                        "dwReqDisLV": 7 + i,
                        "ExpertMax": 1,
                        "dwLinkKind": kind,
                        "dwReferValue1": 19,
                    },
                    {"dwItemJob": j, "dwUseMotion": ref("motionSlot", motion, 3210 + i)},
                )
            )
            ranks.append(
                (
                    ref("skillRank", "RANK_" + str(i), 93 + i),
                    {
                        "dwSkillLvl": 1,
                        "dwName": skill,
                        "dwAbilityMin": 17,
                        "dwAtkAbilityMax": 29,
                        "dwRepFp": 11,
                        "dwReqMp": None,
                        "dwCooldown": None,
                        "dwCastingTime": 770,
                        "dwSkillRange": 7 if i else None,
                    },
                    {"dwName": k},
                )
            )
        # the Vagrant's later job skills on its sword: their rows follow the jobs' first ones
        vagrant = jobs[0][0]
        for n, skill in enumerate(["SI_VAG_ONE_BRANDISH", "SI_VAG_ONE_OVERCUTTER"], 2):
            k = ref("skill", skill, 739 + n)
            motion = f"MTI_TEST_SKILL{n}"
            pm[motion] = {"id": 3210 + n, "source": motion, "asset": motion}
            skills.append(
                (
                    k,
                    {
                        "dwItemJob": "JOB_VAGRANT",
                        "dwExeTarget": "EXT_MELEEATK",
                        "dwUseChance": "WUI_TARGETINGOBJ",
                        "dwSpellRegion": "SRO_DIRECT",
                        "dwReferStat1": "DST_STR",
                        "dwReferTarget1": "RT_ATTACK",
                        "dwReferStat2": None,
                        "dwAttackRange": "AR_SHORT",
                        "dwUseMotion": motion,
                        "dwSubDefine": 93 + n,
                        "dwReqDisLV": 5 * n,
                        "ExpertMax": 1,
                        "dwLinkKind": None,
                        "dwReferValue1": 4 * n,
                    },
                    {"dwItemJob": vagrant, "dwUseMotion": ref("motionSlot", motion, 3210 + n)},
                )
            )
            ranks.append(
                (
                    ref("skillRank", "RANK_" + str(n), 93 + n),
                    {
                        "dwSkillLvl": 1,
                        "dwName": skill,
                        "dwAbilityMin": 3 * n,
                        "dwAtkAbilityMax": 3 * n + 1,
                        "dwRepFp": 5 * n,
                        "dwReqMp": None,
                        "dwCooldown": None,
                        "dwCastingTime": None,
                        "dwSkillRange": None,
                    },
                    {"dwName": k},
                )
            )
        # the Mercenary's sword chain, then the first jobs' casts: a KT_MAGIC plays three motions from dwUseMotion
        merc = ref("job", "JOB_MERCENARY", 115)
        for n, skill in enumerate(["SI_MER_ONE_SPLMASH", "SI_MER_ONE_KEENWHEEL", "SI_MER_ONE_BLINDSIDE"], 4):
            k = ref("skill", skill, 739 + n)
            motion = f"MTI_TEST_SKILL{n}"
            pm[motion] = {"id": 3210 + n, "source": motion, "asset": motion}
            skills.append((k, {"dwItemJob": "JOB_MERCENARY", "dwExeTarget": "EXT_MELEEATK",
                               "dwUseChance": "WUI_TARGETINGOBJ", "dwSpellRegion": "SRO_DIRECT",
                               "dwReferStat1": "DST_STR", "dwReferTarget1": "RT_ATTACK", "dwReferStat2": None,
                               "dwAttackRange": "AR_SHORT", "dwUseMotion": motion, "dwSubDefine": 93 + n,
                               "dwReqDisLV": 15, "ExpertMax": 1, "dwLinkKind": None, "dwReferValue1": 15},
                           {"dwItemJob": merc, "dwUseMotion": ref("motionSlot", motion, 3210 + n)}))
            ranks.append((ref("skillRank", "RANK_" + str(n), 93 + n),
                          {"dwSkillLvl": 1, "dwName": skill, "dwAbilityMin": 8, "dwAtkAbilityMax": 9, "dwRepFp": 20,
                           "dwReqMp": None, "dwCooldown": None, "dwCastingTime": None, "dwSkillRange": None},
                          {"dwName": k}))
        for n, skill in enumerate(CAST_SKILLS):
            magic = skill.startswith("SI_ASS")
            base = 4000 + 10 * n
            for step in range(3 if magic else 1):
                pm[f"MTI_TEST_CAST{n}_{step}"] = {"id": base + step, "source": "cast", "asset": f"cast/{n}/{step}"}
            motion = f"MTI_TEST_CAST{n}_0"
            skills.append((ref("skill", skill, 800 + n),
                           {"dwSkillType": "KT_MAGIC" if magic else "KT_SKILL", "dwUseMotion": motion},
                           {"dwUseMotion": ref("motionSlot", motion, base)}))
        jobs.append([merc] + [3.25] * 16)
        jobs.append([ref("job", "JOB_ACROBAT", 116)] + [1.75] * 16)
        jobs.append([ref("job", "JOB_MAGICIAN", 118)] + [0.25] * 16)
        table(
            "propJob.inc",
            "jobs",
            {
                "columns": [
                    "job",
                    "hp",
                    "mp",
                    "fp",
                    "defense",
                    "block",
                    "critical",
                    "sword",
                    "axe",
                    "staff",
                    "stick",
                    "knuckle",
                    "wand",
                    "yoyo",
                    "attackSpeed",
                    "recoverHP",
                    "recoverMP",
                    "recoverFP",
                ],
                "records": [r + [1.75] for r in jobs],
            },
        )
        table("propItem.txt", "items", sheet(items))
        table("propDropEvent.inc", "eventDrops", {"tokens": []})
        table("except.txt", "regionalExceptions", {"records": []})
        table("propSkill.txt", "skills", sheet(skills))
        table("propSkillAdd.csv", "skillRanks", sheet(ranks))
        table(
            "expTable.inc",
            "experience",
            {
                "levelColumns": ["entryExp", "pxp", "statPoints", "limitExp"],
                "levels": [[0, 0, 0, 0], [0, 1, 0, 7], [179, 31, 6, 201], [83, 13, 2, 56]],
                "tokens": ["expCharacter", "{", "0", "}", "expParty", "{", "0", "0", "41", "3", "57", "4", "60", "5", "61", "5", "62", "5", "63", "5", "64", "5", "65", "5", "66", "5", "}"],
            },
        )

    def catalog(self, name):
        drops = {
            "probabilityDenominator": 3000000000,
            "dropLuck": {"rows": [[0] * 11 for _ in range(122)]},
            "randomOptions": {"options": [], "indexByLevel": [-1] * 160},
            "rates": {"itemDropRate": 1.0, "goldDropRate": 1.0, "monsterItemDropRate": 1.0, "monsterPenyaRate": 1.0},
            "monsters": {
                "931": {
                    "symbol": "MI_AUTHORED",
                    "level": 6,
                    "rank": "RANK_LOW",
                    "correctionValue": 25,
                    "maxItem": 2,
                    "gold": {"min": 21, "max": 31},
                    "items": [{"item": {"id": 94001, "symbol": "II_AUTHORED"}, "probability": 300000000, "level": 0, "count": -1}],
                    "kinds": [
                        {"kind3": "IK3_AXE", "minRare": 1, "maxRare": 4, "candidates": []},
                        {"kind3": "IK3_SWD", "minRare": 1, "maxRare": 4, "candidates": [
                            {"id": 94001, "symbol": "II_AUTHORED", "itemLevel": 3, "rare": 2, "kind1": "IK1_GENERAL"}]},
                    ],
                    "questItems": [],
                }
            },
        }
        return {"worlds": self.worlds, "models": self.models, "tables": {"drops": drops}}[name]

    def json(self, key):
        return self.docs[key]

    def key(self, ref):
        return ref

    def path(self, ref):
        doc, data = rig.scene("motion")
        hit = self.hits[ref]
        doc["extras"] = {"flyffRig": {"schema": "flyff-rig-events-v1", "clips": [{
            "name": doc["animations"][0]["name"], "durationSeconds": 1.0,
            "attributes": [] if hit is None else [{"flags": 1, "seconds": hit}]}]}}
        out = self.clips / ref.replace("/", "_")
        out.write_bytes(smoke.glb(doc, data))
        return out


class PlayDataTests(unittest.TestCase):
    def setUp(self):
        self.pack = Authored()
        self.select = self.pack.selection

    def test_native_z_bounds_stats_identity_and_destination_xp(self):
        before = copy.deepcopy(self.select)
        updated, text = prepare_play(self.pack, self.select)
        self.assertEqual(before, self.select)
        self.assertEqual(updated["focus_gltf"], [31, 7, -41])
        # Maxitem and the DropItem rows from the drop table; dwNumber -1 is one drop that Maxitem does not count
        self.assertIn(".max_item=2", text)
        self.assertIn("{.item=94001u,.probability=300000000u,.spec=0,.count=1,.counted=0,.option=0}", text)
        self.assertIn("{.item=94001u,.spec=0,.kind=0,.luck=2,.option=0}", text)
        self.assertTrue(set(MOB_MOTIONS) <= set(updated["model_motions"]["47:931"]))
        self.assertEqual(updated["motions"], updated["model_motions"][self.select["player"]])
        self.assertTrue(
            {"MTI_AUTHORED", "MTI_TEST_SW", "MTI_TEST_KN", "MTI_TEST_SKILL0", "MTI_TEST_SKILL1", "MTI_TEST_SKILL2",
             "MTI_TEST_SKILL3"}
            <= set(updated["motions"])
        )
        self.assertTrue({"MTI_BACK", "MTI_JUMP1", "MTI_JUMP2", "MTI_JUMP3", "MTI_JUMP4"} <= set(PLAYER_MOTIONS))
        self.assertTrue(set(PLAYER_MOTIONS) <= set(updated["motions"]))
        if shutil.which("cc"):
            src = (
                "#include <string.h>\ntypedef struct { float x,y,z; } v3;\n"
                + text
                + """
int main(void) {
  return !(ff_play_revival.x==42 && ff_mob_specs[0].id==931 && ff_player_spec.id==908 &&
           ff_player_spec.radius==2.5f && ff_mob_specs[0].atk_min==28 && ff_mob_specs[0].atk_max==44 &&
           ff_mob_specs[0].atk3_min==34 && ff_mob_specs[0].atk3_max==47 &&
           FF_REVIVAL_SPEC_COUNT==1 && ff_revival_specs[0].z==-49 &&
           FF_SAFETY_RECT_COUNT==0 && ff_safety_rects==0 && FF_REVIVAL_RECT_COUNT==0 && ff_revival_rects==0 &&
           ff_mob_specs[0].npc_atk_bp==10171 && ff_mob_specs[0].pc_atk_bp==10000 &&
           ff_spawn_specs[0].zmin==-91 && ff_spawn_specs[0].zmax==-71 && ff_spawn_specs[0].z==-83 &&
           ff_spawn_specs[0].rgn_time==43 && ff_spawn_specs[0].seconds==15 &&
           FF_SPAWN_POPULATION==7 && ff_mob_specs[0].gold_max==31 &&
           ff_mob_specs[0].scan==7 && ff_mob_specs[0].berserk_hp==10 && ff_mob_specs[0].berserk_mul==1.5f && ff_mob_specs[0].speed==0.115f && ff_player_spec.speed==0.123f && ff_level_specs[2].xp==179 && ff_level_specs[3].xp==83 && FF_PARTYLEVEL_SPEC_COUNT==10 && ff_partylevel_specs[9].exp==66 && ff_partylevel_specs[1].exp==41 && ff_partylevel_specs[2].point==4 &&
           ff_job_specs[1].id==114 && FF_JOB_SPEC_COUNT==5 && ff_job_specs[2].id==115 && ff_job_specs[3].id==118 &&
           ff_job_specs[3].mp==0.25f && !strcmp(ff_job_specs[3].symbol,"JOB_MAGICIAN") && !strcmp(ff_job_specs[3].name,"Caster") &&
           ff_job_specs[4].id==116 && ff_job_specs[4].fp==1.75f && !strcmp(ff_job_specs[4].name,"Tumbler") &&
           ff_job_specs[4].attack_motion==ff_job_specs[0].attack_motion && ff_job_specs[2].id==115 && ff_job_specs[2].hp==3.25f &&
           ff_job_specs[2].speed==3.25f && !strcmp(ff_job_specs[2].name,"Sellsword") &&
           !strcmp(ff_job_specs[2].symbol,"JOB_MERCENARY") && !strcmp(ff_job_specs[0].name,"Wanderer") && ff_job_specs[2].attack_motion==ff_job_specs[0].attack_motion && ff_skill_specs[1].range==7 && FF_SKILL_SPEC_COUNT==7 && ff_skill_specs[4].level==15 && FF_SKILLCAST_SPEC_COUNT==9 && !strcmp(ff_skillcast_specs[0].loop,"MTI_TEST_CAST0_1") && !strcmp(ff_skillcast_specs[7].fire,"MTI_TEST_CAST7_0") &&
           ff_skill_specs[2].id==741 && ff_skill_specs[2].level==10 && ff_skill_specs[2].fp==10 &&
           ff_skill_specs[2].refer==8 && ff_skill_specs[3].id==742 && ff_skill_specs[3].min==9 &&
           ff_skill_specs[3].max==10 && ff_skill_specs[3].level==15 && FF_SKILLRANK_SPEC_COUNT==7);
}
"""
            )
            with tempfile.TemporaryDirectory() as d:
                exe = Path(d) / "check"
                subprocess.run(
                    ["cc", "-std=c11", "-pedantic-errors", "-x", "c", "-", "-o", exe],
                    input=src,
                    text=True,
                    check=True,
                )
                subprocess.run([exe], check=True)

    def test_revive_rect_resolves_remote_point_and_preserves_reflected_bounds(self):
        rows = self.pack.docs["rgn"]
        point = dict(rows[2], region_key="far", position=[3100, 180, 2600], position_gltf=[3100, 180, -2600])
        rect = dict(rows[2], region_key="far", target_key=1, rect=[11, 22, 55, 77])
        rows.extend([rect, point, dict(rect, requirements={"chao_key": 1}),
                     dict(rect, index=55, attributes=129), dict(rect, index=55, attributes=1)])
        self.pack.worlds["worlds"][0]["sidecars"][".rgn"]["count"] = len(rows)
        _, text = prepare_play(self.pack, self.select)
        self.assertIn("#define FF_REVIVAL_SPEC_COUNT 2", text)
        self.assertIn("#define FF_REVIVAL_RECT_COUNT 1", text)
        self.assertIn("#define FF_SAFETY_RECT_COUNT 1", text)
        self.assertIn("ff_revival_rects[] = {\n{.xmin=11.0f,.zmin=-77.0f,.xmax=55.0f,.zmax=-22.0f,"
                      ".x=3100.0f,.y=180.0f,.z=-2600.0f}", text)
        self.assertIn("ff_safety_rects[] = {\n{.xmin=11.0f,.zmin=-77.0f,.xmax=55.0f,.zmax=-22.0f}", text)

    def _item_row(self, **change):
        self.pack.tables["server", "define.h"]["data"]["symbols"]["OT_ITEM"] = 4
        row = copy.deepcopy(self.pack.docs["rgn"][-1])
        row.update({"type_id": 4, "index": 94001, "modelKey": "4:94001", "count": 8, "time": 300, "item_min": 1,
                    "item_max": 2, "attack_count": 0, **change})
        self.pack.docs["rgn"].append(row)
        self.pack.worlds["worlds"][0]["sidecars"][".rgn"]["count"] += 1
        self.select["gameplay"]["items"] = ["II_AUTHORED"]

    def test_item_respawn_row_is_halved_and_unscaled(self):
        _, text = prepare_play(self.pack, self.select)
        self.assertIn("static const FfItemSpawnSpec *const ff_itemspawn_specs = (FfItemSpawnSpec *)0;", text)
        self._item_row()
        _, text = prepare_play(self.pack, self.select)
        self.assertIn("ff_itemspawn_specs[] = {\n{.item=94001u,.count=8,.rgn_time=300,.seconds=150,.item_min=1,.item_max=2,.rated=0,"
                      ".x=81.0f,.y=7.0f,.z=-83.0f,.xmin=60.0f,.zmin=-91.0f,.xmax=87.0f,.zmax=-71.0f}", text)
        self.assertIn("#define FF_ITEMSPAWN_SPEC_COUNT 1", text)

    def test_rejects_bad_item_rows_and_selections(self):
        cases = [
            lambda t: t._item_row(item_max=0),
            lambda t: t._item_row(item_min=0, item_max=0),
            lambda t: t._item_row(rect=[60, 71, 270, 91]),
            lambda t: (t._item_row(), t._item_row()),
            lambda t: (t._item_row(), t.select["gameplay"].update(items=["MI_AUTHORED"])),
            lambda t: (t._item_row(), t.select["gameplay"].update(items=["II_AUTHORED", "II_AUTHORED"])),
            lambda t: t.select["gameplay"].update(extra=[]),
        ]
        for change in cases:
            with self.subTest(change=change):
                self.setUp()
                change(self)
                with self.assertRaises(ValueError):
                    prepare_play(self.pack, self.select)

    def test_partial_region_not_clipped_or_fabricated(self):
        self.pack.docs["rgn"][-1]["rect"][2] = 270
        with self.assertRaisesRegex(ValueError, "no complete"):
            prepare_play(self.pack, self.select)

    def test_rejects_wrong_id_unbound_motion_and_unresolved_rank(self):
        cases = [
            lambda p: p.docs["rgn"][-1].update(index=991),
            lambda p: p.models["bindings"]["47:931"]["motions"]["MTI_ATK1"].update(asset=None),
            lambda p: p.models["bindings"][p.selection["player"]]["motions"].pop("MTI_JUMP4"),
            lambda p: p.models["bindings"][p.selection["player"]]["motions"]["MTI_BACK"].update(asset=None),
            lambda p: p.tables["server", "propSkillAdd.csv"]["data"]["records"][0]["references"]["dwName"].update(
                id=9999
            ),
            lambda p: p.tables["server", "ItemUpgrade.lua"]["data"]["tokens"].__setitem__(6, "1+1"),
        ]
        for change in cases:
            with self.subTest(change=change):
                p = Authored()
                change(p)
                with self.assertRaises(ValueError):
                    prepare_play(p, p.selection)


class MobAttackMotionTests(unittest.TestCase):
    def _item(self, p):
        rows = p.tables["server", "propItem.txt"]["data"]
        return next(r for r in rows["records"] if r["key"]["symbol"] == "TEST_DEATHBLOW"), rows["columns"]

    def test_deathblow_item_motion_is_requested_bound_and_emitted(self):
        p = Authored()
        updated, text = prepare_play(p, p.selection)
        self.assertIn("MTI_ATK3", updated["model_motions"]["47:931"])
        self.assertIn('.attack3_motion="MTI_ATK3"', text)
        # the model cook binds every requested clip onto the mob's render GLB
        p.models["bindings"]["47:931"].update(asset="mob.glb", textureVariants={"0": "mob.glb"})
        plan = models._plan(p, (), {"model_motions": {"47:931": updated["model_motions"]["47:931"]}})
        self.assertIn(("MTI_ATK3", 25), {(t, i) for t, i, *_ in plan.motions})
        self.assertIn("mob/MTI_ATK3", plan.jobs["mob.glb"])

    def test_hit_key_on_the_first_frame_is_a_hit(self):
        p = Authored()
        p.hits.update({"out/MTI_ATK1": 0.0, "mob/MTI_ATK3": 0.0})
        updated, _ = prepare_play(p, p.selection)
        self.assertIn("MTI_ATK3", updated["model_motions"]["47:931"])

    def test_rejects_missing_or_hitless_attack_clips(self):
        cases = [
            (lambda p: p.models["bindings"]["47:931"]["motions"].pop("MTI_ATK3"), "missing native MTI_ATK3"),
            (lambda p: p.hits.update({"mob/MTI_ATK3": None}), "MTI_ATK3 has no hit event"),
            (lambda p: p.hits.update({"out/MTI_ATK1": None}), "MTI_ATK1 has no hit event"),
            (lambda p: p.models["bindings"]["47:931"]["motions"]["MTI_ATK3"].update(id=26), "ATK3 motion slot"),
        ]
        for change, message in cases:
            with self.subTest(message=message):
                p = Authored()
                change(p)
                with self.assertRaisesRegex(ValueError, message):
                    prepare_play(p, p.selection)

    def test_deathblow_without_a_use_motion_plays_atk1(self):
        p = Authored()
        record, columns = self._item(p)
        record["values"][columns.index("dwUseMotion")] = None
        del record["references"]["dwUseMotion"]
        p.hits["mob/MTI_ATK3"] = None
        updated, text = prepare_play(p, p.selection)
        self.assertIn('.attack3_motion="MTI_ATK1"', text)
        self.assertNotIn("MTI_ATK3", updated["model_motions"]["47:931"])
