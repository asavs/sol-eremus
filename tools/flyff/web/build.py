"""Build the pinned WASM target in a prepared private stage, then seal its web files."""

import argparse
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
PRIVATE = HERE.parents[2] / ".flyff-build"
SDK = "0.7.1.002"
BUNDLES = "main.js main_worker.js host_messages.gen.js worker.js io_worker.js audio_worklet.js mic_worklet.js game.wasm".split()
BUNDLE_ID = 0x46465731


def package(stage, dest):
    release = stage / "out/wasm/release"
    cooked = stage / "cooked"
    if cooked.resolve() != cooked or release.resolve() != release:
        raise ValueError("expected real cooked and release directories")
    files = {"/": HERE / "index.html", "/preview.js": HERE / "preview.js"}
    files.update({"/" + name: release / name for name in BUNDLES})
    for path in cooked.rglob("*"):
        if path.is_symlink():
            raise ValueError("symlink in cooked tree")
        if path.suffix in {".hza", ".ktx", ".qoa"} and path.is_file():
            files["/" + path.relative_to(stage).as_posix()] = path
    if "/cooked/catalog.hza" not in files:
        raise ValueError("missing cooked catalog")
    declaration = (stage / "src/generated/hz_stamp/hz_stamp.c").read_bytes()
    token = re.search(rb'^const char hz_ingest_token\[\] = "([a-f0-9]{64})";$', declaration, re.M)
    if not token:
        raise ValueError("unrecognized SDK ingest configuration; refusing to serve raw output")
    token = token[1]
    license_fields = dict(line.split(maxsplit=1) for line in (stage / "hz/hzlicense.hzt").read_bytes().splitlines()
                          if len(line.split(maxsplit=1)) == 2)
    if license_fields.get(b"ingest_token") != token:
        raise ValueError("SDK stamp does not match installed license; refusing to package")
    private_values = [license_fields[k] for k in (b"ingest_token", b"mint_key", b"signature", b"mint_key_signature", b"licensee")
                      if k in license_fields]
    with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as temp:
        tmp = Path(temp.name)
    try:
        db = sqlite3.connect(tmp)
        try:
            db.execute(f"PRAGMA application_id={BUNDLE_ID}")
            db.execute("CREATE TABLE files (route TEXT UNIQUE NOT NULL, data BLOB NOT NULL)")
            for route, path in files.items():
                if path.resolve() != path or not path.is_file():
                    raise ValueError(f"missing or linked input: {route}")
                data = path.read_bytes()
                if route == "/game.wasm":
                    if not data.startswith(b"\0asm\x01\0\0\0") or data.count(token + b"\0") != 1:
                        raise ValueError("unrecognized WASM credential layout; refusing to package")
                    data = data.replace(token + b"\0", bytes(len(token) + 1))
                if any(value in data for value in private_values):
                    raise ValueError("found SDK credential outside expected field; refusing to package")
                db.execute("INSERT INTO files VALUES(?, ?)", (route, data))
                if route == "/game.wasm":
                    compressed = subprocess.run([
                        "node", "-e", "const z=require('node:zlib');process.stdout.write(z.brotliCompressSync(require('node:fs').readFileSync(0),{params:{[z.constants.BROTLI_PARAM_QUALITY]:5}}))"
                    ], input=data, stdout=subprocess.PIPE, check=True).stdout
                    db.execute("INSERT INTO files VALUES('/game.wasm.br', ?)", (compressed,))
            db.commit()
        finally:
            db.close()
        tmp.replace(dest)
    finally:
        tmp.unlink(missing_ok=True)
    return len(files) + 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path)
    args = parser.parse_args()
    stage = args.stage.resolve()
    if stage.parent != PRIVATE or PRIVATE.resolve() != PRIVATE or stage.stat().st_mode & 0o077:
        parser.error("stage must be a private (0700) project immediately inside .flyff-build")
    project = (stage / "hzproject.hzt").read_text().splitlines()
    if f"engine_version {SDK}" not in project or "template_name flyff-local" not in project:
        parser.error("expected a prepared FlyFF project with the pinned engine")
    if f"version {SDK}" not in (stage / "hz/hzsdk.hzt").read_text().splitlines():
        parser.error("installed engine does not match the project pin")
    os.umask(0o077)
    subprocess.run(["kaigen", "wasm", "--release"], cwd=stage, check=True)
    dest = stage / "web-preview.sqlite"
    count = package(stage, dest)
    print(f"Sealed {count} allowlisted routes in {dest}")


if __name__ == "__main__":
    main()
