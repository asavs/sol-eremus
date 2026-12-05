"""Bind a verified whole.py model catalog to Kaigen's offline glTF cooker."""

import hashlib
import json
import math
import re
import struct
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath


def _require(test, message):
    if not test:
        raise ValueError(message)


def typed_key(key):
    _require(isinstance(key, str) and re.fullmatch(r"(0|[1-9][0-9]*):(0|[1-9][0-9]*)", key),
             f"invalid typed modelKey: {key!r}")
    ids = tuple(map(int, key.split(":")))
    _require(max(ids) <= 0xffffffff, f"modelKey exceeds u32: {key}")
    return ids


def _glb(path):
    with path.open("rb") as f:
        header = f.read(20)
        _require(len(header) == 20, f"{path.name}: truncated GLB")
        magic, version, total, size, kind = struct.unpack("<4sIII4s", header)
        _require(magic == b"glTF" and version == 2 and kind == b"JSON" and
                 total == path.stat().st_size and size <= total - 28, f"{path.name}: invalid GLB")
        doc = json.loads(f.read(size))
        header = f.read(8)
        length, kind = struct.unpack("<I4s", header)
        _require(kind == b"BIN\0" and f.tell() + length == total, f"{path.name}: invalid BIN")
        blob = f.read(length)
    buffers = doc.get("buffers", [])
    _require(len(buffers) == 1 and "uri" not in buffers[0] and
             0 <= len(blob) - buffers[0]["byteLength"] <= 3, f"{path.name}: expected one embedded buffer")
    return doc, blob


