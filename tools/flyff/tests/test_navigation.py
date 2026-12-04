from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.flyff.tests.test_world_loader import DomainFixture
from tools.flyff.world import GRID, prepare_world


ROOT = Path(__file__).resolve().parents[3]


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class NavigationTests(unittest.TestCase):
    def test_picking_and_ground_stepping_at_native_scale(self):
        for mpu in (1, 3, 4, 16):
            with self.subTest(mpu=mpu), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                pack = DomainFixture(root)
                pack.world.update(descriptor={"mpu": mpu, "size": [11, 8]}, tiles=[], sidecars={})
                heights = [0.] * 16641
                for z in range(129):
                    heights[z * 129 + 20] = 20
                heights[4*129+3:4*129+5] = [10, 100]
                heights[5*129+2:5*129+5] = [20, 50, 3]
                heights[33*129+33] = 4
                heights[80*129] = 16
                (root / "h.f32le").write_bytes(GRID.pack(*heights))
                for i, (x, z) in enumerate([(7, 3), (8, 3), (10, 3), (6, 2)]):
                    name = f"m{i}"
                    pack.world["tiles"].append({"tile": [x, z], "metadata": name, "asset": f"g{i}.gltf"})
                    pack.docs[name] = {"tile": [x, z], "mpu": mpu, "height": "h.f32le", "objects": "none"}
                pack.docs["none"] = []
                text, _, _ = prepare_world(pack, {"world_id": 91, "tile": [8, 3], "tile_radius": 2})
                (root / "private").mkdir()
                (root / "private/world.inc").write_text(text)
                for name in ("world.h", "navigation.h"):
                    shutil.copyfile(ROOT / "src/flyff" / name, root / name)
                subprocess.run(["cc", "-std=c11", "-O2", "-Werror", "-I", str(ROOT / "hz/src"),
                                "-I", str(root), str(Path(__file__).with_name("navigation_probe.c")),
                                "-lm", "-o", str(root / "probe")], check=True)
                subprocess.run([root / "probe"], check=True)
