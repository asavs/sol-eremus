from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]

DEFINES = {"JOB_VAGRANT": 0, "JOB_ASSIST": 3, "IK1_WEAPON": 1, "IK1_ARMOR": 2, "IK1_GENERAL": 3, "IK2_FOOD": 14,
           "IK2_POTION": 12, "IK2_REFRESHER": 11, "IK2_SKILL": 31, "IK3_ARROW": 60, "IK3_BOW": 12, "IK3_SHIELD": 16,
           "IK3_PILL": 59, "IK3_EVENTMAIN": 42, "IK3_QUEST": 43, "IK3_LINK": 104, "IK3_BCHARM": 55, "IK3_RCHARM": 56, "DST_HP": 38, "DST_STR": 1, "DST_DEX": 2, "DST_INT": 3, "DST_STA": 4, "DST_ADJDEF": 26, "IK2_ARMOR": 7, "IK2_ARMORETC": 8,
           "DST_MP": 39, "DST_FP": 40, "PARTS_RIDE": 13, "HD_ONE": 1, "HD_TWO": 2, "SEX_MALE": 0, "SEX_FEMALE": 1,
           "II_WEA_HAN_HAND": 11, "WI_WORLD_MADRIGAL": 1}

# id, symbol, kind1, kind2, kind3, job, parts, sex, item level, cost, pack, endurance, dst, adj, cool, handed,
# limit level, ability min, ability max, exclusive[, circle time, permanence]
ROWS = [
    (21, "II_WEA_SWO_WOODEN", 1, 0, 2, 0, 10, -1, 1, 8, 1, 7200000, -1, 0, 0, 1, 1, 3, 4, -1),
    (23, "II_WEA_SWO_LONG", 1, 0, 2, 0, 10, -1, 4, 190, 1, 7200000, -1, 0, 0, 1, 1, 12, 14, -1),
    (40, "II_WEA_TWO_HANDED", 1, 0, 2, 0, 10, -1, 1, 300, 1, 100, -1, 0, 0, 2, 1, 20, 30, -1),
    (331, "II_WEA_KNU_OVERAM", 1, 0, 9, 3, 10, -1, 15, 4200, 1, 100, -1, 0, 0, 1, 15, 40, 42, -1),
    (502, "II_ARM_M_VAG_SUIT01", 2, 0, 18, 0, 2, 0, 1, 12, 1, 100, -1, 0, 0, -1, 1, 8, 10, 3),
    (510, "II_ARM_F_SUIT", 2, 0, 18, 0, 2, 1, 1, 12, 1, 100, -1, 0, 0, -1, 1, 8, 10, 3),
    (520, "II_ARM_M_LOWER", 2, 0, 19, 0, 3, 0, 1, 12, 1, 100, -1, 0, 0, -1, 1, 1, 1, -1),
    (2001, "II_ARM_ARM_SHI_GREEN", 2, 0, 16, 0, 11, -1, 3, 130, 1, 100, -1, 0, 0, 1, 3, 18, 20, -1),
    (2544, "II_GEN_POT_DRI_VITAL100", 3, 12, 31, -1, -1, -1, 1, 108, 99, 0, 40, 30, 0, -1, -1, 250, 0, -1),
    (2801, "II_GEN_FOO_INS_BISCUIT", 3, 14, 30, -1, -1, -1, 14, 35, 99, 0, 38, 100, 2500, -1, -1, 20000, 0, -1),
    (2804, "II_GEN_FOO_INS_BREAD", 3, 14, 30, -1, -1, -1, 43, 80, 99, 0, 38, 330, 2500, -1, -1, 20000, 0, -1),
    (2810, "II_GEN_FOO_INS_SUPERHOTDOG", 3, 14, 30, -1, -1, -1, 1, 500, 99, 0, -1, 0, 2500, -1, -1, 0, 0, -1),
    (2820, "II_GEN_FOO_INS_STRCANDY", 3, 14, 30, -1, -1, -1, 1, 50, 99, 0, 1, 5, 2500, -1, -1, 0, 0, -1),
    (2830, "II_GEN_REF_TIMED", 3, 11, 30, -1, -1, -1, 1, 50, 99, 0, 39, 0, 0, -1, -1, 0, 0, -1, 3600, 0),
    (2840, "II_GEN_FOO_PERMANENT", 3, 14, 30, -1, -1, -1, 1, 50, 99, 0, 38, 10, 0, -1, -1, 20000, 0, -1, -1, 1),
    (2900, "II_SYS_EVENT", 3, 0, 42, -1, -1, -1, 1, 10, 1, 0, -1, 0, 0, -1, -1, 0, 0, -1),
]

# id, symbol, job, dwSkillReadyType, dwFlightLimit (propItem.txt:2545, 2850, 2573)
RIDES = [(5101, "II_RID_RID_BOR_HOVER", -1, 2500, 1), (6315, "II_RID_RID_BOR_EVEINSHOVER", 0, 2500, 0),
         (26514, "II_RID_RID_STI_MAGIC01", -1, 2500, -1)]

