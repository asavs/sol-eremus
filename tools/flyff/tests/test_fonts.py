from pathlib import Path
import tempfile
import unittest

from tools.flyff import fonts


class BundledFonts(unittest.TestCase):
    def test_client_names_resolve_to_bundled_faces(self):
        self.assertEqual(fonts.resolve("Arial"), "fonts/liberation-sans/LiberationSans-Regular.ttf")
        self.assertEqual(fonts.resolve("arial", bold=True), "fonts/liberation-sans/LiberationSans-Bold.ttf")
        self.assertEqual(fonts.resolve("Arial Black"), "fonts/liberation-sans/LiberationSans-Bold.ttf")
        self.assertEqual(fonts.resolve("gulim"), "fonts/nanum-gothic/NanumGothic-Regular.ttf")
        self.assertEqual(fonts.resolve("Gulim", bold=True), "fonts/nanum-gothic/NanumGothic-Bold.ttf")
        self.assertEqual(fonts.resolve("굴림"), "fonts/nanum-gothic/NanumGothic-Regular.ttf")
        for name in fonts.SUBSTITUTES:
            for bold in (False, True):
                face = fonts.FONTS.parent / fonts.resolve(name, bold)
                self.assertEqual(face.read_bytes()[:4], b"\0\1\0\0", face)

    def test_unknown_name_is_refused(self):
        with self.assertRaises(ValueError):
            fonts.resolve("MS Sans Serif")

    def test_every_bundled_font_has_its_licence(self):
        bundled = {p.parent.name for p in fonts.FONTS.glob("*/*.ttf")}
        self.assertEqual(bundled, set(fonts.FAMILIES))
        for family, files in fonts.FAMILIES.items():
            licence = (fonts.FONTS / family / files["licence"]).read_text(encoding="utf-8")
            self.assertIn("SIL OPEN FONT LICENSE VERSION 1.1", licence.upper())

    def test_family_manifests_name_the_bundled_faces(self):
        for family, files in fonts.FAMILIES.items():
            manifest = (fonts.FONTS / family / files["family"]).read_text(encoding="utf-8")
            self.assertTrue(manifest.startswith("type UIFontFamilyBlobAsset\n"))
            for weight in ("regular", "bold"):
                self.assertIn(f'font "fonts/{family}/{files[weight]}" UIFontBlobAsset', manifest)

    def test_staging_copies_faces_and_licences(self):
        with tempfile.TemporaryDirectory() as tmp:
            fonts.stage_fonts(Path(tmp))
            for family, files in fonts.FAMILIES.items():
                for name in files.values():
                    self.assertEqual((Path(tmp) / "fonts" / family / name).read_bytes(),
                                     (fonts.FONTS / family / name).read_bytes())


if __name__ == "__main__":
    unittest.main()
