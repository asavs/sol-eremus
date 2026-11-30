import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from tools.flyff.media_runtime import prepare_media
from tools.flyff.models import prepare_models, stage_models
from tools.flyff.pack import Pack
from tools.flyff.tests import smoke_pack as fixture
from tools.flyff.world import compile_world, prepare_world


class AuthoredPackSmokeTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "pack"
        fixture.generate(self.root)
        self.selection = fixture.selection()
        self.pack = Pack(self.root).verify()

    def test_world_model_table_join(self):
        world = compile_world(self.pack, self.selection)
        self.assertEqual(world.focus, (192, 2, -320))
        tile = world.tiles[(1, 2)]
        self.assertEqual(tile.key, f"flyff-local/{fixture.TILE}/terrain.gltf")
        self.assertEqual([(p.model_key, p.position, p.scale) for p in tile.placements], [
            (fixture.MODEL_KEY, (190, 1.9296875, -315), (2, 3, 1)),
            (fixture.MODEL_KEY, (196, 2.03125, -316), (1, 2, 3)),
        ])
        _, refs, bindings = prepare_world(self.pack, self.selection)
        self.assertEqual(refs, {tile.asset})
        self.assertEqual(bindings, {fixture.MODEL_KEY})
        _, refs = prepare_models(self.pack, bindings, self.selection)
        self.assertEqual(refs, {fixture.MODEL})
        staged = self.root.parent / "staged"
        stage_models(self.pack, bindings, self.selection, staged)
        self.assertEqual((staged / fixture.MODEL).read_bytes()[:4], b"glTF")
        row = self.pack.tables["server", "FixtureSheet.txt"]["data"]["records"][0]
        self.assertEqual(row["key"], {"domain": "item", "id": 94001})
        self.pack.verify()

    def test_keyed_hud_atlas_and_cue_namespaces(self):
        from PIL import Image

        self.pack.derived_root = self.root.parent / "derived"
        _, refs = prepare_media(self.pack, self.selection)
        self.assertEqual(refs, {fixture.KEYED, "media/music.wav", "media/sfx.wav"})
        for kind, choice in [("music", fixture.CUE_ID), ("sfx", [fixture.CUE_ID])]:
            _, refs = prepare_media(self.pack, {"media": {kind: choice}})
            self.assertEqual(refs, {f"media/{kind}.wav"})
        derived, = self.pack.derived_root.rglob("*.png")
        with Image.open(self.pack.path(fixture.HUD)) as neutral, Image.open(self.pack.path(fixture.KEYED)) as keyed:
            self.assertEqual(neutral.getpixel((0, 0)), (255, 0, 255, 255))
            self.assertEqual(keyed.getpixel((0, 0)), (0, 0, 0, 0))
            self.assertEqual(keyed.getpixel((4, 7)), (24, 200, 196, 255))
            with Image.open(derived) as frame:
                self.assertEqual(frame.tobytes(), keyed.transpose(Image.Transpose.FLIP_LEFT_RIGHT).tobytes())
        self.assertNotEqual(self.pack.path("media/music.wav").read_bytes(), self.pack.path("media/sfx.wav").read_bytes())

    @unittest.skipUnless(os.environ.get("FLYFF_WHOLE_CONTRACT"), "set FLYFF_WHOLE_CONTRACT to whole_contract.py")
    def test_upstream_deep_verifier(self):
        script = os.environ["FLYFF_WHOLE_CONTRACT"]
        result = subprocess.run([sys.executable, script, str(self.root), "--validate-gltf"],
                                check=True, capture_output=True, text=True)
        self.assertEqual(json.loads(result.stdout), {
            "files": 17, "catalogs": 4, "coverage": "partial", "gltf_files": 2, "gltf_validated": 2,
        })