SHOPS = [("MaFl_Losha", 0, 2804, 99), ("MaFl_Losha", 0, 2801, 99), ("MaFl_Luda", 0, 23, 1), ("MaFl_Luda", 1, 2001, 1)]


def items_inc(rows=ROWS, rides=RIDES):
    lines = ["static const FfItemProp ff_item_props[] = {"]
    out = []
    for (ident, symbol, k1, k2, k3, job, parts, sex, level, cost, pack, endurance, dst, adj, cool, handed,
         limit, amin, amax, excl, *timed) in rows:
        circle, permanent = timed or (-1, 0)
        out.append((ident, f'  {{{ident}u,"{symbol}",{k1}u,{k2}u,{k3}u,{job},{parts},{sex},{level},{cost}u,{pack}u,'
                           f"{endurance}u,{{{dst},-1,-1}},{{{adj},0,0}},{cool}u,{handed},{limit},{amin},{amax},{excl},"
                           f"{circle},{permanent},0u,0,0,0,0.f,0.f,0.f,0.f,-1,{{0,0,0,0}}}},"))
    for ident, symbol, job, ready, flight in rides:
        out.append((ident, f'  {{{ident}u,"{symbol}",0u,0u,0u,{job},13,-1,1,3000u,1u,0u,{{-1,-1,-1}},{{0,0,0}},0u,-1,-1,'
                           f"0,0,-1,-1,0,{ready}u,0,0,0,0.f,0.0023f,0.7f,1.2f,{flight},{{0,0,0,0}}}},"))
    lines += [line for _ident, line in sorted(out)]
    lines.append("};")
    lines += [f"#define FF_{k} {v}" for k, v in DEFINES.items()]
    return "\n".join(lines) + "\n"


def shops_inc(rows=SHOPS):
    body = [f'  {{"{npc}",{tab},{item}u,{count}}},' for npc, tab, item, count in rows]
    return "\n".join(["static const FfShopItem ff_shop_items[] = {", *body, "};"]) + "\n"


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and Kaigen math headers")
class ItemContainerTests(unittest.TestCase):
    def test_container(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/items.inc").write_text(items_inc())
            (root / "private/shops.inc").write_text(shops_inc())
            shutil.copyfile(ROOT / "src/flyff/items.h", root / "items.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("items_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            subprocess.run([root / "probe"], check=True)


class _Pack:
    def __init__(self, rows, symbols):
        columns = ["dwItemKind1", "dwItemKind2", "dwItemKind3", "dwSkillReadyType", "dwWeaponType", "dwItemAtkOrder1",
                   "dwItemAtkOrder2", "dwItemAtkOrder3", "dwItemAtkOrder4"]
        records = [{"key": {"domain": "item", "id": i, "symbol": sym}, "values": [f.get(c) for c in columns]}
                   for i, sym, f in rows]
        self.tables = {("server", "propItem.txt"): {"data": {"columns": columns, "records": records}},
                       ("server", "define.h"): {"category": "definitions", "status": "parsed", "data": {"symbols": symbols}}}


class NamedWingRowTests(unittest.TestCase):
    def test_named_wing_destination_and_world(self):
        from tools.flyff.items import prepare_items
        # propItem.txt:2519: II_SYS_BLI_BLI_SAINTMORNING to WI_WORLD_MADRIGAL 8321, 100, 3720, angle 207
        wing = {"dwItemKind1": "IK1_SYSTEM", "dwItemKind2": "IK2_BLINKWING", "dwItemKind3": "IK3_BLINKWING",
                "dwSkillReadyType": 10000, "dwWeaponType": "WI_WORLD_MADRIGAL", "dwItemAtkOrder1": 8321,
                "dwItemAtkOrder2": 100, "dwItemAtkOrder3": 3720, "dwItemAtkOrder4": 207}
        symbols = {"IK1_SYSTEM": 5, "IK2_BLINKWING": 22, "IK3_BLINKWING": 45, "WI_WORLD_MADRIGAL": 1}
        inc = prepare_items(_Pack([(11, "II_WEA_HAN_HAND", {}), (4804, "II_SYS_BLI_BLI_SAINTMORNING", wing)], symbols))
        row = next(line for line in inc.splitlines() if "II_SYS_BLI_BLI_SAINTMORNING" in line)
        self.assertTrue(row.endswith(",10000u,1,0,0,0.0f,0.0f,0.0f,0.0f,-1,{8321,100,3720,207}},"), row)
        self.assertIn("#define FF_WI_WORLD_MADRIGAL 1", inc)
        self.assertIn(",0.0f,0.0f,0.0f,0.0f,-1,{0,0,0,0}},", next(line for line in inc.splitlines() if "II_WEA_HAN_HAND" in line))
        del symbols["WI_WORLD_MADRIGAL"]
        with self.assertRaisesRegex(ValueError, "WI_WORLD_MADRIGAL"):
            prepare_items(_Pack([(11, "II_WEA_HAN_HAND", {})], symbols))
