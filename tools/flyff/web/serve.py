"""Serve only a sealed local WASM playtest over loopback HTTP."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import re
import sqlite3
from contextlib import closing

from build import BUNDLE_ID


def byte_range(header, size):
    match = re.fullmatch(r"bytes=([0-9]{0,19})-([0-9]{0,19})", header)
    if not match or not size:
        raise ValueError()
    a, b = match.groups()
    if not a and (not b or not int(b)):
        raise ValueError()
    start = int(a) if a else max(0, size - int(b))
    end = min(int(b), size - 1) if a and b else size - 1
    if start > end:
        raise ValueError()
    return start, end


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def end_headers(self):
        for key, value in {
            "Cache-Control": "private, no-store",
            "Cross-Origin-Opener-Policy": "same-origin",
            "Cross-Origin-Embedder-Policy": "require-corp",
            "Cross-Origin-Resource-Policy": "same-origin",
            "X-Frame-Options": "DENY",
            "Content-Security-Policy": "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'unsafe-inline'; img-src 'self' data:; object-src 'none'; base-uri 'none'; frame-ancestors 'none'",
            "X-Content-Type-Options": "nosniff",
            "X-Robots-Tag": "noindex, nofollow, noarchive",
            "Referrer-Policy": "no-referrer",
        }.items():
            self.send_header(key, value)
        super().end_headers()

    def empty(self, code, **headers):
        self.send_response(code)
        for key, value in headers.items():
            self.send_header(key, value)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self):
        route = self.path.partition("?")[0]
        if route == "/index.html":
            route = "/"
        db = sqlite3.connect(self.server.database, uri=True)
        try:
            row = db.execute("SELECT rowid, length(data) FROM files WHERE route=?", (route,)).fetchone()
            if row is None:
                return self.empty(404)
            rowid, size = row
            start, end = 0, size - 1
            ranged = "Range" in self.headers and not route.endswith(".br")
            if ranged:
                try:
                    start, end = byte_range(self.headers["Range"], size)
                except ValueError:
                    return self.empty(416, **{"Content-Range": f"bytes */{size}"})
            self.send_response(206 if ranged else 200)
            mime = {"/": "text/html; charset=utf-8", ".js": "text/javascript", ".wasm": "application/wasm", ".br": "application/wasm"}
            self.send_header("Content-Type", mime.get(route if route == "/" else Path(route).suffix, "application/octet-stream"))
            if route.endswith(".br"):
                self.send_header("Content-Encoding", "br")
            else:
                self.send_header("Accept-Ranges", "bytes")
            length = end - start + 1
            self.send_header("Content-Length", str(length))
            if ranged:
                self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
            self.end_headers()
            if self.command != "HEAD" and length:
                with db.blobopen("files", "data", rowid, readonly=True) as blob:
                    blob.seek(start)
                    while length:
                        chunk = blob.read(min(length, 128 * 1024))
                        self.wfile.write(chunk)
                        length -= len(chunk)
        except (BrokenPipeError, ConnectionResetError):
            pass
        finally:
            db.close()

    do_HEAD = do_GET


def make_server(bundle, port=0):
    if bundle.is_symlink() or not bundle.is_file() or bundle.stat().st_mode & 0o077:
        raise ValueError("bundle must be a private regular file (0600)")
    database = bundle.resolve().as_uri() + "?mode=ro&immutable=1"
    with closing(sqlite3.connect(database, uri=True)) as db:
        if db.execute("PRAGMA application_id").fetchone() != (BUNDLE_ID,):
            raise ValueError("expected a sealed, sanitized playtest bundle; rebuild it first")
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    server.database = database
    return server


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("bundle", type=Path)
    p.add_argument("--port", type=int, default=3765)
    args = p.parse_args()
    try:
        with make_server(args.bundle, args.port) as server:
            print(f"Private playtest listening on loopback port {server.server_port}", flush=True)
            server.serve_forever()
    except (ValueError, OSError) as error:
        p.exit(1, str(error) + "\n")
