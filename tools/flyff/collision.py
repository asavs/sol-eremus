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
    return bake_collision(pack, compile_world(pack, selection))


def _link_bucket(p, bounds, mpu):
    # CObj::CalcLinkLevel (Obj.cpp:982–1020) uses two transformed corners, not a transformed AABB.
    qx, qy, qz, qw = p.rotation

    def xz(x, y, z):
        x, y, z = (v*s for v, s in zip((x, y, z), p.scale))
        a, b, c = 2*(qy*z-qz*y), 2*(qz*x-qx*z), 2*(qx*y-qy*x)
        return struct.unpack("<2f", struct.pack("<2f", p.position[0] + x + qw*a + qy*c - qz*b,
                                                p.position[2] + z + qw*c + qx*b - qy*a))
    width = 0
    if bounds and bounds[0] != 65535:
        # Native min-Z is engine max-Z (whole_models.py's reflected header bounds).
        lo = xz(bounds[0], bounds[1], bounds[5])
        hi = xz(bounds[3], bounds[4], bounds[2])
        width = max(abs(a-b) for a, b in zip(lo, hi))
    # Static widths are MPU * 2^level on both builds (LinkMap.cpp:16,35–58,682–707; lod.cpp:254–265).
    level = next((i for i in range(6) if width < (mpu << i)), 6)
    span = mpu << level
    return level, int(-p.position[2] / span), int(p.position[0] / span)


def bake_collision(pack, world):
    """The collision table for a compiled world. A model's box is its o3d header bound (m_vBBMin/m_vBBMax, which
    CModelObject::InitDeviceObjects copies into m_vMin/m_vMax, ModelObject.cpp:738-744), as recorded on the mesh's
    geometry descriptor; that box picks the roof candidate (ModelObject.cpp:390-412), the collision mesh's own extent
    only culls."""
    catalog = pack.catalog("models")
    bindings = catalog["bindings"]
    meshes = {key.lower(): value for key, value in catalog["meshes"].items()}
    models, instances, verts, tris = {}, [], [], []
    bounds_by_geom, links = {}, {}
    rows = []
    unbaked = {"null": 0, "sfx": 0, "unresolved": 0, "unbounded": 0, "reversed": 0}
    for _, tile in sorted(world.tiles.items(), key=lambda row: row[0][::-1]):
        for p in tile.placements:
            if p.type_id != 0:
                continue
            binding = bindings.get(p.model_key, {})
            source = binding.get("source")
            mesh = meshes.get(f"client:{source}".lower()) if source else None
            if mesh is None:
                if binding.get("kind") in ("4", "MODELTYPE_SFX"):
                    # Neuz-only object model (ModelMng.cpp:190–198); SetSfx's fixed box sizes its link, never a collider.
                    bucket = _link_bucket(p, (-1, 0, -1, 1, 1, 1), world.mpu)  # sfxbase.cpp:2005–2014
                    links.setdefault(bucket, []).append(None)
                    unbaked["sfx"] += 1
                    continue
                unbaked["unresolved"] += 1
                continue
            ref = mesh.get("collision")
            geom = mesh.get("geometry")
            if geom and geom not in bounds_by_geom:
                bounds = list(map(float, pack.json(geom)["bounds"]))
                _require(len(bounds) == 6 and sum(bounds[i] > bounds[i + 3] for i in range(3)) != 1,
                         f"{source}: bad model bounds")
                bounds_by_geom[geom] = bounds
            bounds = bounds_by_geom.get(geom)
            if ref is None:
                unbaked["null"] += 1
                # Neuz inserts this node even though the box test rejects it; WorldServer drops it before insertion.
                links.setdefault(_link_bucket(p, bounds, world.mpu), []).append(None)
                continue
            if bounds and sum(bounds[i] > bounds[i + 3] for i in range(3)) >= 2:
                # IsTouchAABB_Line's clipped faces each need the point inside the other two axes, so a box reversed on
                # two axes meets no line: the object is linked but never blocks (xUtil3D.cpp:127-200, ModelObject.cpp:390-412)
                unbaked["reversed"] += 1
                links.setdefault(_link_bucket(p, bounds, world.mpu), []).append(None)
                continue
            if ref not in models:
                local_verts, local_tris = _triangles(pack, ref)
                lo = [min(v[i] for v in local_verts) for i in range(3)]
                hi = [max(v[i] for v in local_verts) for i in range(3)]
                if not bounds:
                    unbaked["unbounded"] += 1
                    bounds = lo + hi
                models[ref] = len(rows)
                rows.append((len(verts), len(local_verts), len(tris), len(local_tris), lo, hi, bounds[:3], bounds[3:]))
                verts.extend(local_verts)
                tris.extend(local_tris)
            blo, bhi = rows[models[ref]][-2:]
            bucket = _link_bucket(p, blo + bhi, world.mpu)
            links.setdefault(bucket, []).append(len(instances))
            instances.append((models[ref], p))
    vec = lambda v: "{" + ",".join(map(_float, v)) + "}"
    lines = [f"// {len(instances)} static placements bake their native collision mesh; "
             f"{unbaked['null']} null meshes and {unbaked['sfx']} effects do not block, "
             f"{unbaked['unresolved']} have no model record; "
             f"{unbaked['unbounded']} models have no geometry record and take their mesh's extent as their box; "
             f"{unbaked['reversed']} have a box reversed on two axes and do not block",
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
    for vf, vc, tf, tc, lo, hi, blo, bhi in rows:
        lines.append(f"  {{{vf}u, {vc}u, {tf}u, {tc}u, {vec(lo)}, {vec(hi)}, {vec(blo)}, {vec(bhi)}}},")
    lines.append("};")
    lines.append("static const FfCollInstance ff_coll_instances[] = {")
    for model, p in instances:
        lines.append(f"  {{{model}u, {{{vec(p.position)}, {vec(p.rotation)}, {vec(p.scale)}}}}},")
    lines.append("};")
    buckets, members = [], []
    for (level, z, x), nodes in sorted(links.items()):
        ids = [i for i in nodes if i is not None]
        if ids:
            buckets.append((level, z, x, len(members), len(ids), int(nodes[0] is not None)))
            members.extend(ids)
    lines.append(f"enum {{ FF_COLL_LINK_MPU = {world.mpu}, FF_COLL_BUCKETS = {len(buckets)} }};")
    lines.append("static const FfCollBucket ff_coll_buckets[FF_COLL_BUCKETS ? FF_COLL_BUCKETS : 1] = {")
    lines.extend("  {" + ", ".join(map(str, bucket)) + "}," for bucket in buckets)
    lines.append("};")
    lines.append("static const u32 ff_coll_members[FF_COLL_INSTANCES ? FF_COLL_INSTANCES : 1] = {")
    for i in range(0, len(members), 24):
        lines.append(",".join(map(str, members[i:i+24])) + ",")
    lines.append("};")
    return "\n".join(lines) + "\n", unbaked
