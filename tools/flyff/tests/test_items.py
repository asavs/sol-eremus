from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]

ROWS = [
    (21, "II_WEA_SWO_WOODEN", 1, 1, 10, 1, 8, 7200000),
    (23, "II_WEA_SWO_LONG", 1, 1, 10, 4, 190, 7200000),
    (2804, "II_GEN_FOO_INS_BREAD", 3, 99, -1, 43, 80, 0),
]


def items_inc(rows=ROWS):
    lines = ["static const FfItemProp ff_item_props[] = {"]
    for ident, symbol, kind1, pack, parts, level, cost, endurance in rows:
        lines.append(f'  {{{ident}u,"{symbol}",{kind1}u,0u,0u,-1,{parts},-1,{level},{cost}u,{pack}u,{endurance}u,'
                     "{-1,-1,-1},{0,0,0},0u,0},")
    return "\n".join(lines + ["};"]) + "\n"


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and Kaigen math headers")
class ItemContainerTests(unittest.TestCase):
    def test_container(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            (root / "private/items.inc").write_text(items_inc())
            shutil.copyfile(ROOT / "src/flyff/items.h", root / "items.h")
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(Path(__file__).with_name("items_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            subprocess.run([root / "probe"], check=True)
