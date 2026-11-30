import hashlib
import json
from pathlib import Path
import shutil
import struct
import tempfile
import unittest
import wave

from PIL import Image

from tools.flyff.media_runtime import _bake_frame, prepare_media
from tools.flyff.pack import Pack
from tools.flyff.tests import smoke_pack as fixture


class MediaRuntimeTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "pack"
        self.derived = self.root.parent / "derived"
        fixture.generate(self.root)
        self.media = json.loads((self.root / "catalogs/media.json").read_text())
        self.selection = fixture.selection()

    def prepare(self):
        (self.root / "catalogs/media.json").write_bytes(fixture.json_bytes(self.media))
        path = self.root / "manifest.json"
        manifest = json.loads(path.read_bytes())
        for file in self.root.rglob("*"):
            if file.is_file() and file != path:
                data = file.read_bytes()
                manifest["files"][str(file.relative_to(self.root))] = {
                    "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)}
        path.write_bytes(fixture.json_bytes(manifest))
        pack = Pack(self.root).verify()
        pack.derived_root = self.derived
        return prepare_media(pack, self.selection)

    def test_keyed_page_pivot_flip_and_overlapping_audio_ids(self):
        text, refs = self.prepare()
        self.assertEqual(refs, {fixture.KEYED, "media/music.wav", "media/sfx.wav"})
        self.assertIn("{1u,36,2,16,16,UI_ATTACH_POINT_LEFT_TOP", text)
        for music, key in (("true","music"),("false","sfx")):
            self.assertIn(f'{fixture.CUE_ID}u,{music},"flyff-local/media/{key}.wav"', text)
        with Image.open(next(self.derived.rglob("*.png"))) as frame, Image.open(self.root / fixture.KEYED) as page:
            self.assertEqual(frame.tobytes(), page.transpose(Image.Transpose.FLIP_LEFT_RIGHT).tobytes())

    def test_nearest_repeat_and_fourth_uv_are_not_clamped_or_inferred(self):
        src = self.root.parent / "source.png"
        dst = self.root.parent / "sample.png"
        pixels = bytes(range(16))
        Image.frombytes("L", (4,4), pixels).convert("RGBA").save(src)
        _bake_frame(src, dst, (4,4), (4,4), [[0,0],[2,0],[0,-1],[0.5,1]])
        with Image.open(dst) as frame:
            self.assertEqual([p[0] for p in frame.getdata()],
                             [13,15,13,15,9,11,9,1,5,7,15,4,1,9,2,10])

    def test_reject_undeclared_locale_key_and_unpopulated_slot(self):
        row = self.selection["media"]["hud"][1]
        atlas = self.media["atlases"][fixture.ATLAS_ID]["locales"]["English"]
        atlas["declaredFrames"] = 27
        for field, value, message in [("locale","French","locale"),("frame",1,"populated")]:
            original = row[field]
            row[field] = value
            with self.assertRaisesRegex(ValueError, message):
                self.prepare()
            row[field] = original
        atlas["pages"][0]["asset"] = fixture.HUD
        with self.assertRaisesRegex(ValueError, "key binding"):
            self.prepare()

    def test_unresolved_is_not_silent(self):
        music = self.media["cues"][self.media["defaultTables"]["music"]]["byId"][str(fixture.CUE_ID)]
        music.update(status="unmapped", asset=None, sourceId=None)
        with self.assertRaisesRegex(ValueError, "unresolved music cue"):
            self.prepare()
        music["status"] = "silent"
        text, refs = self.prepare()
        self.assertIn(f"{{{fixture.CUE_ID}u,true,NULL}}", text)
        self.assertNotIn("media/music.wav", refs)

    def test_reject_mismatched_audio_binding(self):
        music = self.media["cues"][self.media["defaultTables"]["music"]]["byId"][str(fixture.CUE_ID)]
        music["asset"] = "media/sfx.wav"
        with self.assertRaisesRegex(ValueError, "source/asset mismatch"):
            self.prepare()

    @unittest.skipUnless(shutil.which("ffmpeg"), "ffmpeg needed for float WAV normalization")
    def test_noninteger_wav_keeps_sample_count_rate_and_channels(self):
        source = self.root / "media/music.wav"
        fmt = struct.pack("<HHIIHH", 3, 2, 44100, 44100*8, 8, 32)
        pcm = struct.pack("<6f", 0.5,-0.5,0,0,0.25,-0.25)
        source.write_bytes(b"RIFF" + struct.pack("<I",36+len(pcm)) + b"WAVEfmt " +
                           struct.pack("<I",16) + fmt + b"data" + struct.pack("<I",len(pcm)) + pcm)
        text, refs = self.prepare()
        self.assertNotIn("media/music.wav", refs)
        private = next(self.derived.rglob("*.wav"))
        self.assertIn("flyff-derived/media/" + private.name, text)
        with wave.open(str(private),"rb") as wav:
            self.assertEqual((wav.getnframes(),wav.getframerate(),wav.getnchannels()), (3,44100,2))
            self.assertEqual(struct.unpack("<6h",wav.readframes(3)),(16384,-16384,0,0,8192,-8192))

    def test_absent_selection_emits_no_assets_or_implicit_audio(self):
        self.selection = {}
        text, refs = self.prepare()
        self.assertIn("FF_TEXTURES_COUNT = 0", text)
        self.assertIn("FF_CUES_COUNT = 0", text)
        self.assertEqual(refs, set())
        self.assertFalse(self.derived.exists())

    def native_layout(self):
        self.media["uiCatalog"] = "catalogs/ui.json"
        control = {"symbol":"TEST_BUTTON","id":13,"parentId":12,"parentSymbol":"TEST_WIN",
                   "creation":"native-widget","typeSymbol":"WTYPE_BUTTON","rect":[1,2,4,7],
                   "style":{"decodedFlags":[]},"flags":{"visible":True,"disabled":False},
                   "buttonDrawing":{"profile":"button4","imageId":"fixture:strip","frameSize":[4,6]}}
        root = {"symbol":"TEST_WIN","id":12,"parentId":None,"size":[48,64],"tileRaw":1,
                "imageId":None,"style":{"decodedFlags":[]},"clientInsets":[4,22,8,10],
                "skinTileImageIds":[],"controls":[control]}
        for i in range(12):
            key, ref = f"fixture:tile/{i}", f"media/t{i}.png"
            self.media["images"][key] = {"asset":ref,"size":[16,16],"variants":{}}
            (self.root / ref).write_bytes(fixture.png(16,16,lambda x,y: (i,0,0,255)))
            root["skinTileImageIds"].append(key)
        (self.root / "media/strip.png").write_bytes(fixture.png(16,6,lambda x,y: (0,x//4,y,255)))
        self.media["images"]["fixture:strip"] = {"asset":"media/strip.png","size":[16,6],"variants":{}}
        hud = {"referenceViewport":[128,96],"windows":[{"window":"TEST_WIN","at":[80,0]}],
               "navigator":{"window":"TEST_WIN"}}
        layout = {"hud":hud,"windows":{"TEST_WIN":root}}
        self.ui = {"schema":"sol-eremus.flyff-local/ui/v1","primary":"fixture:layout",
                   "buttonStripStates":{"button4":["hover","normal","pressedOrChecked","disabled"]},
                   "layouts":{"fixture:layout":layout}}
        self.selection = {"media":{"windows":[{"window":"TEST_WIN"}]}}
        (self.root / "catalogs/ui.json").write_bytes(fixture.json_bytes(self.ui))
        return root

    def test_native_window_tiles_button_order_clipping_and_anchor(self):
        self.native_layout()
        text, refs = self.prepare()
        self.assertFalse(refs)
        self.assertIn("{0u,-48,0,48,64,UI_ATTACH_POINT_RIGHT_TOP,0u,0u}", text)
        self.assertIn("{1u,-43,24,3,5,UI_ATTACH_POINT_RIGHT_TOP,3u,4u}", text)
        states = []
        for path in self.derived.rglob("*.png"):
            with Image.open(path) as image:
                if image.size == (48,64):
                    self.assertEqual([image.getpixel((i*16,j*16))[0] for j in range(4) for i in range(3)],
                                     list(range(12)))
                else:
                    self.assertEqual(image.size,(3,5))
                    states.append(image.getpixel((2,4)))
        self.assertEqual(sorted(states), [(0,i,4,255) for i in range(3)])

    def test_native_window_rejects_wrong_parent_and_missing_tiles(self):
        root = self.native_layout()
        root["controls"][0]["parentId"] = 13
        (self.root / "catalogs/ui.json").write_bytes(fixture.json_bytes(self.ui))
        with self.assertRaisesRegex(ValueError, "parent mismatch"):
            self.prepare()
        root["skinTileImageIds"].pop()
        (self.root / "catalogs/ui.json").write_bytes(fixture.json_bytes(self.ui))
        with self.assertRaisesRegex(ValueError, "tile set"):
            self.prepare()
