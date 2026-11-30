"""Bake the original Info Pang mascot and its three native clips for the guide window.

Native reference: NukeZero/Flyff-v15 rev 937ca24, _Interface/WndGuideSystem.cpp
(CWndGuideSystem::OnDraw renders Mvr_Guidepang.o3d/.chr unlit through a fixed
orthographic viewport at world scale 2.8, translate Y -0.8, eye (0,0.7,-5.5) at
(0,0,3); ChangeModel/SetAni play Appear once, Default looped, Disappear once),
_Common/ModelObject.cpp (ANILOOP_CONT/LOOP end-frame rules) and Object3D.cpp
SetState (effect bit 2 is the only source of alpha; bit 4 is two-sided).

The three clips arrive as motion GLBs sharing the mesh's CHR. They are grafted
onto the mesh's own skin by node name, so the mascot stays one model with three
clips and no substitute geometry. Materials keep their native draw state: the
guide's draws carry no opacity bit, so they cook opaque with alpha 1.
"""

from pathlib import Path, PurePosixPath

from .models import (_attach, _glb, _motion_times, _native_opacity, _rig, _write_glb, _require, _str,
                     typed_key)

JOBS = {"vagrant": "Guidepang", "mercenary": "McGuidepang", "assist": "AsGuidepang",
        "magician": "MgGuidepang", "acrobat": "AcrGuidepang"}
CLIPS = ("appear", "default", "disappear")
UNLIT_SHADER = "/shaders/renderer/standard_skinned_unlit.glsl"


def _clip_glb(pack, models, stem, token, supply):
    key = next((k for k in models["clips"] if k.casefold() == f"client:model/{stem}_{token}.ani".casefold()), None)
    _require(key, f"{stem}: missing native {token} motion")
    row = models["clips"][key]
    name = PurePosixPath(row["source"]).stem
    if supply is not None:
        path = Path(supply) / f"{stem}_{token.title()}.glb"
        _require(path.is_file(), f"{stem}: supplied {token} motion is missing")
        return name, _glb(path)
    refs = [b["asset"] for b in row.get("bindings", []) if b.get("asset")]
    _require(len(refs) == 1, f"{stem}: {token} motion is not a single verified GLB")
    return name, _glb(pack.path(refs[0]))


def _guide(pack, selection):
    guide = selection.get("guide") or {}
    job = guide.get("job", "vagrant")
    _require(job in JOBS, f"unknown guide job: {job!r}")
    stem = "Mvr_" + JOBS[job]
    models = pack.catalog("models")
    mesh = models["meshes"][f"client:Model/{stem}.o3d"]
    _require(mesh["variants"], f"{stem}: no verified native geometry")
    ref = mesh["variants"][0]["asset"]
    pack.path(ref)
    supply = guide.get("clips_dir")
    _require(supply is None or (isinstance(supply, str) and Path(supply).is_dir()),
             "guide clips_dir must name the supplied motion directory")
    clips = [(_clip_glb(pack, models, stem, token, supply), token) for token in CLIPS]
    return stem, mesh, ref, clips


def prepare_guide(pack, selection):
    """Generate private/guide.inc and return it with the mesh and motion refs to cook."""
    stem, mesh, ref, clips = _guide(pack, selection)
    names, rows = [], []
    for (name, (doc, binary)), token in clips:
        seconds, _ = _motion_times(doc, binary)
        _require(seconds > 0 and name not in names, f"{stem}: unusable {token} motion")
        names.append(name)
        clip_path = pack.key(ref).removesuffix(".glb") + f"/{name}.hza"
        rows.append(f"  {{{_str(token)},{_str(name)},{_str(pack.key(ref))},{_str(clip_path)},{seconds:.9e}f}}")
    lines = ["static const FfGuideClipDef ff_guide_clip_defs[] = {", ",\n".join(rows), "};",
             f"static const CString ff_guide_actor_model = {_str(pack.key(ref))};"]
    return "\n".join(lines) + "\n", {ref}


def stage_guide(pack, selection, staged_pack_root):
    """Graft the three verified motion GLBs onto the staged mesh by joint name, unlit and opaque."""
    from pathlib import Path
    stem, mesh, ref, clips = _guide(pack, selection)
    source = pack.path(ref)
    doc, data = _glb(source)
    binaries = bytearray(data[:doc["buffers"][0]["byteLength"]])
    _native_opacity(doc, pack.json(mesh["geometry"]) if mesh.get("geometry") else None)
    rig = _rig(doc, data)
    names = {a.get("name") for a in doc.get("animations", [])}
    for (name, (motion, mbuf)), token in clips:
        _require(name not in names and name.isascii(), f"{stem}: clip name collision")
        _attach(doc, binaries, rig, motion, mbuf, name, by_name=True)
        names.add(name)
    for table in ("materials", "images"):
        for i, item in enumerate(doc.get(table, [])):
            item["name"] = f"ff_guide_{table}_{i}"
    dest = Path(staged_pack_root) / ref
    _require(dest.resolve() != source.resolve(), "cook views must not modify the manifest pack")
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(".tmp")
    _write_glb(tmp, doc, binaries)
    tmp.replace(dest)
    sidecar = dest.parent / (dest.stem + ".import.hzt")
    overrides = "".join(f'  material "{m["name"]}"\n  shader "{UNLIT_SHADER}"\n' for m in doc["materials"])
    sidecar.write_text(f"type ModelImportSettings\nversion 22\n---\nrig_mode \"\"\nimport_scale 1.000000\n"
                       f"shader_override {len(doc['materials'])}\n" + overrides + "pass_override 0\n",
                       encoding="utf-8")
