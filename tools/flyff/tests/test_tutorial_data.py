import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.flyff.tutorial_data import PINS, prepare_tutorial


def block(event, **fields):
    return [event, "{", "BEGINNER", "0", "SHOWLEVEL", "1", "FLAG", "1", "KEY", "1", fields["text"],
            "SEQUENCE", str(fields["sequence"]), "LEVEL", str(fields["level"]),
            "CONDITION", str(fields["condition"]), "INPUTCHAR", str(fields["input"]),
            "INPUTSTR", fields.get("argument", "0"), "}"]


class TutorialPack:
    def __init__(self, root):
        self.root, self.derived_root = root, root / "derived"
        self.images = {}

        def picture(name, size):
            ref = f"fixture-{len(self.images)}.png"
            width, height = size
            image = Image.new("RGBA", size, (10, 20, 30, 255))
            for i in range(4):
                image.paste((i * 40, 0, 0, 255), (i * (width // 4), 0, (i + 1) * (width // 4), height))
            image.save(root / ref)
            self.images[name] = {"asset": ref, "size": list(size)}

        picture("client:Theme/Default/GuideBG.tga", (192, 192))
        picture("client:Theme/Default/ButtNext.tga", (288, 20))
        picture("client:Theme/Default/ButtNavZoomOut.tga", (56, 12))

        strings = {"TUTORIAL_TITLE": "Moving Method",
                   "TUTORIAL_TEXT": "#b#cff0000ff■ Move#nb#nc\\nClick left-mouse.\\n\\n#cffff0000Note",
                   "GREETING": "Hello there\\nI am Info Pang.",
                   "KEY_MOVE": "Press W to move."}
        self.tables = {
            ("client", "Client/Guide.inc"): {
                "category": "helpDeclarations", "status": "parsed", "sha256": PINS["Client/Guide.inc"],
                "data": {"tokens": block("GUIDE_EVENT_INTRO", sequence=1, level=0, condition=0, input=0, text="GREETING")
                         + block("GUIDE_EVENT_INTRO", sequence=2, level=1, condition=0, input=0, text="GREETING")
                         + block("GUIDE_EVENT_KEY_MOVE", sequence=3, level=1, condition=6, input=0, text="KEY_MOVE")
                         + block("GUIDE_EVENT_STATUS_WIN", sequence=4, level=2, condition=7, input=577, text="KEY_MOVE")
                         + block("GUIDE_CHANGEJOB", sequence=0, level=0, condition=0, input=0, text="GREETING")}},
            ("client", "Client/Guide.txt.txt"): {
                "category": "locale", "status": "parsed", "sha256": PINS["Client/Guide.txt.txt"],
                "data": {"strings": strings}},
            ("client", "Client/tutorial.inc"): {
                "category": "helpDeclarations", "status": "parsed", "sha256": PINS["Client/tutorial.inc"],
                "data": {"tokens": ["{", "TUTORIAL_TITLE", "TUTORIAL_TEXT", "}"]}},
            ("client", "Client/tutorial.txt.txt"): {
                "category": "locale", "status": "parsed", "sha256": PINS["Client/tutorial.txt.txt"],
                "data": {"strings": strings}},
        }

        def window(symbol, ident, size, controls=(), parent=None):
            return {"symbol": symbol, "id": ident, "parentId": parent, "size": list(size),
                    "controls": [{"symbol": n, "parentId": ident, "rect": r} for n, r in controls]}

        self.ui = {"primary": "layout", "layouts": {"layout": {"windows": {
            "APP_GUIDE": window("APP_GUIDE", 5, (96, 112)),
            "APP_GUIDE_TEXT": window("APP_GUIDE_TEXT", 6, (320, 320), [
                ("WIDC_TEXT1", (22, 14, 294, 240)), ("WIDC_NEXT", (164, 246, 236, 266)),
                ("WIDC_BUTTON3", (24, 252, 38, 264))]),
            "APP_STATUS1": window("APP_STATUS1", 577, (150, 300)),
        }}}}
        self.media = {"images": self.images, "uiCatalog": "catalogs/ui.json"}

    def path(self, ref):
        return self.root / ref

    def key(self, ref):
        if not self.path(ref).is_file():
            raise ValueError(ref)
        return "flyff-local/" + ref

    def catalog(self, kind):
        assert kind == "media"
        return self.media

    def json(self, ref):
        assert ref == "catalogs/ui.json"
        return self.ui


class TutorialDataTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.pack = TutorialPack(Path(temp.name))

    def prepare(self, textures=()):
        return prepare_tutorial(self.pack, list(textures))

    def test_ordered_steps_and_article_binding(self):
        text, refs = self.prepare([10, 11])
        rows = text.split("ff_guide_steps[] = {", 1)[1].split("};", 1)[0]
        self.assertEqual(rows.count("{"), 4)
        self.assertIn('{2,1,0,0,"","GUIDE_EVENT_INTRO","Hello there\\012I am Info Pang.","GREETING"}', text)
        self.assertIn('{4,2,7,577,"","GUIDE_EVENT_STATUS_WIN"', text)
        self.assertNotIn("GUIDE_CHANGEJOB", text)
        self.assertIn("static const int ff_guide_start = 2;", text)
        self.assertIn('"Moving Method",', text)
        self.assertNotIn("■", text)
        self.assertEqual(refs, {"fixture-0.png", "fixture-1.png", "fixture-2.png"})

    def test_panel_geometry_and_button_strips(self):
        text, refs = self.prepare()
        self.assertIn("static const FfGuideRect ff_guide_model = {0,0,96,112};", text)
        self.assertIn("static const FfGuideRect ff_guide_frame = {0,0,320,320};", text)
        self.assertIn("static const FfGuideRect ff_guide_body = {22,14,272,226};", text)
        self.assertIn("static const FfGuideRect ff_guide_next = {164,246,72,20};", text)
        self.assertIn("static const FfGuideRect ff_guide_hide = {24,252,14,12};", text)
        self.assertIn("ff_guide_backdrop = 0;", text)
        self.assertIn("ff_guide_next_tex[3] = {1,2,3}", text)
        self.assertIn("ff_guide_hide_tex[3] = {4,5,6}", text)
        self.assertEqual(len(refs), 3)
        self.assertEqual(len(sorted(self.pack.derived_root.glob("media/*.png"))), 6)

    def test_textures_extend_the_shared_prefix_without_duplicates(self):
        shared = ["flyff-local/reused.png"]
        text, refs = prepare_tutorial(self.pack, shared)
        self.assertEqual(len(shared), 8)
        self.assertEqual(shared[0], "flyff-local/reused.png")
        self.assertIn("ff_guide_backdrop = 1;", text)
        self.assertIn("ff_guide_next_tex[3] = {2,3,4}", text)
        self.assertEqual(prepare_tutorial(self.pack, shared), (text, refs))
        self.assertEqual(len(shared), 8)

    def test_a_different_client_cannot_bind(self):
        self.pack.tables[("client", "Client/Guide.inc")]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "not the US-v15 original"):
            self.prepare()

    def test_unknown_native_window_and_broken_sequences_are_rejected(self):
        row = self.pack.tables[("client", "Client/Guide.inc")]["data"]["tokens"]
        row[row.index("577")] = "9999"
        with self.assertRaisesRegex(ValueError, "unknown native window"):
            self.prepare()
        row[row.index("9999")] = "577"
        row[row.index("SEQUENCE") + 1] = "9"
        with self.assertRaisesRegex(ValueError, "not contiguous"):
            self.prepare()

    def test_missing_panel_control_is_rejected(self):
        windows = self.pack.ui["layouts"]["layout"]["windows"]
        windows["APP_GUIDE_TEXT"]["controls"].pop()
        with self.assertRaisesRegex(ValueError, "lacks a native control"):
            self.prepare()

    @unittest.skipUnless(shutil.which("clang"), "needs clang")
    def test_include_is_valid_c11(self):
        text, _ = self.prepare()
        area = self.pack.root
        (area / "tutorial.inc").write_text(text)
        (area / "probe.c").write_text(
            '#include <stdio.h>\n#include "tutorial.inc"\n'
            "int main(void) {\n"
            "  printf(\"%zu %zu %d %d\\n\", sizeof ff_guide_steps / sizeof *ff_guide_steps,\n"
            "         sizeof ff_guide_articles / sizeof *ff_guide_articles, ff_guide_start,\n"
            "         ff_guide_steps[3].condition);\n"
            "  return ff_guide_next_tex[2] < 0 || ff_guide_hide.h != 12;\n"
            "}\n")
        subprocess.run(["clang", "-std=c11", "-Wall", "-I", str(area),
                        str(area / "probe.c"), "-o", str(area / "probe")], check=True)
        out = subprocess.run([str(area / "probe")], check=True, text=True, stdout=subprocess.PIPE)
        self.assertEqual(out.stdout.strip(), "4 1 2 7")
