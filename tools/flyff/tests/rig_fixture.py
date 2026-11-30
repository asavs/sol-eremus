"""Add two synthetic skinned triangles and one CHR-order motion to the smoke fixture."""

import hashlib
import json
from pathlib import Path
import struct

from tools.flyff.tests import smoke_pack


PLAYER = "5:95001"
PARTS = {"Upper": "models/rig/top.glb", "Lower": "models/rig/bottom.glb"}
MOTION = "motions/motion.glb"
CHR = "Model/Fixture.chr"
TOKEN = "MTI_FIXTURE"


def scene(kind):
    if kind == "motion":
        doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": []}], "nodes": [],
               "bufferViews": [], "accessors": []}
        data = bytearray()
    else:
        doc, raw = smoke_pack.mesh(False)
        data = bytearray(raw)
        delta = -1.1 if kind == "Upper" else 1.1
        for i in range(3):
            x, = struct.unpack_from("<f", data, 12*i)
            struct.pack_into("<f", data, 12*i, x + delta)
        acc = doc["accessors"][0]
        acc["min"][0] += delta
        acc["max"][0] += delta
        doc["nodes"][0]["skin"] = 0

    def add(rows, fmt, shape, component=5126, target=None):
        data.extend(b"\0" * (-len(data) % 4))
        offset = len(data)
        for row in rows:
            data.extend(struct.pack("<" + fmt, *row))
        views, accs = doc["bufferViews"], doc["accessors"]
        accs.append({"bufferView": len(views), "componentType": component, "type": shape, "count": len(rows)})
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(data)-offset})
        if target:
            views[-1]["target"] = target
        return len(accs)-1

    root = len(doc["nodes"])
    doc["nodes"].extend([{"name": "fixture_root", "children": [root+1]}, {"name": "fixture_tip"}])
    doc["scenes"][0]["nodes"].append(root)
    identity = (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1)
    doc["skins"] = [{"skeleton": root, "joints": [root, root+1],
                     "inverseBindMatrices": add([identity]*2, "16f", "MAT4")}]
    if kind == "motion":
        t = add([(0,), (0.5,), (1,)], "f", "SCALAR")
        doc["accessors"][t].update(min=[0], max=[1])
        pos = add([(0,0,0), (0.6,0,0), (0,0,0)], "3f", "VEC3")
        doc["animations"] = [{"name": "fixture_sway", "channels": [{"sampler": 0, "target": {
            "node": root+1, "path": "translation"}}], "samplers": [{"input": t, "output": pos}]}]
    else:
        attrs = doc["meshes"][0]["primitives"][0]["attributes"]
        attrs["JOINTS_0"] = add([(1,0,0,0)]*3, "4H", "VEC4", 5123, 34962)
        attrs["WEIGHTS_0"] = add([(1,0,0,0)]*3, "4f", "VEC4", 5126, 34962)
    doc["buffers"] = [{"byteLength": len(data)}]
    return doc, data


def generate(destination):
    root = Path(destination)
    smoke_pack.generate(root)
    path = root / "catalogs/models.json"
    cat = json.loads(path.read_bytes())
    parts = {}
    for tag, ref in PARTS.items():
        (root/ref).parent.mkdir(parents=True, exist_ok=True)
        (root/ref).write_bytes(smoke_pack.glb(*scene(tag)))
        source = f"Model/Fixture{tag}.o3d"
        parts[tag] = {"asset": ref, "source": source, "chrSource": CHR, "sex": "male", "motionBinding": PLAYER}
        cat["meshes"]["client:" + source] = {"variants": [{"asset": ref, "chrSource": CHR, "textureEx": 0}]}
    (root/MOTION).parent.mkdir()
    (root/MOTION).write_bytes(smoke_pack.glb(*scene("motion")))
    ani = "Model/MotionFromAnotherBasename.ani"
    cat["bindings"][PLAYER] = {"type": 5, "index": 95001, "status": "ready", "kind": "MODELTYPE_ANIMATED_MESH",
                               "asset": None, "scale": 1, "source": None, "modular": True, "symbol": "MI_MALE",
                               "chrSource": CHR, "parts": parts, "motions": {TOKEN: {
                                   "asset": MOTION, "token": ["exact_alias"], "source": ani, "id": 11}}}
    cat["clips"]["client:" + ani] = {"decoded": None, "bindings": [{"asset": MOTION, "chrSource": CHR}]}
    path.write_bytes(smoke_pack.json_bytes(cat))
    manifest = root/"manifest.json"
    d = json.loads(manifest.read_bytes())
    for f in [path, root/MOTION, *(root/r for r in PARTS.values())]:
        b = f.read_bytes()
        d["files"][f.relative_to(root).as_posix()] = {"bytes": len(b), "sha256": hashlib.sha256(b).hexdigest()}
    manifest.write_bytes(smoke_pack.json_bytes(d))
    return {**smoke_pack.selection(), "player": PLAYER, "parts": list(PARTS), "motions": [TOKEN],
            "idle_motion": TOKEN, "walk_motion": TOKEN}
