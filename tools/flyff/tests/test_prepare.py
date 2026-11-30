import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools.flyff import prepare
from tools.flyff.pack import Pack
from tools.flyff.tests import smoke_pack


class IsolatedPreparation(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.top = Path(tmp.name)
        self.root = self.top / "pack"
        smoke_pack.generate(self.root)
        self.stage = self.top / "private"
        self.project = self.stage / "project"
        self.select = smoke_pack.selection()
        self.pack = Pack(self.root).verify()

    def test_copies_only_selected_output_and_replaces_stale_cooks(self):
        with patch.object(prepare, "STAGE", self.stage):
            self.assertEqual(prepare.prepare(self.pack, self.select), 7)
            original = self.root / smoke_pack.KEYED
            copy = self.project / "assets/flyff-local" / smoke_pack.KEYED
            self.assertFalse(original.samefile(copy))
            copy.write_bytes(b"simulated source mutation by cooker")
            stale = self.project / "cooked" / "stale.hza"
            stale.parent.mkdir()
            stale.touch()
            self.assertEqual(prepare.prepare(self.pack, self.select), 7)
            self.assertFalse(stale.exists())
            self.assertEqual(copy.read_bytes(), original.read_bytes())
            self.assertFalse((self.project / "assets/flyff-local/catalogs").exists())
            self.assertEqual(set(p.name for p in (self.project / "src/flyff/private").iterdir()),
                             {"ready.h", "world.inc", "models.inc", "media.inc"})
            Pack(self.root).verify()

    def test_bad_selection_does_not_replace_previous_project(self):
        self.project.mkdir(parents=True)
        sentinel = self.project / "keep"
        sentinel.touch()
        with patch.object(prepare, "STAGE", self.stage):
            with self.assertRaises(ValueError):
                prepare.prepare(self.pack, {**self.select, "world_id": 100})
            self.assertTrue(sentinel.exists())
            with self.assertRaises(ValueError):
                prepare.prepare(self.pack, {**self.select, "idle_motion": "NOT_SELECTED"})

    def test_reject_redirected_build_root(self):
        self.stage.symlink_to(self.root, target_is_directory=True)
        with patch.object(prepare, "STAGE", self.stage):
            with self.assertRaises(ValueError):
                prepare.prepare(self.pack, self.select)
        Pack(self.root).verify()

    @unittest.skipUnless(os.environ.get("FLYFF_WHOLE_CONTRACT"), "requires trusted converter")
    def test_deep_probe_refuses_missing_pack_and_embedded_verifier(self):
        verifier = Path(os.environ["FLYFF_WHOLE_CONTRACT"])
        with self.assertRaises(ValueError):
            prepare.verify(self.top / "absent", verifier)
        with self.assertRaises(ValueError):
            prepare.verify(self.root, self.root / "manifest.json")
        _, report = prepare.verify(self.root, verifier)
        self.assertEqual(report["gltf_validated"], 2)
