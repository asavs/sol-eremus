"""Bake the native static-object collision meshes for the selected world tiles.

The v15 client slides a moving actor along a placed object's authored collision mesh
(CObject3D::m_CollObject) only; an object whose mesh carries no collision object never
blocks movement (SlideVectorXZ2 returns 0 for GMT_ERROR). So a null collision record
here bakes nothing, and no render-mesh collider is substituted for it.
"""

import struct

from .world import _float, compile_world


def _require(test, message):
    if not test:
        raise ValueError(message)


def _triangles(pack, ref):
    desc = pack.json(ref)
    _require(desc.get("schema") == "sol-eremus.flyff-local/model-collision/v1", f"{ref}: not a collision descriptor")
    _require(desc.get("byteOrder") == "little", f"{ref}: collision buffer must be little-endian")
    blob = pack.path(desc["buffer"]).read_bytes()
    buffers = desc["geometry"]["buffers"]
    vb, ib = buffers["vertices"], buffers["triangles"]
    _require(vb["fields"][0] == "position:f32x3" and vb["byteStride"] >= 12, f"{ref}: vertex layout")
    _require(ib["fields"] == ["vbIndex:u16x3"] and ib["byteStride"] == 6, f"{ref}: triangle layout")
    verts = [struct.unpack_from("<3f", blob, vb["byteOffset"] + i * vb["byteStride"]) for i in range(vb["count"])]
    tris = [struct.unpack_from("<3H", blob, ib["byteOffset"] + i * 6) for i in range(ib["count"])]
    _require(all(max(t) < len(verts) for t in tris), f"{ref}: triangle index out of range")
    return verts, tris


def prepare_collision(pack, selection):
    world = compile_world(pack, selection)
    catalog = pack.catalog("models")
    bindings = catalog["bindings"]
    meshes = {key.lower(): value for key, value in catalog["meshes"].items()}
    models, instances, verts, tris = {}, [], [], []
    rows = []
    unbaked = {"null": 0, "unresolved": 0}
    for _, tile in sorted(world.tiles.items()):
        for p in tile.placements:
            if p.type_id != 0:
                continue
            source = bindings.get(p.model_key, {}).get("source")
            mesh = meshes.get(f"client:{source}".lower()) if source else None
            if mesh is None:
                unbaked["unresolved"] += 1
                continue
            ref = mesh.get("collision")
            if ref is None:
                unbaked["null"] += 1
                continue
            if ref not in models:
                local_verts, local_tris = _triangles(pack, ref)
                lo = [min(v[i] for v in local_verts) for i in range(3)]
                hi = [max(v[i] for v in local_verts) for i in range(3)]
                models[ref] = len(rows)
                rows.append((len(verts), len(local_verts), len(tris), len(local_tris), lo, hi))
                verts.extend(local_verts)
                tris.extend(local_tris)
            instances.append((models[ref], p))
    vec = lambda v: "{" + ",".join(map(_float, v)) + "}"
    lines = [f"// {len(instances)} static placements bake their native collision mesh; "
             f"{unbaked['null']} have none and do not block, {unbaked['unresolved']} have no model record",
             f"enum {{ FF_COLL_MODELS = {len(rows)}, FF_COLL_INSTANCES = {len(instances)} }};",
             "static const f32 ff_coll_verts[] = {"]
    for i in range(0, len(verts), 8):
        lines.append(",".join(_float(c) for v in verts[i:i + 8] for c in v) + ",")
    lines.append("};")
    lines.append("static const u16 ff_coll_tris[] = {")
    for i in range(0, len(tris), 16):
        lines.append(",".join(str(c) for t in tris[i:i + 16] for c in t) + ",")
    lines.append("};")
    lines.append("static const FfCollModel ff_coll_models[] = {")
    for vf, vc, tf, tc, lo, hi in rows:
        lines.append(f"  {{{vf}u, {vc}u, {tf}u, {tc}u, {vec(lo)}, {vec(hi)}}},")
    lines.append("};")
    lines.append("static const FfCollInstance ff_coll_instances[] = {")
    for model, p in instances:
        lines.append(f"  {{{model}u, {{{vec(p.position)}, {vec(p.rotation)}, {vec(p.scale)}}}}},")
    lines.append("};")
    return "\n".join(lines) + "\n", unbaked
