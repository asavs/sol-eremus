"""Generate an authored offline fixture in a NEW directory. Never a runtime fallback."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import wave
import zlib


SCHEMA = "sol-eremus.flyff-local"
WORLD_ID = 91001
MODEL_ID = 92001
MODEL_KEY = f"0:{MODEL_ID}"
CUE_ID = 93001
IMAGE_ID = "client:Theme/FixtureHud.bmp"
ATLAS_ID = "client:FixtureHud.inc"
COLOR_KEY = 0xFFFF00FF
WORLD = "worlds/fixture"
TILE = f"{WORLD}/1-2"
MODEL = "models/marker.glb"
HUD = "media/hud.png"
KEYED = "media/keyed.png"


def selection():
    return {
        "world_id": WORLD_ID, "tile": [1, 2], "tile_radius": 0,
        "media": {
            "hud": [
                {"image": IMAGE_ID, "presentation": "ui", "at": [8, 8]},
                {"atlas": ATLAS_ID, "locale": "English", "frame": 0, "at": [40, 8]},
            ],
            "music": CUE_ID, "sfx": [CUE_ID],
        },
    }


def json_bytes(obj):
    return (json.dumps(obj, sort_keys=True, separators=(",", ":"), allow_nan=False) + "\n").encode()


def png(width, height, pixel, *, grayscale=False):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 0 if grayscale else 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def height(x, z):
    return 0.5 + x / 64 + z / 128


def mesh(terrain):
    if terrain:
        xz = [(0, 0), (128, 0), (0, 128), (128, 128)]
        positions = [(x, height(x, z), -z) for x, z in xz]
        gradient = (-2, 128, 1)
        normal = tuple(v / math.hypot(*gradient) for v in gradient)
        indices = [0, 1, 3, 0, 3, 2]
    else:
        positions = [(-1, 0, 0), (1, 0, 0), (0, 3, 0)]
        normal = (0, 0, 1)
        indices = [0, 1, 2]
    doc = {
        "asset": {"version": "2.0", "generator": "authored-loader-test"},
        "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "bufferViews": [], "accessors": [],
    }
    data = bytearray()

    def stream(rows, fmt, kind, target=34962):
        start = len(data)
        for row in rows:
            data.extend(struct.pack("<" + fmt, *row))
        idx = len(doc["accessors"])
        doc["bufferViews"].append({"buffer": 0, "byteOffset": start, "byteLength": len(data) - start, "target": target})
        doc["accessors"].append({"bufferView": idx, "componentType": 5123 if fmt == "H" else 5126,
                                 "count": len(rows), "type": kind})
        return idx

    attrs = {"POSITION": stream(positions, "3f", "VEC3")}
    doc["accessors"][0].update(min=list(map(min, zip(*positions))), max=list(map(max, zip(*positions))))
    attrs["NORMAL"] = stream([normal] * len(positions), "3f", "VEC3")
    pbr = {"metallicFactor": 0, "roughnessFactor": 1}
    if terrain:
        attrs["TEXCOORD_0"] = stream([(x / 128, z / 128) for x, z in xz], "2f", "VEC2")
        doc["nodes"][0]["translation"] = [128, 0, -256]
        doc.update(images=[{"uri": "pixel.png"}], textures=[{"source": 0}])
        pbr["baseColorTexture"] = {"index": 0}
    else:
        pbr["baseColorFactor"] = [0.9, 0.3, 0.1, 1]
    index = stream([(i,) for i in indices], "H", "SCALAR", 34963)
    doc["meshes"] = [{"primitives": [{"attributes": attrs, "indices": index, "material": 0}]}]
    doc["materials"] = [{"doubleSided": True, "pbrMetallicRoughness": pbr}]
    doc["buffers"] = [{"byteLength": len(data)}]
    return doc, bytes(data)


def glb(doc, data):
    text = json_bytes(doc)
    text += b" " * (-len(text) % 4)
    data += b"\0" * (-len(data) % 4)
    chunks = struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(data), b"BIN\0") + data
    return struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks


def world_catalog(root):
    folder = root / TILE
    folder.mkdir(parents=True)
    doc, data = mesh(True)
    doc["buffers"][0]["uri"] = "vertices.bin"
    (folder / "terrain.gltf").write_bytes(json_bytes(doc))
    (folder / "vertices.bin").write_bytes(data)
    (folder / "pixel.png").write_bytes(png(2, 2, lambda x, z: (64 + x * 40, 92 + z * 28, 72, 255)))
    (folder / "height.f32le").write_bytes(b"".join(struct.pack("<f", height(x, z))
                                                   for z in range(129) for x in range(129)))

    def placement(source, x, z, scale):
        y = height(x - 128, z - 256)
        return {"kind": "object", "source": source, "type_id": 0, "index": MODEL_ID, "modelKey": MODEL_KEY,
                "position": [x, y, z], "position_gltf": [x, y, -z], "rotation_gltf": [0, 0, 0, 1],
                "scale": scale}

    (folder / "objects.json").write_bytes(json_bytes([placement("lnd", 190, 315, [2, 3, 1])]))
    (root / WORLD / "dyo.json").write_bytes(json_bytes([placement("dyo", 196, 316, [1, 2, 3])]))
    meta = {"tile": [1, 2], "mpu": 1, "origin": [128, 0, 256], "origin_gltf": [128, 0, -256],
            "height": f"{TILE}/height.f32le", "heightRange": [0.5, 3.5], "layers": [],
            "objects": f"{TILE}/objects.json", "objectCount": 1}
    (folder / "tile.json").write_bytes(json_bytes(meta))
    return {
        "registry": {str(WORLD_ID): {"id": WORLD_ID, "folder": "WdFixture", "worldKey": "fixture"}},
        "terrain": {}, "waterFrames": [],
        "worlds": [{"key": "fixture", "source": "client", "path": "World/WdFixture/WdFixture.wld",
                    "worldIds": [str(WORLD_ID)], "descriptor": {"size": [2, 3], "mpu": 1},
                    "missingTileRuns": [[0, 0, 1], [1, 0, 1], [2, 0, 0]],
                    "tiles": [{"tile": [1, 2], "asset": f"{TILE}/terrain.gltf", "metadata": f"{TILE}/tile.json"}],
                    "sidecars": {".dyo": {"asset": f"{WORLD}/dyo.json", "count": 1},
                                 ".pat": None, ".rgn": None, ".wld.cnt": None}}],
    }


def model_catalog(root):
    (root / MODEL).parent.mkdir()
    (root / MODEL).write_bytes(glb(*mesh(False)))
    source = "Model/obj_FixtureMarker.o3d"
    binding = {"type": 0, "index": MODEL_ID, "source": source, "name": "FixtureMarker",
               "kind": "MODELTYPE_MESH", "scale": 7, "status": "ready", "asset": MODEL,
               "textureEx": 0, "parts": {}, "motions": {}}
    return {"bindings": {MODEL_KEY: binding}, "skeletons": {}, "clips": {},
            "meshes": {"client:" + source: {"source": source, "sourceRoot": "client",
                                             "variants": [{"asset": MODEL, "textureEx": 0, "chrSource": None}]}}}


def media_catalog(root):
    (root / "media").mkdir()
    for ref, background in [(HUD, (255, 0, 255, 255)), (KEYED, (0, 0, 0, 0))]:
        (root / ref).write_bytes(png(16, 16, lambda x, y: (24, 200, 196, 255) if 2 <= x <= y < 14 else background))
    page = {"imageId": IMAGE_ID, "size": [16, 16], "asset": KEYED, "keyArgb": COLOR_KEY}
    locale = {"pages": [page], "declaredFrames": 1,
              "frames": [{"page": 0, "size": [16, 16], "center": [4, 6],
                          "uv": [[1, 0], [0, 0], [1, 1], [0, 1]]}],
              "sampler": {"addressU": "repeat", "addressV": "repeat", "filter": "nearest"}}
    media = {"images": {IMAGE_ID: {"asset": HUD, "uiAsset": KEYED, "size": [16, 16], "hotspot": None,
                                   "variants": {f"0x{COLOR_KEY:08x}": KEYED}}},
             "atlases": {ATLAS_ID: {"locales": {"English": locale}}}, "cursorGroups": [],
             "audio": {}, "cues": {}, "defaultTables": {}}
    for kind, source, freq in [("music", "Music", 240), ("sfx", "Sound", 720)]:
        asset = f"media/{kind}.wav"
        with wave.open(str(root / asset), "wb") as wav:
            wav.setparams((1, 2, 24000, 0, "NONE", "not compressed"))
            wav.writeframes(b"".join(struct.pack("<h", int(1200 * math.sin(2 * math.pi * freq * i / 24000)))
                                     for i in range(2400)))
        source_id = f"client:{source}/Fixture.wav"
        table = f"client:Fixture{source}.inc"
        cue = {"id": CUE_ID, "sourceId": source_id, "asset": asset, "status": "bound", "filename": "Fixture.wav"}
        media["audio"][source_id] = {"asset": asset, "rate": 24000, "channels": 1, "frames": 2400}
        media["cues"][table] = {"kind": kind, "byId": {str(CUE_ID): cue}}
        media["defaultTables"][kind] = table
    return media


def table_catalog(root):
    (root / "tables").mkdir()
    ref = "tables/fixture.json"
    identity = {"source": "server", "path": "FixtureSheet.txt", "category": "items"}
    key = {"domain": "item", "id": 94001}
    data = {"columns": ["dwID", "name"], "originalColumns": ["dwID", "name"], "duplicateKeys": [],
            "records": [{"line": 2, "key": key, "values": [94001, "Fixture"], "references": {"dwID": key}}]}
    (root / ref).write_bytes(json_bytes({**identity, "schema": f"{SCHEMA}/table/v1", "data": data}))
    return {"files": [{**identity, "asset": ref, "status": "parsed", "count": 1, "semantics": "typed-fields"}]}


def generate(destination):
    root = Path(destination)
    root.mkdir(parents=True, exist_ok=False)
    (root / "catalogs").mkdir()
    catalogs = {}
    for name, build in [("worlds", world_catalog), ("models", model_catalog),
                        ("media", media_catalog), ("tables", table_catalog)]:
        ref = f"catalogs/{name}.json"
        catalogs[name] = ref
        (root / ref).write_bytes(json_bytes({"schema": f"{SCHEMA}/{name}/v1", **build(root)}))
    files = {}
    for path in root.rglob("*"):
        if path.is_file():
            data = path.read_bytes()
            files[path.relative_to(root).as_posix()] = {"sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)}
    manifest = {"schema": f"{SCHEMA}/v1", "profile": "US-v15", "loader_prefix": "flyff-local/",
                "fixture": "authored-loader-test", "coverage": {"state": "partial", "reasons": [
                    {"scope": "worlds", "reason": "Authored test supplies exactly one tile."}]},
                "catalogs": catalogs, "files": files}
    (root / "manifest.json").write_bytes(json_bytes(manifest))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="new pack directory (must not already exist)")
    parser.add_argument("--selection", type=Path, help="new selection JSON file outside the pack")
    args = parser.parse_args()
    if args.selection and (args.selection.exists() or args.selection.resolve().is_relative_to(args.destination.resolve())):
        parser.error("--selection must name a new file outside the pack")
    generate(args.destination)
    if args.selection:
        with args.selection.open("xb") as file:
            file.write(json_bytes(selection()))
