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
    for i, node in enumerate(nodes):
        for child in node.get("children", []):
            _require(child not in parents, "multiple glTF parents")
            parents[child] = i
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
            path.append(tuple(tuple(extra.get(k, d)) for k, d in _LOCAL))
            parent = parents.get(parent)
        local = tuple(tuple(node.get(k, d)) for k, d in _LOCAL)
        name = node.get("name")
        _require(isinstance(name, str) and name, "unnamed CHR joint")
        signature.append((name, order.get(parent, -1), tuple(path), local, bind))
    _require(len({s[0] for s in signature}) == len(joints), "ambiguous CHR joint names")
    return tuple(signature), joints


_LOCAL = (("matrix", ()), ("translation", (0, 0, 0)), ("rotation", (0, 0, 0, 1)), ("scale", (1, 1, 1)))


def _mesh(doc, ref):
    meshes = doc.get("meshes", [])
    _require(meshes and any("mesh" in n for n in doc.get("nodes", [])), f"{ref}: expected a render mesh")
    for mesh in meshes:
        _require(mesh.get("primitives"), f"{ref}: no draw primitives")
        for prim in mesh["primitives"]:
            _require("POSITION" in prim["attributes"] and prim.get("mode", 4) == 4, f"{ref}: expected triangle geometry")
            _index(doc.get("materials", []), prim.get("material"), "source material")


def _clip(doc):
    anims = doc.get("animations", [])
    _require(not doc.get("meshes") and len(anims) == 1 and anims[0].get("channels"),
             "expected a meshless CHR motion GLB with one named clip")
    _require(isinstance(anims[0].get("name"), str) and anims[0]["name"], "unnamed CHR motion")
    return anims[0]


def _attach(doc, binary, rig, motion, data, alias):
    signature, joints = rig
    other, targets = _rig(motion, data)
    _require(signature == other, "motion CHR differs in joint order, names, parents or binds")
    target_map = dict(zip(targets, joints))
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
                 "CHR animation targets a non-joint or unsupported property")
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


def _tokens(value, name):
    _require(isinstance(value, list) and all(isinstance(x, str) and x for x in value)
             and len(set(value)) == len(value), f"{name} must be a list of distinct strings")
    return value


def _plan(pack, keys, selection):
    catalog = pack.catalog("models")["bindings"]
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
                    sources.append((-1, f"{owner}/{tag}", part["asset"]))
                _require(len({s[1] for s in sources}) == len(sources), f"{key}: duplicate part")
            elif row.get("asset"):
                sources.append((-1, None, row["asset"]))
                for variant, ref in sorted(row.get("textureVariants", {}).items()):
                    _require(variant in {str(i) for i in range(8)}, f"{key}: invalid texture variant")
                    if ref:
                        sources.append((int(variant), None, ref))
        _require(key != player or bool(sources), f"{key}: player model unavailable ({status})")
        motions = _tokens(selection.get("motions", selected_motions.get(key, [])) if key == player
                          else selected_motions.get(key, []), f"{key} motions")
        _require(not motions or sources, f"{key}: motion requested for non-renderable model")
        by_id = {}
        if motions:
            for entry in row.get("motions", {}).values():
                if entry.get("id") is not None:
                    by_id.setdefault(entry["id"], set()).add(entry.get("asset"))
        for variant, slot, ref in sources:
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
                                     by_id.get(ident) == {mref}))
            plan.draws.append((variant, slot, render_key, start, len(motions)))
        plan.bindings.append((typ, idx, status, first, len(sources)))
    return plan


def prepare_models(pack, keys, selection):
    plan = _plan(pack, keys, selection)
    tables = []
    def emit(ctype, name, rows):
        tables.append(f"static const {ctype} {name}[] = {{\n" + "".join("  {" + row + "},\n" for row in rows) + "  {0}\n};")
    emit("FfMotionDef", "ff_motion_defs", [f"{_str(t)},{i or 0}u,{int(i is not None)},{_str(a)},{_str(s)},{_str(p)},{int(unique)}"
                                          for t, i, a, s, p, unique in plan.motions])
    emit("FfDrawDef", "ff_draw_defs", [f"{v},{_str(s)},{_str(p)},{a}u,{n}u" for v, s, p, a, n in plan.draws])
    emit("FfBindingDef", "ff_binding_defs", [f"{t}u,{i}u,{_str(s)},{a}u,{n}u" for t, i, s, a, n in plan.bindings])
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
        dest = Path(staged_pack_root) / ref
        _require(dest.resolve() != source.resolve(), "cook views must not modify the manifest pack")
        dest.parent.mkdir(parents=True, exist_ok=True)
        # Replace the staged file, even if the staging implementation used a hard link.
        tmp = dest.with_suffix(".tmp")
        _write_glb(tmp, doc, binary)
        tmp.replace(dest)
