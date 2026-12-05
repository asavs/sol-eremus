"""Verify a private US-v15 pack and prepare one isolated Kaigen project."""

import argparse
import fcntl
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
from urllib.parse import unquote

from .fonts import stage_fonts
from .media_runtime import prepare_media
from .models import prepare_models, stage_models
from .pack import Pack, relative_ref
from .world import prepare_world

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
STAGE = ROOT / ".flyff-build"


def verify(root, verifier):
    script = verifier.resolve(strict=True)
    if script.is_relative_to(root.resolve()) or script.is_relative_to(STAGE):
        raise ValueError("use whole_contract.py from a trusted converter installation outside the input and staging trees")
    pack = Pack(root).verify()
    checked = subprocess.run([sys.executable, str(script), str(pack.root), "--validate-gltf"],
                             check=True, stdout=subprocess.PIPE, text=True)
    report = json.loads(checked.stdout)
    if any(report.get(k) != v for k, v in pack.summary.items()) or report["gltf_validated"] != report["gltf_files"]:
        raise ValueError("upstream deep validation did not cover the verified pack")
    return pack, report


def dependencies(pack, ref):
    path = pack.path(ref)
    if path.suffix.lower() == ".glb":
        with path.open("rb") as f:
            magic, version, total, n, kind = struct.unpack("<4sIII4s", f.read(20))
            if (magic, version, total, kind) != (b"glTF", 2, path.stat().st_size, b"JSON"):
                raise ValueError(f"invalid GLB: {ref}")
            doc = json.loads(f.read(n))
    elif path.suffix.lower() == ".gltf":
        doc = pack.json(ref)
    else:
        return
    for table in ("images", "buffers"):
        for row in doc.get(table, []):
            uri = row.get("uri")
            if uri is None or uri.startswith("data:"):
                continue
            local = unquote(uri, errors="strict")
            if not local or local.startswith("/") or any(c in local for c in ":\\?#%"):
                raise ValueError(f"unsafe scene URI: {ref}")
            target = (path.parent / local).resolve(strict=True)
            child = relative_ref(target.relative_to(pack.root).as_posix())
            if target.suffix.lower() not in {".bin", ".png", ".jpg", ".jpeg", ".webp", ".ktx2"}:
                raise ValueError(f"unexpected scene dependency type: {child}")
            pack.key(child)
            yield child


