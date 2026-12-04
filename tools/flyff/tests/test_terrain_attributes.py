import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tools.flyff.tests.smoke_pack import png
from tools.flyff.tests.test_player_motion import CC, ROOT
from tools.flyff.tests.test_route import NO_OBJECTS
from tools.flyff.tests.test_world_loader import DomainFixture
from tools.flyff.world import GRID, prepare_world


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and the Kaigen SDK math headers")
class TerrainAttributeTests(unittest.TestCase):
    def probe(self, case, mpu, tile, cells):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pack = DomainFixture(root)
            pack.world.update(descriptor={"mpu": mpu, "size": [32, 32]}, sidecars={}, tiles=[
                {"tile": tile, "asset": "ground.gltf", "metadata": "meta"}])
            pack.docs.update(meta={"tile": tile, "mpu": mpu, "height": "h.f32le", "objects": "empty",
                                   "flags": "flags.png"}, empty=[])
            (root / "h.f32le").write_bytes(GRID.pack(*([112.125] * (129 * 129))))
            (root / "flags.png").write_bytes(png(129, 129, lambda x, z: (cells.get((x, z), 0),), grayscale=True))
            text, _, _ = prepare_world(pack, {"world_id": 91, "tile": tile, "tile_radius": 0})
            (root / "private").mkdir()
            (root / "private/world.inc").write_text(text)
            (root / "private/collision.inc").write_text(NO_OBJECTS)
            for name in ("world.h", "collision.h", "player_motion.h", "motion_world.h"):
                shutil.copyfile(ROOT / "src/flyff" / name, root / name)
            subprocess.run([*CC, "-Wno-type-limits", "-I", str(root), "-DPROBE=" + case,
                            str(Path(__file__).with_name("terrain_attribute_probe.c")), "-lm", "-o", str(root / "probe")],
                           check=True)
            subprocess.run([root / "probe"], check=True)

    def test_flaris_nowalk_hold_and_adjacent_controls(self):
        # Authored flat land: one measured §22 cell plus NOFLY and NOMOVE controls side by side.
        self.probe("boundary", 4, [14, 5], {(21, 118): 1, (22, 118): 2, (23, 118): 3})

    def test_diagonal_axis_order_and_jump_at_a_nomove_cell(self):
        self.probe("corner", 4, [14, 5], {(21, 118): 1, (23, 118): 3})

    def test_native_reciprocal_rounding_at_a_flag_edge(self):
        self.probe("reciprocal", 3, [0, 0], {(5, 5): 3})