def _write_glb(path, doc, blob):
    doc["buffers"][0]["byteLength"] = len(blob)
    text = json.dumps(doc, ensure_ascii=True, allow_nan=False, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    pad = b"\0" * (-len(blob) % 4)
    with path.open("wb") as f:
        f.write(struct.pack("<4sIII4s", b"glTF", 2, 28 + len(text) + len(blob) + len(pad), len(text), b"JSON"))
        f.write(text)
        f.write(struct.pack("<I4s", len(blob) + len(pad), b"BIN\0"))
        f.write(blob)
        f.write(pad)


def _index(items, index, label):
    _require(type(index) is int and 0 <= index < len(items), f"invalid {label} index: {index}")
    return items[index]


def _rig(doc, blob):
    skins = doc.get("skins", [])
    _require(len(skins) == 1, "expected one authoritative CHR skin")
    nodes = doc["nodes"]
    joints = skins[0]["joints"]
    _require(joints and len(joints) == len(set(joints)), "duplicate or missing CHR joints")
    order = {node: i for i, node in enumerate(joints)}
    parents = {}
    helpers = {}
    for i, node in enumerate(nodes):
        for child in node.get("children", []):
            _require(child not in parents, "multiple glTF parents")
            parents[child] = i
        extras = node.get("extras", {})
        if extras.get("role") == "affineParent":
            index = extras.get("sourceJointIndex")
            joint = _index(joints, index, "affine helper source joint")
            _require(i not in order and index not in helpers and node.get("children") == [joint]
                     and "mesh" not in node and "skin" not in node and isinstance(node.get("name"), str)
                     and node["name"], "invalid or ambiguous affine helper")
            helpers[index] = i
    declared = doc.get("extras", {}).get("flyffRig", {}).get("skeleton", {}).get("affineParents")
    if declared is not None:
        _require(declared == {str(index): nodes[h]["name"] for index, h in helpers.items()},
                 "affine helper identity differs from rig metadata")
    acc = _index(doc["accessors"], skins[0]["inverseBindMatrices"], "inverse bind accessor")
    _require(acc["count"] == len(joints) and acc["type"] == "MAT4" and acc["componentType"] == 5126
             and "sparse" not in acc, "invalid CHR inverse bind matrix accessor")
    view = _index(doc["bufferViews"], acc["bufferView"], "inverse bind view")
    base, step, start = view.get("byteOffset", 0), view.get("byteStride", 64), acc.get("byteOffset", 0)
    _require(view["buffer"] == 0 and base >= 0 and step >= 64 and start >= 0 and
             start + (len(joints)-1)*step + 64 <= view["byteLength"] <= len(blob)-base, "invalid inverse bind span")
    signature = []
    for i, nodeid in enumerate(joints):
        node = _index(nodes, nodeid, "joint")
        bind = struct.unpack_from("<16f", blob, base + start + i*step)
        _require(all(map(math.isfinite, bind)), "nonfinite inverse bind")
        path = []
        seen = {nodeid}
        parent = parents.get(nodeid)
        while parent is not None and parent not in order:
            _require(parent not in seen, "cyclic glTF joint ancestry")
            seen.add(parent)
            extra = nodes[parent]
            e = extra.get("extras", {})
            path.append((extra.get("name"), e.get("role"), e.get("sourceJointIndex"), parent == skins[0].get("skeleton"),
                         tuple(tuple(extra.get(k, d)) for k, d in _LOCAL)))
            parent = parents.get(parent)
        local = tuple(tuple(node.get(k, d)) for k, d in _LOCAL)
        name = node.get("name")
        _require(isinstance(name, str) and name, "unnamed CHR joint")
        extras = node.get("extras", {})
        source_index = extras.get("sourceJointIndex", i)
        _require(type(source_index) is int and source_index == i, "named joint has wrong CHR index")
        signature.append((name, extras.get("sourceJointName"), nodeid == skins[0].get("skeleton"),
                          order.get(parent, -1), tuple(path), local, bind))
    targets = joints + [helpers[index] for index in sorted(helpers)]
    _require(len({nodes[i]["name"] for i in targets}) == len(targets), "ambiguous CHR joint/helper names")
    return tuple(signature), targets


_LOCAL = (("matrix", ()), ("translation", (0, 0, 0)), ("rotation", (0, 0, 0, 1)), ("scale", (1, 1, 1)))


def _local_matrix(node):
    if "matrix" in node:
        return node["matrix"]
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    sx, sy, sz = node.get("scale", (1, 1, 1))
    return ((1-2*(y*y+z*z))*sx, 2*(x*y+z*w)*sx, 2*(x*z-y*w)*sx, 0,
            2*(x*y-z*w)*sy, (1-2*(x*x+z*z))*sy, 2*(y*z+x*w)*sy, 0,
            2*(x*z+y*w)*sz, 2*(y*z-x*w)*sz, (1-2*(x*x+y*y))*sz, 0,
            *node.get("translation", (0, 0, 0)), 1)


def _promote_helpers(doc, binary, rig):
    """Keep skin indices intact; Kaigen drops non-skin tracks above its first joint."""
    signature, targets = rig
    skin = doc["skins"][0]
    joints = skin["joints"]
    helpers = targets[len(joints):]
    if not helpers:
        return
    offset = len(binary) + (-len(binary) % 4)
    binary.extend(b"\0" * (offset - len(binary)))
    matrices = [entry[-1] for entry in signature]
    for h in helpers:
        j = doc["nodes"][h]["extras"]["sourceJointIndex"]
        local, inverse = _local_matrix(doc["nodes"][joints[j]]), matrices[j]
        # G_joint = G_helper * L_joint, so inverse(G_helper) = L_joint * inverse(G_joint).
        matrices.append(tuple(sum(local[k*4+r] * inverse[c*4+k] for k in range(4))
                              for c in range(4) for r in range(4)))
    for matrix in matrices:
        binary.extend(struct.pack("<16f", *matrix))
    view = len(doc["bufferViews"])
    doc["bufferViews"].append({"buffer": 0, "byteOffset": offset, "byteLength": len(matrices)*64})
    skin["inverseBindMatrices"] = len(doc["accessors"])
    doc["accessors"].append({"bufferView": view, "componentType": 5126, "type": "MAT4", "count": len(matrices)})
    skin["joints"] = [*joints, *helpers]


def _mesh(doc, ref):
    meshes = doc.get("meshes", [])
    _require(meshes and any("mesh" in n for n in doc.get("nodes", [])), f"{ref}: expected a render mesh")
    for mesh in meshes:
        _require(mesh.get("primitives"), f"{ref}: no draw primitives")
        for prim in mesh["primitives"]:
            _require("POSITION" in prim["attributes"] and prim.get("mode", 4) == 4, f"{ref}: expected triangle geometry")
            _index(doc.get("materials", []), prim.get("material"), "source material")


def _pick_stream(data, offset, count, stride, fmt):
    row = struct.Struct("<" + fmt)
    _require(count >= 0 and stride >= row.size and 0 <= offset <= len(data)
             and (not count or offset + (count-1)*stride + row.size <= len(data)), "invalid top-pick vertex stream")
    return [row.unpack_from(data, offset + i*stride) for i in range(count)]


def validate_top_pick_mesh(pack, ref, geometry):
    """Object3D.cpp:2380–2390 picks a skin vertex by its source's one physique joint, ignoring the 2-link blend:
    the runtime follows each render vertex's first influence, so that must be the physique joint."""
    doc, data = _glb(pack.path(ref))
    lod, = [lod for lod in geometry["lods"] if lod["level"] == 0]
    parts = [p for p in lod["objects"] if p["type"] == 1 and any(d["triangles"] for d in p["draws"])]
    nodes = [n for n in doc["nodes"] if "mesh" in n and "skin" in n]
    _require(len(parts) == len(nodes), f"{ref}: missing native top-pick skin or render skin")
    if not nodes:
        return
    raw = memoryview(pack.path(geometry["buffer"]).read_bytes())

    def attr(index, kind, formats):
        a = _index(doc["accessors"], index, "top-pick accessor")
        fmt = formats.get(a["componentType"])
        _require(fmt and a["type"] == kind and not a.get("normalized") and "sparse" not in a,
                 f"{ref}: unsupported top-pick accessor")
        v = _index(doc["bufferViews"], a["bufferView"], "top-pick bufferView")
        start = v.get("byteOffset", 0)
        _require(v["buffer"] == 0 and 0 <= start <= start+v["byteLength"] <= len(data), f"{ref}: bad top-pick view")
        return _pick_stream(memoryview(data)[start:start+v["byteLength"]], a.get("byteOffset", 0), a["count"],
                            v.get("byteStride", struct.calcsize("<"+fmt)), fmt)

    for node in nodes:
        obj_id = node.get("extras", {}).get("sourceObjectID")
        matches = [part for part in parts if part["objectId"] == obj_id]
        _require(len(matches) == 1, f"{ref}: cannot identify native top-pick skin")
        part = matches[0]
        parts.remove(part)

        def native(name, fmt):
            v = part["buffers"][name]
            _require(v, f"{ref}: missing top-pick {name}")
            return _pick_stream(raw, v["byteOffset"], v["count"], v["byteStride"], fmt)

        positions, faces = native("vertices", "3f"), native("triangles", "3H")
        source, physique = native("vertexToSource", "H"), native("sourcePhysiqueJoint", "i")
        primitives = _index(doc["meshes"], node["mesh"], "top-pick mesh")["primitives"]
        draws = [d for d in part["draws"] if d["triangles"]]
        _require(len(primitives) == len(draws), f"{ref}: top-pick primitive count mismatch")
        joint_count = len(_index(doc["skins"], node["skin"], "top-pick skin")["joints"])
        for draw, prim in zip(draws, primitives):
            a = prim["attributes"]
            _require("JOINTS_1" not in a and "WEIGHTS_1" not in a and not prim.get("targets"),
                     f"{ref}: unsupported top-pick skin influences")
            vb = attr(a["POSITION"], "VEC3", {5126: "3f"})
            joints = attr(a["JOINTS_0"], "VEC4", {5123: "4H"})
            weights = attr(a["WEIGHTS_0"], "VEC4", {5126: "4f"})
            ib = attr(prim["indices"], "SCALAR", {5123: "H", 5125: "I"})
            start, count = draw["firstIndex"], draw["triangles"]
            _require(start >= 0 and start % 3 == 0 and start//3 + count <= len(faces) and len(ib) == 3*count
                     and len(vb) == len(joints) == len(weights), f"{ref}: top-pick draw mismatch")
            for i, (idx,) in enumerate(ib):
                old = faces[(start+i)//3][i%3]
                src, = _index(source, old, "top-pick source vertex")
                j, = _index(physique, src, "top-pick physique")
                _require(0 <= j < joint_count and _index(vb, idx, "top-pick render vertex") ==
                         _index(positions, old, "top-pick native vertex") and
                         joints[idx][0] == j and weights[idx][0] > 0 and
                         all(k < joint_count for k, w in zip(joints[idx], weights[idx]) if w),
                         f"{ref}: top-pick render vertex differs from its native single-joint physique")


def _native_opacity(doc, geometry):
    if "flyffO3D" not in doc.get("extras", {}):
        return
    normal, special = set(), set()
    rigid = {}
    if geometry:
        for lod in geometry.get("lods", []):
            if lod["level"] == 0:
                for obj in lod["objects"]:
                    rigid.setdefault(obj["objectId"], set()).add(obj["typeFlags"])
    for node in doc["nodes"]:
        if "mesh" not in node:
            continue
        object_id = node.get("extras", {}).get("sourceObjectID")
        # RenderNormal bypasses SetState for native additive light objects (typeFlags bit 31).
        ordinary = "skin" in node or rigid.get(object_id) == {0}
        slots = normal if ordinary else special
        slots.update(p["material"] for p in doc["meshes"][node["mesh"]]["primitives"])
    for index in normal - special:
        material = doc["materials"][index]
        extras = material.get("extras", {})
        flags, amount = extras.get("flyffEffectFlags"), extras.get("flyffAmount")
        if type(flags) is not int or flags not in (0, 2, 4, 6) or type(amount) is not int:
            continue
        opacity = bool(flags & 2)
        if opacity:
            _require(0 <= amount <= 255, "invalid native opacity amount")
        factor = material.setdefault("pbrMetallicRoughness", {}).setdefault("baseColorFactor", [1, 1, 1, 1])
        factor[3] = amount / 255 if opacity else 1
        if opacity and amount == 255:
            material.update(alphaMode="MASK", alphaCutoff=176/255)
        else:
            material["alphaMode"] = "BLEND" if opacity else "OPAQUE"
            material.pop("alphaCutoff", None)


def _clip(doc):
    anims = doc.get("animations", [])
    _require(not doc.get("meshes") and len(anims) == 1 and anims[0].get("channels"),
             "expected a meshless CHR motion GLB with one named clip")
    _require(isinstance(anims[0].get("name"), str) and anims[0]["name"], "unnamed CHR motion")
    return anims[0]


def _motion_times(doc, binary):
    anim = _clip(doc)
    duration = 0.0
    for index in {s["input"] for s in anim["samplers"]}:
        acc = _index(doc["accessors"], index, "timestamp accessor")
        _require(acc["type"] == "SCALAR" and acc["componentType"] == 5126 and acc["count"] > 0
                 and "sparse" not in acc, "invalid CHR timestamps")
        view = _index(doc["bufferViews"], acc["bufferView"], "timestamp view")
        base, offset, stride = view.get("byteOffset", 0), acc.get("byteOffset", 0), view.get("byteStride", 4)
        end = offset + (acc["count"] - 1) * stride
        _require(view["buffer"] == 0 and stride >= 4 and min(offset, base) >= 0 and
                 end + 4 <= view["byteLength"] <= len(binary) - base, "invalid CHR timestamp span")
        first, = struct.unpack_from("<f", binary, base+offset)
        last, = struct.unpack_from("<f", binary, base+end)
        _require(first == 0 and math.isfinite(last) and last >= first, "invalid CHR time domain")
        duration = max(duration, last)
    rig = doc.get("extras", {}).get("flyffRig")
    if rig is None:
        return duration, -1.0
    _require(rig.get("schema") == "flyff-rig-events-v1", "unknown CHR motion metadata")
    declared = [row for row in rig["clips"] if row["name"] == anim["name"]]
    _require(len(declared) == 1 and math.isclose(declared[0]["durationSeconds"], duration,
             rel_tol=1e-6, abs_tol=1e-7), "motion metadata does not match the clip")
    hits = []
    for attr in declared[0]["attributes"]:
        if attr["flags"] & 1:
            t = attr["seconds"]
            _require(math.isfinite(t) and 0 <= t <= duration + 1e-6, "hit marker outside clip")
            hits.append(t)
    return duration, min(hits, default=-1.0)


def _motion_clock(doc, binary):
    """A clip's CModel clock: m_fPerSlerp, m_nMaxFrame (Bone.cpp:530-535) and its MA_HIT keys with their float
    frames (Bone.h:162-168). A clip without event metadata gets CMotion's default rate 0.5 (Bone.cpp:462), one key
    per 30th of a second and no marker."""
    duration, _ = _motion_times(doc, binary)
    rig = doc.get("extras", {}).get("flyffRig")
    if rig is None:
        return 0.5, round(duration * 30) + 1, []
    clip, = [row for row in rig["clips"] if row["name"] == _clip(doc)["name"]]
    rate, frames = clip.get("sourceFramesPerTick"), clip.get("sourceFrameCount")
    _require(type(frames) is int and frames > 0 and isinstance(rate, (int, float)) and math.isfinite(rate) and rate > 0,
             "motion metadata lacks the clip's frame count and rate")
    marks = []
    for attr in clip["attributes"]:
        if attr["flags"] & 1:
            key, frame = attr.get("index"), attr.get("frame")
            _require(type(key) is int and 0 <= key < frames and isinstance(frame, (int, float)) and
                     math.isfinite(frame), "hit marker without its key and frame")
            marks.append((key, float(frame)))
    return float(rate), frames, sorted(marks)


def _attach(doc, binary, rig, motion, data, alias, by_name=False):
    signature, nodes = rig
    other, targets = _rig(motion, data)
    if by_name:
        # independent exports of one CHR may order its nodes differently; the names are the binding
        def keyed(sig):
            return {row[0]: (sig[row[3]][0] if row[3] >= 0 else None, tuple(c[0] for c in row[4]),
                             row[5], row[6]) for row in sig}
        _require(keyed(signature) == keyed(other),
                 "motion CHR differs in joint names, parents, chain or binds")
        mine = {doc["nodes"][n]["name"]: n for n in nodes}
        target_map = {t: mine[motion["nodes"][t]["name"]] for t in targets}
    else:
        _require(signature == other, "motion CHR differs in joint order, names, parents or binds")
        target_map = dict(zip(targets, nodes, strict=True))
    anim = _clip(motion)
    accmap, viewmap = {}, {}

    def copy_accessor(old):
        if old not in accmap:
            a = _index(motion["accessors"], old, "motion accessor").copy()
            _require("sparse" not in a and a["componentType"] == 5126, "unsupported CHR track accessor")
            v = a["bufferView"]
            if v not in viewmap:
                view = _index(motion["bufferViews"], v, "track view").copy()
                off, n = view.get("byteOffset", 0), view["byteLength"]
                _require(view["buffer"] == 0 and 0 <= off <= len(data) - n and n > 0, "invalid CHR track span")
                binary.extend(b"\0" * (-len(binary) % 4))
                view["byteOffset"] = len(binary)
                binary.extend(data[off:off+n])
                viewmap[v] = len(doc["bufferViews"])
                doc["bufferViews"].append(view)
            a["bufferView"] = viewmap[v]
            accmap[old] = len(doc["accessors"])
            doc["accessors"].append(a)
        return accmap[old]

    channels = []
    for channel in anim["channels"]:
        target = channel["target"]
        _require(target.get("node") in target_map and target["path"] in {"translation", "rotation", "scale"},
                 "CHR animation targets an unbound non-joint or unsupported property")
        _index(anim["samplers"], channel["sampler"], "motion sampler")
        channels.append({**channel, "target": {**target, "node": target_map[target["node"]]}})
    samplers = [{**s, "input": copy_accessor(s["input"]), "output": copy_accessor(s["output"])} for s in anim["samplers"]]
    doc.setdefault("animations", []).append({**anim, "name": alias, "channels": channels, "samplers": samplers})


def _alias(ref):
    return "ff_" + hashlib.sha256(ref.encode("utf-8")).hexdigest()[:24]


def _str(value):
    if value is None:
        return "NULL"
    return '"' + "".join(chr(b) if 32 <= b <= 126 and chr(b) not in '"\\?' else f"\\{b:03o}" for b in value.encode()) + '"'


@dataclass
class Plan:
    bindings: list = field(default_factory=list)
    draws: list = field(default_factory=list)
    motions: list = field(default_factory=list)
    jobs: dict = field(default_factory=dict)
    assemblies: dict = field(default_factory=dict)
    geometry: dict = field(default_factory=dict)
    pick_boxes: dict = field(default_factory=dict)


def _tokens(value, name):
    _require(isinstance(value, list) and all(isinstance(x, str) and x for x in value)
             and len(set(value)) == len(value), f"{name} must be a list of distinct strings")
    return value


def _interaction_box(pack, meshes, elements, cache):
    boxes = []
    for source, asset in elements:
        mesh = meshes.get("client:" + (source or "").casefold(), {})
        ref = mesh.get("geometry")
        _require(ref and any(v.get("asset") == asset for v in mesh["variants"]),
                 f"{asset}: missing verified client O3D for interaction bounds")
        identity = (ref, source.casefold())
        if identity not in cache:
            geo = pack.json(ref)
            _require(geo.get("schema") == "sol-eremus.flyff-local/model-geometry/v1" and
                     geo.get("sourceRoot") == "client" and geo.get("source", "").casefold() == identity[1] and
                     geo.get("basis") == "right-handed Y-up, source units; reflected Z, reversed triangle winding",
                     f"{ref}: wrong client geometry for interaction bounds")
            b = geo.get("bounds")
            _require(isinstance(b, list) and len(b) == 6 and all(type(x) in (int, float) and
                     abs(x) <= 3.4028234663852886e38 for x in b) and all(b[i] <= b[i+3] for i in range(3)),
                     f"{ref}: invalid native interaction bounds")
            cache[identity] = b
        boxes.append(cache[identity])
    # CModelObject::LoadElement (ModelObject.cpp:735-744) expands the model box in part-local coordinates.
    return tuple((min if i < 3 else max)(b[i] for b in boxes) for i in range(6))


def _plan(pack, keys, selection, *, pick_boxes=False):
    models = pack.catalog("models")
    catalog = models["bindings"]
    player = selection.get("player")
    wanted = set(keys)
    if player is not None:
        wanted.add(player)
    selected_motions = selection.get("model_motions", {})
    _require(isinstance(selected_motions, dict), "model_motions must map typed model keys to MTI tokens")
    for key in selected_motions:
        typed_key(key)
        _require(key in catalog, f"model_motions requests unknown binding: {key}")
        wanted.add(key)
    for key in wanted:
        typed_key(key)
    plan = Plan()
    pick_types, meshes, box_cache = set(), {}, {}
    if pick_boxes:
        symbols = pack.tables["server", "define.h"]["data"]["symbols"]
        pick_types = {symbols["OT_MOVER"], symbols["OT_ITEM"]}
        meshes = {k.casefold(): m for k, m in models["meshes"].items()}
    for key in sorted(wanted, key=typed_key):
        typ, idx = typed_key(key)
        row = catalog.get(key, {})
        status = "ambiguous" if row.get("ambiguous") else row.get("status", "missing")
        if row:
            _require(row.get("type", typ) == typ and row.get("index", idx) == idx, f"{key}: binding identity mismatch")
        first = len(plan.draws)
        sources = []
        if status in ("ready", "incomplete"):
            if row.get("modular"):
                slots = selection.get("parts") if key == player else None
                if slots is None:
                    slots = ["Hair01", "Head01", "Upper", "Lower", "Hand", "Foot"]
                _require(isinstance(slots, list) and slots, f"{key}: missing selected player parts")
                sex = {"MI_MALE": "male", "MI_FEMALE": "female"}.get(row.get("symbol"))
                for slot in slots:
                    owner, tag = (key, slot) if isinstance(slot, str) else (slot["binding"], slot["slot"])
                    typed_key(owner)
                    owner_row = catalog.get(owner, {})
                    part = owner_row.get("parts", {}).get(tag, {})
                    if not sex:
                        sex = part.get("sex")
                    ok = (not owner_row.get("ambiguous") and part.get("asset") and sex in ("male", "female") and
                          part.get("sex") == sex and part.get("motionBinding") == key and row.get("chrSource") and
                          part.get("chrSource") == row["chrSource"])
                    if not ok:
                        _require(key != player, f"{key}: missing or incompatible player part {owner}/{tag}")
                        sources.clear()
                        break
                    sources.append((-1, f"{owner}/{tag}", part["asset"], part.get("source")))
                _require(len({s[1] for s in sources}) == len(sources), f"{key}: duplicate part")
            elif row.get("asset"):
                sources.append((-1, None, row["asset"], row.get("source")))
                for variant, ref in sorted(row.get("textureVariants", {}).items()):
                    _require(variant in {str(i) for i in range(8)}, f"{key}: invalid texture variant")
                    if ref:
                        sources.append((int(variant), None, ref, row.get("source")))
        if sources and typ in pick_types:
            plan.pick_boxes[typ, idx] = _interaction_box(pack, meshes, {(s, r) for _, _, r, s in sources}, box_cache)
        _require(key != player or bool(sources), f"{key}: player model unavailable ({status})")
        motions = _tokens(selection.get("motions", selected_motions.get(key, [])) if key == player
                          else selected_motions.get(key, []), f"{key} motions")
        _require(not motions or sources, f"{key}: motion requested for non-renderable model")
        by_id = {}
        if motions:
            for entry in row.get("motions", {}).values():
                if entry.get("id") is not None:
                    by_id.setdefault(entry["id"], set()).add(entry.get("asset"))
        for variant, slot, ref, _ in sources:
            _require(ref.endswith(".glb"), f"{key}: expected render GLB")
            render_key = pack.key(ref)
            jobs = plan.jobs.setdefault(ref, {})
            if slot is not None:
                plan.assemblies.setdefault(ref, set()).add(key)
            start = len(plan.motions)
            for token in motions:
                m = row.get("motions", {}).get(token)
                _require(m and m.get("asset") and m.get("source") and row.get("chrSource"), f"{key}/{token}: unbound MTI")
                mref = m["asset"]
                pack.key(mref)
                alias = _alias(mref)
                jobs[mref] = alias
                ident = m.get("id")
                _require(ident is None or type(ident) is int and 0 <= ident <= 0xffffffff, f"{key}/{token}: bad motion id")
                path = str(PurePosixPath(render_key).with_suffix("") / (alias + ".hza"))
                native = m.get("token", [])
                _require(isinstance(native, list) and len(native) <= 1 and all(isinstance(v, str) for v in native),
                         f"{key}/{token}: ambiguous native motion alias")
                plan.motions.append((token, ident, native[0] if native else None, m["source"], path,
                                     by_id.get(ident) == {mref}, mref))
            plan.draws.append((variant, slot, render_key, start, len(motions)))
        plan.bindings.append((typ, idx, status, first, len(sources)))
    for mesh in models.get("meshes", {}).values():
        if mesh.get("geometry"):
            for variant in mesh["variants"]:
                ref = variant.get("asset")
                if ref in plan.jobs:
                    _require(plan.geometry.setdefault(ref, mesh["geometry"]) == mesh["geometry"],
                             f"conflicting geometry descriptors for {ref}")
    return plan


def prepare_models(pack, keys, selection):
    plan = _plan(pack, keys, selection, pick_boxes="gameplay" in selection)
    tables = []
    def emit(ctype, name, rows):
        tables.append(f"static const {ctype} {name}[] = {{\n" + "".join("  {" + row + "},\n" for row in rows) + "  {0}\n};")
    timings = {}
    motions = []
    marks = []
    for t, i, a, s, p, unique, ref in plan.motions:
        if ref not in timings:
            doc, binary = _glb(pack.path(ref))
            rate, frames, keyed = _motion_clock(doc, binary)
            timings[ref] = (*_motion_times(doc, binary), rate, frames, keyed,
                            f"ff_motion_marks+{len(marks)}" if keyed else "NULL")
            marks += [f"{key},{frame:.9e}f" for key, frame in keyed]
        duration, hit, rate, frames, keyed, table = timings[ref]
        motions.append(f"{_str(t)},{i or 0}u,{int(i is not None)},{_str(a)},{_str(s)},{_str(p)},{int(unique)},"
                       f"{duration:.9e}f,{hit:.9e}f,{rate:.9e}f,{frames},{table},{len(keyed)}u")
    emit("FfMotionMark", "ff_motion_marks", marks)
    emit("FfMotionDef", "ff_motion_defs", motions)
    emit("FfDrawDef", "ff_draw_defs", [f"{v},{_str(s)},{_str(p)},{a}u,{n}u" for v, s, p, a, n in plan.draws])
    rows = []
    for t, i, s, a, n in plan.bindings:
        row = f"{t}u,{i}u,{_str(s)},{a}u,{n}u"
        if (t, i) in plan.pick_boxes:
            name = f"ff_interaction_box_{t}_{i}"
            box = plan.pick_boxes[t, i]
            lo, hi = (",".join(f"{x:.9e}f" for x in xyz) for xyz in (box[:3], box[3:]))
            tables.append(f"static const aabb {name} = {{.min={{{lo}}},.max={{{hi}}}}};")
            row += f",&{name}"
        else:
            row += ",NULL"
        rows.append(row)
    emit("FfBindingDef", "ff_binding_defs", rows)
    player = selection.get("player")
    typ, idx = typed_key(player) if player is not None else (0, 0)
    tables += [f"static const b32 ff_has_player = {int(player is not None)};",
               f"static const u32 ff_player_type = {typ}u, ff_player_index = {idx}u;"]
    return "\n".join(tables) + "\n", set(plan.jobs)


def stage_models(pack, keys, selection, staged_pack_root):
    plan = _plan(pack, keys, selection)
    signatures = {}
    for ref, clips in plan.jobs.items():
        source = pack.path(ref)
        doc, data = _glb(source)
        _mesh(doc, ref)
        _native_opacity(doc, pack.json(plan.geometry[ref]) if ref in plan.geometry else None)
        prefix = _alias(ref)
        for table in ("materials", "images"):
            for i, item in enumerate(doc.get(table, [])):
                item["name"] = f"{prefix}_{table}_{i}"
        binary = bytearray(data[:doc["buffers"][0]["byteLength"]])
        if clips or ref in plan.assemblies:
            sig = _rig(doc, data)
            _require(any("skin" in n and "mesh" in n for n in doc["nodes"]),
                     f"{ref}: cannot apply CHR animation to an unskinned mesh")
            for key in plan.assemblies.get(ref, ()):
                _require(signatures.setdefault(key, sig[0]) == sig[0], f"{key}: part CHR mismatch in {ref}")
        if clips:
            existing = {a.get("name") for a in doc.get("animations", [])}
            for mref, alias in clips.items():
                _require(alias not in existing and PurePosixPath(ref).stem != alias, "Kaigen clip name collision")
                motion, buf = _glb(pack.path(mref))
                _attach(doc, binary, sig, motion, buf, alias)
                existing.add(alias)
        if clips or ref in plan.assemblies:
            _promote_helpers(doc, binary, sig)
        dest = Path(staged_pack_root) / ref
        _require(dest.resolve() != source.resolve(), "cook views must not modify the manifest pack")
        dest.parent.mkdir(parents=True, exist_ok=True)
        # Replace the staged file, even if the staging implementation used a hard link.
        tmp = dest.with_suffix(".tmp")
        _write_glb(tmp, doc, binary)
        tmp.replace(dest)