def write_project(pack, selection, project):
    if not isinstance(selection, dict) or selection.keys() - {
        "world_id", "world_key", "tile", "tile_radius", "extra_tiles", "focus_gltf", "player", "parts",
        "motions", "model_motions", "idle_motion", "walk_motion", "media", "gameplay",
        "guide", "applets"
    }:
        raise ValueError("unexpected selection structure or unknown field")
    pack.derived_root = project / "assets" / "flyff-derived"
    original = project / "assets" / "flyff-local"
    private = project / "src" / "flyff" / "private"
    private.mkdir(parents=True)
    original.mkdir(parents=True)
    src = ROOT / "src" / "flyff"
    shutil.copyfile(HERE / "hzproject.hzt", project / "hzproject.hzt")
    shutil.copytree(HERE / "shaders", project / "shaders")
    shutil.copytree(HERE / "net_tests", project / "tests")
    fixture_assets = project / "assets" / "flyff-test"
    fixture_assets.mkdir()
    for name in ("click-rail.gltf", "click-face.gltf"):
        shutil.copyfile(HERE / "net_tests" / "fixtures" / name, fixture_assets / name)
    stage_fonts(project / "assets")
    shutil.copyfile(src / "flyff.c.in", private.parent / "flyff.c")
    headers = ["runtime.h", "world.h", "models.h", "media.h", "browser_ready.h", "town_net.h"]
    playable = "gameplay" in selection
    tables = {}
    hud_refs, equipment_keys, textures = set(), set(), []
    if playable:
        from .play_data import prepare_play
        from .play_equipment import prepare_equipment, prepare_rides
        from .play_hud import prepare_play_hud
        from .guide_applets import prepare_guide_applets
        from .guide_npcs import prepare_guide_npcs
        from .npcs import prepare_npcs
        from .tutorial_data import prepare_tutorial
        from .items import prepare_items, prepare_shops
        from .quests import prepare_quests
        headers.extend(["town.h", "town_roster.h", "npc_data.h", "play_data.h", "combat.h", "items.h", "play_items.h", "play_party.h", "navigation.h", "collision.h", "player_motion.h", "motion_world.h", "play_interact.h", "play_sim.h", "play_hud.h", "play_equipment.h", "play_ride.h",
                        "play_input.h", "world_messages.h", "ui_key_messages.h", "play_controls.h", "surface_pick.h", "click_dispatch.h", "town_play.h", "town_hud.h", "tutorial.h", "guide.h", "guide_applets.h",
                        "guide_npcs.h", "quests.h", "npcs.h", "effects.h", "parity.h",
                        "build_rules.h", "stats.h", "skills.h", "buffs.h", "build_ui.h", "flight_motion.h"])
        selection, tables["play.inc"] = prepare_play(pack, selection)
        tables["items.inc"] = prepare_items(pack)
        tables["shops.inc"] = prepare_shops(pack)
        from .build_data import prepare_build
        tables["build.inc"] = prepare_build(pack)
        tables["quests.inc"] = prepare_quests(pack)
        tables["equipment.inc"], equipment_keys = prepare_equipment(pack, selection)
        selection, tables["rides.inc"], ride_keys = prepare_rides(pack, selection)
        equipment_keys |= ride_keys
        tables["play_hud.inc"], hud_refs, textures = prepare_play_hud(pack, selection)
        tables["applets.inc"], applet_refs, applet_textures = prepare_guide_applets(pack, selection, textures)
        textures.extend(applet_textures)
        tables["tutorial.inc"], tutorial_refs = prepare_tutorial(pack, textures)
        tables["guide_npcs.inc"], npc_refs, _gates = prepare_guide_npcs(pack, selection)
        selection, tables["npcs.inc"], town_refs, town_textures, town = prepare_npcs(pack, selection, textures)
        textures.extend(town_textures)
        from .items import prepare_item_icons
        tables["icons.inc"], icon_refs, icon_textures = prepare_item_icons(pack, selection, textures)
        textures.extend(icon_textures)
        hud_refs |= icon_refs
        (project / "npcs-report.json").write_text(json.dumps(town, indent=1) + "\n")
        hud_refs |= tutorial_refs | applet_refs | npc_refs | town_refs
    for name in headers:
        shutil.copyfile(src / name, private.parent / name)
    world, terrain, keys = prepare_world(pack, selection, model_registry=os.environ.get("FLYFF_MODEL_REGISTRY"))
    keys |= equipment_keys
    models, draws = prepare_models(pack, keys, selection)
    if playable:
        from .effects import prepare_effects
        tables["effects.inc"] = prepare_effects(pack, textures)
    media, pixels_sounds = prepare_media(pack, selection, textures) if playable else prepare_media(pack, selection)
    selected = terrain | draws | pixels_sounds | hud_refs
    children = {child for ref in selected for child in dependencies(pack, ref)}
    for ref in sorted(selected | children):
        ref = ref.removeprefix("flyff-local/")
        target = original / ref
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(pack.path(ref), target)
    stage_models(pack, keys, selection, original)
    if selection.get("guide"):
        from .guide_art import prepare_guide, stage_guide
        tables["guide.inc"], guide_refs = prepare_guide(pack, selection)
        selected |= guide_refs
        stage_guide(pack, selection, original)
    if playable:
        from .collision import prepare_collision
        tables["collision.inc"], _unbaked = prepare_collision(pack, selection)
    tables.update({"world.inc": world, "models.inc": models, "media.inc": media})
    for name, contents in tables.items():
        (private / name).write_text(contents, encoding="utf-8")
    motions = selection.get("motions", selection.get("model_motions", {}).get(selection.get("player"), []))
    sfx = selection.get("media", {}).get("sfx", [])
    def motion(field, default):
        token = selection.get(field, default if default in motions else None)
        if token is None:
            return "NULL"
        if token not in motions or not token.isascii() or not token.replace("_", "").isalnum():
            raise ValueError(f"{field} must identify a selected MTI token")
        return json.dumps(token)
    (private / "ready.h").write_text(
        f"#define FF_PLAYABLE {int(playable)}\n#define FF_HAS_PLAYER {int(selection.get('player') is not None)}\n"
        + "#define FF_WALK_MOTION " + motion("walk_motion", "MTI_WALK") + "\n"
        + "#define FF_IDLE_MOTION " + motion("idle_motion", "MTI_STAND") + "\n"
        + f"#define FF_HAS_SFX {int(bool(sfx))}\n#define FF_PREVIEW_SFX {sfx[0] if sfx else 0}u\n")
    return len(selected | children)


def prepare(pack, selection):
    if STAGE.is_symlink() or STAGE.resolve() != STAGE:
        raise ValueError("private staging root may not be redirected")
    STAGE.mkdir(mode=0o700, exist_ok=True)
    dest = STAGE / "project"
    with (STAGE / ".lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        with tempfile.TemporaryDirectory(dir=STAGE) as temp:
            folder = Path(temp)
            new = folder / "project"
            count = write_project(pack, selection, new)
            if dest.is_symlink():
                raise ValueError("refusing redirected project")
            old = folder / "previous"
            if dest.exists():
                dest.rename(old)
            try:
                new.rename(dest)
            except OSError:
                if old.exists():
                    old.rename(dest)
                raise
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    for action in ["probe", "prepare"]:
        p = sub.add_parser(action)
        p.add_argument("pack", type=Path)
        p.add_argument("--verifier", type=Path, required=True)
        if action == "prepare":
            p.add_argument("--selection", type=Path, required=True)
            p.add_argument("--gameplay", type=Path, help="private playable profile; leaves the sealed selection unchanged")
            p.add_argument("--allow-partial", action="store_true")
    args = parser.parse_args()
    try:
        os.umask(0o077)
        pack, report = verify(args.pack, args.verifier)
        if args.action == "prepare":
            if report["coverage"] == "partial" and not args.allow_partial:
                raise ValueError("coverage is partial; use --allow-partial for a diagnostic scene")
            selection = json.loads(args.selection.read_text(encoding="utf8"))
            if args.gameplay:
                if not isinstance(selection, dict) or "gameplay" in selection:
                    raise ValueError("gameplay profile requires a selection without an existing gameplay field")
                selection["gameplay"] = json.loads(args.gameplay.read_text(encoding="utf8"))
            report["staged_inputs"] = prepare(pack, selection)
            report["project"] = str(STAGE / "project")
        print(json.dumps(report, sort_keys=True))
    except (ValueError, KeyError, TypeError, OSError, struct.error, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"{args.action}: {exc}\n")


if __name__ == "__main__":
    main()
