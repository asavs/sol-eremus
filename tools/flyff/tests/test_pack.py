import hashlib
import json
import os
from pathlib import Path
import tempfile
import unittest

from tools.flyff.pack import Pack


NS = "sol-eremus.flyff-local/"


class PackTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.catalogs = {k: f"catalogs/{k}.json" for k in ("worlds", "models", "media", "tables")}
        self.docs = {
            "worlds": {"registry": {}, "terrain": {}, "worlds": []},
            "models": {"bindings": {}, "meshes": {}, "skeletons": {}, "clips": {}},
            "media": {"images": {}, "audio": {}, "atlases": {}, "cursorGroups": [],
                      "cues": {}, "defaultTables": {}},
            "tables": {"files": []},
        }
        self.commit_catalogs()

    def write(self, ref, doc):
        path = self.root / ref
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(doc), encoding="utf8")

    def commit_catalogs(self):
        for kind, ref in self.catalogs.items():
            self.write(ref, {"schema": NS + kind + "/v1", **self.docs[kind]})
        self.seal()

    def seal(self):
        records = {}
        for p in self.root.rglob("*"):
            if p.is_file() and p.name != "manifest.json":
                data = p.read_bytes()
                records[p.relative_to(self.root).as_posix()] = {
                    "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                }
        manifest = {"schema": NS + "v1", "profile": "US-v15", "loader_prefix": "flyff-local/",
                    "catalogs": self.catalogs, "files": records,
                    "coverage": {"state": "partial", "reasons": [{"scope": "fixture", "reason": "empty"}]}}
        self.write("manifest.json", manifest)
        return manifest

    def add_table(self, origin):
        path = f"tables/{origin}-one.json"
        row = {"source": origin, "path": "Resource/One.txt", "asset": path, "category": "items",
               "status": "parsed", "semantics": "typed-fields", "count": 3}
        self.docs["tables"]["files"].append(row)
        records = []
        for i, value in enumerate((4294967295, 4294967295, None), 5):
            ref = {"domain": "item", "id": value}
            if value is None:
                ref["symbol"] = "II_UNKNOWN"
            records.append({"line": i, "key": ref, "values": [value if value is not None else "II_UNKNOWN", i],
                            "references": {"dwID": ref}})
        shard = {"schema": NS + "table/v1", "source": origin, "path": row["path"], "category": "items",
                 "data": {"originalColumns": ["//dwID", "value"], "columns": ["dwID", "value"],
                          "records": records, "duplicateKeys": [{"key": 4294967295, "firstLine": 5,
                                                                "otherLine": 6}]}}
        self.write(path, shard)
        self.commit_catalogs()
        return row, shard

    def test_verified_paths_and_detached_documents(self):
        pack = Pack(self.root)
        with self.assertRaises(ValueError):
            pack.path("catalogs/models.json")
        self.assertIs(pack.verify(), pack)
        self.assertEqual(pack.key("catalogs/models.json"), "flyff-local/catalogs/models.json")
        self.assertEqual(pack.path("catalogs/models.json"), self.root / "catalogs/models.json")
        pack.catalogs["models"]["bindings"]["fake"] = None
        pack.manifest["files"].clear()
        self.assertEqual(pack.catalogs["models"]["bindings"], {})
        pack.catalog("models")["bindings"]["fake"] = None
        self.assertEqual(pack.catalog("models"), pack.catalogs["models"])
        with self.assertRaises(ValueError):
            pack.catalog("catalogs/models.json")
        self.assertEqual(pack.summary, {"catalogs": 4, "files": 4, "coverage": "partial", "gltf_files": 0})
        self.assertEqual(pack.json("catalogs/models.json"), pack.catalogs["models"])
        for bad in ("manifest.json", "catalogs/Models.json", "flyff-local/catalogs/models.json",
                    "../models.json", "client:models.json", "", None):
            with self.subTest(ref=bad), self.assertRaises(ValueError):
                pack.path(bad)

    def test_manifest_identity_and_coverage(self):
        for field, value in (
            ("schema", NS + "v2"), ("profile", "other"), ("loader_prefix", "assets/flyff-local/"),
            ("catalogs", {**self.catalogs, "worlds": "catalogs/models.json"}),
            ("catalogs", {**self.catalogs, "fifth": "x.json"}),
            ("coverage", {"state": "partial", "reasons": []}),
            ("coverage", {"state": "partial", "reasons": [{"scope": "no reason"}]}),
            ("coverage", {"state": "accounted", "reasons": [], "unbound_world_models": 2}),
        ):
            manifest = self.seal()
            manifest[field] = value
            self.write("manifest.json", manifest)
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                Pack(self.root).verify()

    def test_file_set_integrity_and_stale_pack(self):
        extra = self.root / "unlisted"
        extra.touch()
        with self.assertRaisesRegex(ValueError, "file set"):
            Pack(self.root).verify()
        extra.unlink()
        target = self.root / "catalogs/media.json"
        original = target.read_bytes()
        target.unlink()
        with self.assertRaisesRegex(ValueError, "file set"):
            Pack(self.root).verify()
        target.write_bytes(original)
        pack = Pack(self.root).verify()
        target.write_bytes(original.replace(b"media/", b"zedia/"))
        with self.assertRaisesRegex(ValueError, "changed"):
            pack.path("catalogs/media.json")
        with self.assertRaisesRegex(ValueError, "hash mismatch"):
            pack.verify()
        with self.assertRaisesRegex(ValueError, "verify the pack"):
            pack.path("catalogs/models.json")

    def test_malformed_file_records(self):
        for field, value in (("bytes", True), ("bytes", -1), ("sha256", "0" * 63),
                             ("sha256", "A" * 64), ("extra", 1)):
            m = self.seal()
            m["files"]["catalogs/media.json"][field] = value
            self.write("manifest.json", m)
            with self.subTest(field=field), self.assertRaises(ValueError):
                Pack(self.root).verify()

    def test_portable_names_and_file_kinds(self):
        for name in ("bad%20file", "bad\\file", "con.TXT", "name.", "name ", "aa:bb", "nested?"):
            f = self.root / name
            f.touch()
            with self.subTest(name=name), self.assertRaises(ValueError):
                Pack(self.root).verify()
            f.unlink()
        for name in ("catalogs_link", "file_link"):
            f = self.root / name
            f.symlink_to("catalogs" if name == "catalogs_link" else "catalogs/media.json")
            with self.assertRaises(ValueError):
                Pack(self.root).verify()
            f.unlink()
        with tempfile.TemporaryDirectory() as other:
            root_link = Path(other) / "root"
            root_link.symlink_to(self.root)
            with self.assertRaises(ValueError):
                Pack(root_link).verify()
        if hasattr(os, "mkfifo"):
            f = self.root / "pipe"
            os.mkfifo(f)
            with self.assertRaises(ValueError):
                Pack(self.root).verify()

    def test_unicode_and_directory_case_collisions(self):
        (self.root / "CATALOGS").mkdir()
        with self.assertRaisesRegex(ValueError, "collision"):
            Pack(self.root).verify()
        (self.root / "CATALOGS").rmdir()
        for name in ("é.json", "e\u0301.json"):
            (self.root / name).touch()
        with self.assertRaisesRegex(ValueError, "collision"):
            Pack(self.root).verify()

    def test_bad_json_even_if_its_hash_matches(self):
        p = self.root / "catalogs/media.json"
        for raw in (b'{"images":{},"images":{}}', b'{"x":1e900}', b'{"x":NaN}', b'"\xff"'):
            p.write_bytes(raw)
            self.seal()
            with self.subTest(raw=raw), self.assertRaises(ValueError):
                Pack(self.root).verify()

    def test_redirected_optional_catalog_or_unknown_schema(self):
        self.docs["models"]["aseCatalog"] = "catalogs/worlds.json"
        self.commit_catalogs()
        with self.assertRaisesRegex(ValueError, "redirected"):
            Pack(self.root).verify()
        self.docs["models"].pop("aseCatalog")
        self.docs["worlds"]["schema"] = NS + "worlds/v2"
        self.commit_catalogs()
        with self.assertRaisesRegex(ValueError, "schema"):
            Pack(self.root).verify()

    def test_optional_ui_catalog_is_one_exact_file_not_a_shard_directory(self):
        self.docs["media"]["uiCatalog"] = None
        self.commit_catalogs()
        Pack(self.root).verify()
        ref = "catalogs/ui.json"
        self.write(ref, {"schema": NS + "ui/v1", "primary": None, "layouts": {}})
        self.seal()
        with self.assertRaisesRegex(ValueError, "unexpected file"):
            Pack(self.root).verify()
        self.docs["media"]["uiCatalog"] = "catalogs/worlds.json"
        self.commit_catalogs()
        with self.assertRaisesRegex(ValueError, "redirected uiCatalog"):
            Pack(self.root).verify()
        self.docs["media"]["uiCatalog"] = ref
        self.commit_catalogs()
        self.assertEqual(Pack(self.root).verify().json(ref)["schema"], NS + "ui/v1")
        self.write("catalogs/ui/undeclared.json", {})
        self.seal()
        with self.assertRaisesRegex(ValueError, "unexpected file"):
            Pack(self.root).verify()
        (self.root / "catalogs/ui/undeclared.json").unlink()
        self.write(ref, {"schema": NS + "ui/v2"})
        self.seal()
        with self.assertRaisesRegex(ValueError, "schema"):
            Pack(self.root).verify()
        (self.root / ref).unlink()
        self.seal()
        with self.assertRaises(ValueError):
            Pack(self.root).verify()

    def test_table_dispatch_preserves_full_width_symbols_order_origins_and_duplicates(self):
        client, shard = self.add_table("client")
        self.add_table("server")
        tables = Pack(self.root).verify().tables
        self.assertEqual(set(tables), {("server", client["path"]), ("client", client["path"])})
        observed = tables["client", client["path"]]
        self.assertEqual(observed, {**client, "data": shard["data"]})
        observed["data"]["records"].clear()
        self.assertEqual([r["key"]["id"] for r in tables["client", client["path"]]["data"]["records"]],
                         [4294967295, 4294967295, None])

    def test_resealed_table_mismatch(self):
        row, shard = self.add_table("client")
        for field, bad in (("source", "server"), ("path", "resource/One.txt"), ("category", "skills"),
                           ("schema", NS + "table/v2"), ("data", {}),
                           ("data", {**shard["data"], "records": []})):
            self.write(row["asset"], {**shard, field: bad})
            self.seal()
            with self.subTest(field=field), self.assertRaises(ValueError):
                Pack(self.root).verify()
        self.write(row["asset"], shard)
        for change in ({"asset": "TABLES/client-one.json"}, {"source": "other"},
                       {"status": "unsupported"}, {"count": True}, {"semantics": "ordered-tokens"}):
            self.docs["tables"]["files"] = [{**row, **change}]
            self.commit_catalogs()
            with self.subTest(change=change), self.assertRaises(ValueError):
                Pack(self.root).verify()
        self.docs["tables"]["files"] = [row, row]
        self.commit_catalogs()
        with self.assertRaises(ValueError):
            Pack(self.root).verify()

    def test_script_tokens_remain_inert(self):
        flag = self.root / "executed"
        path = "tables/declarations.json"
        row = {"source": "server", "path": "Resource/One.inc", "category": "resourceDeclarations",
               "status": "parsed", "asset": path, "semantics": "ordered-tokens", "count": 1}
        tokens = [f"__import__('pathlib').Path({str(flag)!r}).touch()"]
        self.docs["tables"]["files"] = [row]
        self.write(path, {**row, "schema": NS + "table/v1", "data": {"tokens": tokens}})
        self.commit_catalogs()
        pack = Pack(self.root).verify()
        self.assertEqual(pack.tables["server", row["path"]]["data"]["tokens"], tokens)
        self.assertFalse(flag.exists())

    def test_definition_dispatch_preserves_wide_data_and_requires_the_declared_shape(self):
        ref = "tables/defines.json"
        row = {"source": "client", "path": "Defines.h", "category": "definitions", "status": "parsed",
               "asset": ref, "semantics": "literal-id-map", "count": 1}
        wide = 2 ** 60 + 3
        shard = {**row, "schema": NS + "table/v1", "data": {"symbols": {"FIXTURE_ID": wide}}}
        self.docs["tables"]["files"] = [row]
        self.write(ref, shard)
        self.commit_catalogs()
        table = Pack(self.root).verify().tables["client", "Defines.h"]
        self.assertEqual(table["data"]["symbols"]["FIXTURE_ID"], wide)
        for replacement in ({"symbols": []}, {"tokens": ["FIXTURE_ID"]}, {"symbols": {}}):
            self.write(ref, {**shard, "data": replacement})
            self.seal()
            with self.subTest(data=replacement), self.assertRaises(ValueError):
                Pack(self.root).verify()

    def test_inert_lua_archival_and_other_non_gameplay_data_stay_opaque(self):
        for category, semantics, data in [
            ("inertLua", "inert-lua-token-stream", {"tokens": ["dofile"], "interpreted": False,
                                                     "declarations": [{"name": "dofile", "kind": "call-site"}]}),
            ("archivalPropertyCsv", "archival-csv-not-authoritative", {"records": [{"values": ["unused", ""]}]}),
            ("additionalDeclarations", "additional-literal-format", {"uninterpreted": ["unchanged"]}),
        ]:
            row = {"source": "server", "path": "File.txt", "category": category, "status": "parsed",
                   "asset": "tables/decl.json", "semantics": semantics, "count": 1}
            self.docs["tables"]["files"] = [row]
            self.write(row["asset"], {**row, "schema": NS + "table/v1", "data": data})
            self.commit_catalogs()
            with self.subTest(category=category):
                self.assertEqual(Pack(self.root).verify().tables["server", "File.txt"]["data"], data)


if __name__ == "__main__":
    unittest.main()
