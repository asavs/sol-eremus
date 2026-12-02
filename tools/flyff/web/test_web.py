import http.client
import secrets
import subprocess
import sqlite3
from pathlib import Path
import tempfile
import threading
import unittest

from build import BUNDLES, package
from serve import make_server


class WebTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.stage = Path(tmp.name)
        release = self.stage / "out/wasm/release"
        release.mkdir(parents=True)
        for name in BUNDLES:
            (release / name).write_bytes(b"123456")
        self.token = secrets.token_hex(32).encode()
        self.wasm = b"\0asm\x01\0\0\0" + self.token + b"\0"
        (release / "game.wasm").write_bytes(self.wasm)
        stamp = self.stage / "src/generated/hz_stamp/hz_stamp.c"
        stamp.parent.mkdir(parents=True)
        stamp.write_bytes(b'const char hz_ingest_token[] = "' + self.token + b'";\n')
        (self.stage / "hz").mkdir()
        (self.stage / "hz/hzlicense.hzt").write_bytes(b"ingest_token " + self.token + b"\n")
        cooked = self.stage / "cooked"
        cooked.mkdir()
        (cooked / "catalog.hza").write_bytes(b"catalog")
        (cooked / "private.index").write_text("never serve")
        (release / "assets").symlink_to(self.stage)
        self.bundle = self.stage / "web-preview.sqlite"
        package(self.stage, self.bundle)
        self.server = make_server(self.bundle)
        self.addCleanup(self.server.server_close)
        worker = threading.Thread(target=self.server.serve_forever, daemon=True)
        worker.start()
        self.addCleanup(worker.join)
        self.addCleanup(self.server.shutdown)

    def get(self, route, *, method="GET", **headers):
        conn = http.client.HTTPConnection(*self.server.server_address)
        try:
            conn.request(method, route, headers=headers)
            res = conn.getresponse()
            return res.status, dict(res.getheaders()), res.read()
        finally:
            conn.close()

    def test_no_login_or_redirect(self):
        for path in ["/", "/preview.js", "/main_worker.js", "/game.wasm.br", "/cooked/catalog.hza"]:
            for method in ["GET", "HEAD"]:
                status, hdr, body = self.get(path, method=method)
                self.assertEqual(status, 200)
                self.assertNotIn("WWW-Authenticate", hdr)

    def test_files_outside_allowlist(self):
        for path in ["/assets/", "/out/", "/obj/", "/cooked/private.index", "/src/flyff.c", "/../web-preview.sqlite",
                     "/cooked/%2e%2e/private.index", "//src/flyff.c", "/cooked/"]:
            self.assertEqual(self.get(path)[0], 404, path)

    def test_headers_and_ranges(self):
        self.assertEqual(self.server.server_address[0], "127.0.0.1")
        status, hdr, body = self.get("/worker.js", Range="bytes=1-3")
        self.assertEqual((status, body, hdr["Content-Range"]), (206, b"234", "bytes 1-3/6"))
        for key, value in {"Content-Type": "text/javascript", "Accept-Ranges": "bytes",
                           "Cross-Origin-Opener-Policy": "same-origin", "Cross-Origin-Embedder-Policy": "require-corp",
                           "Cache-Control": "private, no-store", "X-Content-Type-Options": "nosniff"}.items():
            self.assertEqual(hdr[key], value)
        self.assertEqual(self.get("/worker.js", Range="bytes=-2")[2], b"56")
        self.assertEqual(self.get("/worker.js", Range="bytes=3-")[2], b"456")
        self.assertEqual(self.get("/cooked/catalog.hza", Range="bytes=1-999")[2], b"atalog")
        status, hdr, body = self.get("/game.wasm", method="HEAD", Range="bytes=2-5")
        self.assertEqual((status, body, hdr["Content-Length"]), (206, b"", "4"))
        for bad in ["bytes=99-", "bytes=3-1", "bytes=-0", "bytes=-", "bytes=0-1,2-3", "bits=0-1"]:
            self.assertEqual(self.get("/game.wasm", Range=bad)[0], 416)
        status, hdr, body = self.get("/game.wasm.br")
        self.assertEqual((hdr["Content-Type"], hdr["Content-Encoding"]), ("application/wasm", "br"))
        served = self.get("/game.wasm")[2]
        self.assertNotIn(self.token, served)
        decoded = subprocess.check_output(["node", "-e", "process.stdout.write(require('node:zlib').brotliDecompressSync(require('node:fs').readFileSync(0)))"], input=body)
        self.assertEqual(decoded, served)
        self.assertEqual(served, self.wasm[:8] + bytes(65))
        self.assertEqual(self.get("/io_worker.js")[1]["Content-Type"], "text/javascript")

    def test_reject_links_and_insecure_settings(self):
        (self.stage / "cooked/not-an-asset.hza").symlink_to(self.stage / "out")
        with self.assertRaises(ValueError):
            package(self.stage, self.bundle)
        with sqlite3.connect(self.bundle) as db:
            db.execute("PRAGMA application_id=0")
        with self.assertRaises(ValueError):
            make_server(self.bundle)
        self.bundle.chmod(0o644)
        with self.assertRaises(ValueError):
            make_server(self.bundle)

    def test_requires_generated_host_module(self):
        self.assertIn("/host_messages.gen.js", {row[0] for row in sqlite3.connect(self.bundle).execute("select route from files")})
        (self.stage / "out/wasm/release/host_messages.gen.js").unlink()
        with self.assertRaises(ValueError):
            package(self.stage, self.bundle)

    def test_page_gates_on_the_native_signal(self):
        page = (Path(__file__).parent / "preview.js").read_text()
        self.assertIn('.on.browser_ready((message) => {', page)
        self.assertIn('"browser_ready" in HOST_SCHEMA.messages', page)
        self.assertIn('reveal("unverified"', page)
        self.assertIn('if (message.terrain) reveal(', page)
        self.assertIn('<body data-state="booting">', (Path(__file__).parent / "index.html").read_text())

    def test_never_pack_unexpected_token_or_changed_stamp(self):
        (self.stage / "cooked/leak.hza").write_bytes(self.token)
        with self.assertRaises(ValueError):
            package(self.stage, self.bundle)
        (self.stage / "cooked/leak.hza").unlink()
        (self.stage / "out/wasm/release/game.wasm").write_bytes(self.wasm * 2)
        with self.assertRaises(ValueError):
            package(self.stage, self.bundle)


if __name__ == "__main__":
    unittest.main()
