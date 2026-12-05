"""Prepare a bounded window of one verified FlyFF world for Kaigen."""

import hashlib
import math
from pathlib import Path
import re
import struct
import zlib
from dataclasses import dataclass, field

from .models import validate_top_pick_mesh


CELLS = 128
GRID = struct.Struct("<16641f")
MAX_RADIUS = 4
US15_CLIENT_DYNA = "a67b55414fa87c63e5602447aa0658c67d5679cf8ea988341c1114406a8a0adf"


def _integer(value, lo, hi, label):
    if type(value) is not int or not lo <= value <= hi:
        raise ValueError(f"{label} must be an integer in [{lo}, {hi}]")
    return value


def _coord(value, label):
    if not isinstance(value, list) or len(value) != 2:
        raise ValueError(f"{label} must contain two tile coordinates")
    return tuple(_integer(n, 0, 1023, label) for n in value)


def selected_tile(selection, coord):
    """The selection's window holds a tile: within tile_radius of tile, or one of its extra_tiles."""
    center = _coord(selection["tile"], "tile")
    radius = _integer(selection["tile_radius"], 0, MAX_RADIUS, "tile_radius")
    extra = selection.get("extra_tiles", [])
    if not isinstance(extra, list) or len(extra) > 16:
        raise ValueError("extra_tiles must be a list of at most 16 tiles")
    coord = tuple(coord)
    return max(abs(coord[0] - center[0]), abs(coord[1] - center[1])) <= radius or any(
        _coord(t, "extra tile") == coord for t in extra)


def _vector(row, name, size):
    vec = row.get(name)
    if not isinstance(vec, list) or len(vec) != size:
        raise ValueError(f"{name} requires {size} components")
    if any(type(n) not in (int, float) or abs(n) > 3.4028234663852886e38
           or not math.isfinite(n) for n in vec):
        raise ValueError(f"invalid float32 in {name}")
    return tuple(vec)


@dataclass(frozen=True)
class Placement:
    type_id: int
    index: int
    model_key: str
    position: tuple
    rotation: tuple
    scale: tuple
    motion: int | None


def _placement(row):
    typ = _integer(row["type_id"], 0, 0xffffffff, "placement type")
    idx = _integer(row["index"], 0, 0xffffffff, "placement index")
    if row["modelKey"] != f"{typ}:{idx}":
        raise ValueError("placement modelKey does not match its typed ID")
    motion = row.get("motion")
    if motion is not None:
        motion = _integer(motion, 0, 0xffffffff, "placement motion")
    return Placement(typ, idx, row["modelKey"], _vector(row, "position_gltf", 3),
                     _vector(row, "rotation_gltf", 4), _vector(row, "scale", 3), motion)


@dataclass
class Tile:
    coord: tuple
    asset: str
    key: str
    heights: tuple
    placements: list = field(default_factory=list)
    flags: bytes | None = None
    water_texture: bytes | None = None


def _gray(path, side):
    """Decode the converter's grayscale attribute and water patch maps."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"attribute layer {path.name} is not a PNG")
    pos, header, idat = 8, None, []
    while pos + 8 <= len(data):
        size, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + size]
        pos += size + 12
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        elif kind == b"IEND":
            break
    if header != (side, side, 8, 0, 0, 0, 0):
        raise ValueError(f"attribute layer {path.name} must be a {side}x{side} 8-bit grayscale PNG")
    raw = zlib.decompress(b"".join(idat))
    if len(raw) != side * (side + 1):
        raise ValueError(f"attribute layer {path.name} has a truncated image")
    out, prev = bytearray(), bytearray(side)
    for y in range(side):
        start = y * (side + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + side])
        for x in range(side):
            a, b, c = line[x - 1] if x else 0, prev[x], prev[x - 1] if x else 0
            if kind == 1:
                line[x] = (line[x] + a) & 255
            elif kind == 2:
                line[x] = (line[x] + b) & 255
            elif kind == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            elif kind != 0:
                raise ValueError(f"attribute layer {path.name} uses an unknown PNG filter")
        out += line
        prev = line
    return bytes(out)


def _flags(path):
    out = _gray(path, 129)
    if max(out) > 4:
        raise ValueError(f"attribute layer {path.name} holds a value above HATTR_DIE")
    return bytes(out)


@dataclass
class World:
    mpu: int
    tiles: dict
    focus: tuple
    size: tuple
    fly: bool = True


def compile_world(pack, selection):
    """Join registry → descriptor → tile shards and bucket DYO placements once."""
    catalog = pack.catalog("worlds")
    world_id = _integer(selection["world_id"], 0, 0xffffffff, "world_id")
    entry = catalog["registry"].get(str(world_id))
    if not entry or not entry.get("worldKey"):
        raise ValueError(f"unresolved world_id {world_id}")
    key = entry["worldKey"]
    if "world_key" in selection and selection["world_key"] != key:
        raise ValueError("selected world_key differs from registry")
    matches = [w for w in catalog["worlds"] if w["key"] == key]
    if len(matches) != 1:
        raise ValueError("worldKey must resolve to exactly one descriptor")
    world = matches[0]
    center = _coord(selection["tile"], "tile")
    desc = world["descriptor"]
    mpu = _integer(desc["mpu"], 1, 256, "MPU")
    width, depth = desc["size"]
    tiles = {}
    for item in world["tiles"]:
        coord = _coord(item["tile"], "catalog tile")
        x, z = coord
        if not (x < width and z < depth):
            raise ValueError(f"tile {coord} outside descriptor bounds")
        if not selected_tile(selection, coord) or item["asset"] is None:
            continue
        if coord in tiles:
            raise ValueError(f"duplicate tile {coord}")
        meta = pack.json(item["metadata"])
        if meta["tile"] != item["tile"] or meta["mpu"] != mpu:
            raise ValueError(f"metadata does not match tile {coord}")
        path = pack.path(meta["height"])
        if path.stat().st_size != GRID.size:
            raise ValueError(f"height grid for tile {coord} is not 129x129 float32")
        heights = GRID.unpack(path.read_bytes())
        if not all(map(math.isfinite, heights)):
            raise ValueError(f"nonfinite terrain height on tile {coord}")
        tile = Tile(coord, item["asset"], pack.key(item["asset"]), heights)
        if meta.get("flags"):
            tile.flags = _flags(pack.path(meta["flags"]))
        if meta.get("waterTexture"):
            tile.water_texture = _gray(pack.path(meta["waterTexture"]), 16)
        tile.placements.extend(_placement(row) for row in pack.json(meta["objects"]))
        tiles[coord] = tile
    if center not in tiles:
        raise ValueError(f"selected center tile {center} has no renderable ground")
    span = CELLS * mpu
    if "focus_gltf" in selection:
        xyz = _vector(selection, "focus_gltf", 3)
        focus = struct.unpack("<3f", struct.pack("<3f", *xyz))
        if (math.floor(focus[0]/span), math.floor(-focus[2]/span)) not in tiles:
            raise ValueError("focus_gltf must lie on a prepared terrain tile")
    else:
        focus = ((center[0] + 0.5) * span, tiles[center].heights[64 * 129 + 64],
                 -(center[1] + 0.5) * span)
    side = world.get("sidecars", {}).get(".dyo")
    if side and side.get("asset") is not None:
        usable = _usable_dyo(pack)
        for row in pack.json(side["asset"]):
            if not usable((row.get("mover") or {}).get("character_key")):
                continue
            p = _placement(row)
            owner = (math.floor(p.position[0]/span), math.floor(-p.position[2]/span))
            if owner in tiles:
                tiles[owner].placements.append(p)
    # CWorld defaults to flyable; an explicit WLD "fly" overrides it (World.cpp:92, WorldFile.cpp:89-92).
    fly = desc.get("directives", {}).get("fly", ["1"])
    if fly not in (["0"], ["1"]):
        raise ValueError("invalid world fly directive")
    return World(mpu, tiles, focus, (width, depth), fly == ["1"])


def running_language(pack):
    """The US v15 server and client run as LANG_ENG / LANG_SUB_USA (WndWorld.cpp L7960-7962, DPDatabaseClient.cpp L891)."""
    symbols = pack.tables["server", "lang.h"]["data"]["symbols"]
    return symbols["LANG_ENG"], symbols["LANG_SUB_USA"]


def _usable_dyo(pack):
    """CWorld::IsUsableDYO2 (WorldFile.cpp L1176-1193) over character.inc SetOutput/SetLang (Project.cpp L2917, L3163-3183).

    A character with no SetLang spawns when its output flag is set; one with SetLang spawns only where a listed
    language matches, and otherwise the flag is inverted. The event-state gates of IsUsableDYO (L1109-1170) depend
    on the server's runtime event table and are not applied here. Authored fixture packs carry no server tables.
    """
    try:
        records = pack.tables["server", "character.inc"]["data"]["records"]
        symbols = pack.tables["server", "lang.h"]["data"]["symbols"]
    except (AttributeError, KeyError):
        return lambda key: True
    running = running_language(pack)
    output, languages = {}, {}
    for r in records:
        key = r["blockPath"][0].casefold()
        if r["op"] == "SetOutput":
            output[key] = str(r["fields"]["value"]).upper() != "FALSE"
        elif r["op"] == "SetLang":
            sub = r["fields"].get("sublang") or "LANG_SUB_DEFAULT"
            languages.setdefault(key, []).append((symbols[r["fields"]["lang"]], sub if isinstance(sub, int) else symbols[sub]))

    def usable(key):
        if not key:
            return True
        k = key.casefold()
        flag = output.get(k, True)
        return flag if k not in languages or running in languages[k] else not flag
    return usable


def _float(f):
    s = format(f, ".9g")
    return (s if "." in s or "e" in s else s + ".0") + "f"


def _cstring(s):
    return '"' + ''.join(chr(b) if 32 <= b <= 126 and chr(b) not in '"?\\'
                         else f"\\{b:03o}" for b in s.encode()) + '"'


def _registry_digest(rows, name):
    paths = (name.casefold(), "resource/" + name.casefold())
    inputs = [row.get("input") or {} for row in rows if row["source"] == "client" and row["path"].casefold() in paths]
    if len(inputs) != 1 or not inputs[0].get("sha256"):
        raise ValueError(f"expected one hashed client {name} in the pack inventory")
    return inputs[0]["sha256"]


def _registry_picks(path, obj_type, digest):
    """Read ModelMng.cpp:391–399's seventh field only from the original client registry."""
    with Path(path).open("rb") as src:
        data = src.read((8 << 20) + 1)
    if len(data) > 8 << 20 or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("FLYFF_MODEL_REGISTRY exceeds size limit or differs from client mdlObj.inc SHA-256")
    text = data.decode("utf-16" if data.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig")
    # Preserve quoted fields and line boundaries while removing native script comments.
    text = re.sub(r'"[^"\n]*"|//[^\n]*|/\*.*?\*/', lambda m: m[0] if m[0][0] == '"'
                  else " " + "\n" * m[0].count("\n"), text, flags=re.S)
    stack, pending, picks = [], None, {}
    for line in text.splitlines():
        fields = [v.strip('"') for v in re.findall(r'"[^"]*"|[^\s"]+', line)]
        if not fields:
            continue
        if fields == ["{"] and pending is not None and len(stack) < 32:
            stack.append(pending)
            pending = None
        elif fields == ["}"] and stack:
            stack.pop()
            pending = None
        elif not stack and len(fields) == 2 and fields[1].isdecimal():
            pending = int(fields[1])
        elif stack and len(fields) == 1 and fields[0] not in ("{", "}"):
            pending = "folder"
        elif stack and stack[-1] == "motions" and len(fields) == 2:
            pending = None
        elif stack and len(fields) == 12 and stack[-1] != "motions":
            pending = "motions"
            if stack[0] == obj_type:
                name, symbol, flag = fields[0], fields[1], fields[6]
                if symbol in picks or flag not in ("0", "1"):
                    raise ValueError(f"ambiguous or invalid mdlObj.inc top-pick row for {symbol}")
                picks[symbol] = name, int(flag)
        else:
            raise ValueError("malformed mdlObj.inc model registry")
    if stack:
        raise ValueError("unterminated mdlObj.inc section")
    return picks


def _top_picks(pack, world, obj_type, required, model_registry):
    objects = {p.model_key: (p.type_id, p.index) for tile in world.tiles.values() for p in tile.placements
               if p.type_id == obj_type or required}
    if not objects:
        return {}, {}
    models = pack.catalog("models")
    bindings = models["bindings"]
    meshes = {k.casefold(): m for k, m in models.get("meshes", {}).items()}
    picks, boxes, registry, inventory, dyna = {}, {}, None, None, None

    def digest(name):
        nonlocal inventory
        if inventory is None:
            inventory = pack.json("catalogs/inventory.json")["records"]
        return _registry_digest(inventory, name)

    for key, (typ, idx) in objects.items():
        binding = bindings.get(key, {})
        if binding.get("ambiguous") or (binding.get("type", typ), binding.get("index", idx)) != (typ, idx):
            raise ValueError(f"{key}: ambiguous or mismatched top-pick binding")
        if "topPick" in binding:
            flag = binding["topPick"]
            if type(flag) not in (bool, int) or flag not in (0, 1):
                raise ValueError(f"{key}: binding topPick must be boolean or 0/1")
            if flag and typ != obj_type:
                raise ValueError(f"{key}: unsupported pickable non-static binding")
            picks[key] = int(flag)
        elif typ != obj_type:
            if dyna is None:
                dyna = digest("mdlDyna.inc")
            # Audited client registry: control, SFX, item, mover, region and path rows all have m_bPick = 0.
            if dyna != US15_CLIENT_DYNA or typ not in (2, 3, 4, 5, 6, 8) or not binding:
                raise ValueError(f"{key}: missing non-static topPick; expected an audited US15 client mdlDyna.inc binding")
        elif model_registry:
            if registry is None:
                registry = _registry_picks(model_registry, obj_type, digest("mdlObj.inc"))
            symbol = binding.get("symbol")
            entry = registry.get(symbol)
            if not entry or entry[0] != binding.get("name") or (symbol.isdecimal() and int(symbol) != idx):
                raise ValueError(f"{key}: no matching mdlObj.inc top-pick row for binding")
            picks[key] = entry[1]
        elif required:
            raise ValueError(f"{key}: missing binding topPick; set FLYFF_MODEL_REGISTRY to the original mdlObj.inc")
        if picks.get(key):
            source = binding.get("source") or ""
            mesh = meshes.get(("client:" + source).casefold(), {})
            if not mesh.get("geometry") or not binding.get("asset") or binding.get("modular"):
                if required:
                    raise ValueError(f"{key}: top-pick binding needs a render mesh and original client geometry")
                continue
            geo = pack.json(mesh["geometry"])
            if (geo.get("schema") != "sol-eremus.flyff-local/model-geometry/v1" or geo.get("sourceRoot") != "client"
                    or geo["source"].casefold() != source.casefold() or geo.get("byteOrder") != "little"
                    or geo.get("basis") != "right-handed Y-up, source units; reflected Z, reversed triangle winding"):
                raise ValueError(f"{key}: mismatched client top-pick geometry")
            box = _vector(geo, "bounds", 6)
            if any(lo > hi for lo, hi in zip(box, box[3:])):
                raise ValueError(f"{key}: inverted top-pick model bounds")
            boxes[key] = box
            refs = {binding["asset"], *filter(None, binding.get("textureVariants", {}).values())}
            if not refs.issubset(v.get("asset") for v in mesh["variants"]):
                raise ValueError(f"{key}: selected render mesh does not belong to top-pick geometry")
            for ref in refs:
                validate_top_pick_mesh(pack, ref, geo)
    return picks, boxes


def prepare_world(pack, selection, *, model_registry=None):
    world = compile_world(pack, selection)
    focus = ", ".join(map(_float, world.focus))
    define = getattr(pack, "tables", {}).get(("server", "define.h"))
    # a pack without the server's define.h (the authored fixtures) declares no mover type, so no placement matches
    mover = _integer(define["data"]["symbols"]["OT_MOVER"], 0, 0xffffffff, "OT_MOVER") if define else 0xffffffff
    obj_type = define["data"]["symbols"].get("OT_OBJ") if define else None
    if obj_type is not None or "gameplay" in selection:
        obj_type = _integer(obj_type, 0, 0xffffffff, "OT_OBJ")
    ship = define["data"]["symbols"].get("OT_SHIP") if define else None
    if "gameplay" in selection and ship is not None and any(
        p.type_id == ship for tile in world.tiles.values() for p in tile.placements
    ):
        raise ValueError("playable ship-relative ground picking is not supported")
    picks, boxes = _top_picks(pack, world, obj_type, "gameplay" in selection, model_registry)
    lines = [f"#define FF_OT_MOVER {mover}u",
             f"enum {{ FF_WORLD_FLY = {int(world.fly)} }};",
             f"static const i32 ff_world_mpu = {world.mpu};",
             f"static const v3 ff_world_start = {{{focus}}};",
             # WORLD_WIDTH and WORLD_HEIGHT times MPU: the native extent ClipX and ClipZ keep 10 m inside
             f"static const f32 ff_world_extent[2] = {{{world.size[0] * 128 * world.mpu}.0f, "
             f"{world.size[1] * 128 * world.mpu}.0f}};"]
    table = []
    refs, bindings = set(), set()
    box_names = {}
    for i, (key, box) in enumerate(sorted(boxes.items())):
        box_names[key] = f"&ff_top_box_{i}"
        lo, hi = (",".join(map(_float, xyz)) for xyz in (box[:3], box[3:]))
        lines.append(f"static const aabb ff_top_box_{i} = {{.min={{{lo}}}, .max={{{hi}}}}};")
    for i, (coord, tile) in enumerate(sorted(world.tiles.items())):
        x, z = coord
        refs.add(tile.asset)
        lines.append(f"static const f32 ff_ground_{i}[129 * 129] = {{")
        for j in range(0, len(tile.heights), 129):
            lines.append(",".join(map(_float, tile.heights[j:j+129])) + ",")
        lines.append("};")
        flags = "NULL"
        if tile.flags and any(tile.flags):
            flags = f"ff_flags_{i}"
            lines.append(f"static const u8 {flags}[129 * 129] = {{")
            for j in range(0, len(tile.flags), 129):
                lines.append(",".join(map(str, tile.flags[j:j+129])) + ",")
            lines.append("};")
        placements = "NULL"
        water = "NULL"
        if tile.water_texture and 1 in tile.water_texture:
            water = f"ff_water_{i}"
            lines.append(f"static const u8 {water}[256] = {{" + ",".join(map(str, tile.water_texture)) + "};")
        if tile.placements:
            placements = f"ff_places_{i}"
            lines.append(f"static const FlyffPlacement {placements}[] = {{")
            for p in tile.placements:
                bindings.add(p.model_key)
                if picks.get(p.model_key):
                    scale = struct.unpack("<3f", struct.pack("<3f", *p.scale))
                    if 0 in scale:
                        raise ValueError(f"{p.model_key}: singular top-pick placement scale")
                    if not math.isclose(sum(q*q for q in p.rotation), 1., rel_tol=1e-5):
                        raise ValueError(f"{p.model_key}: top-pick rotation must be a unit quaternion")
                tr = ", ".join("{" + ",".join(map(_float, v)) + "}"
                               for v in (p.position, p.rotation, p.scale))
                motion = "0, 0u" if p.motion is None else f"1, {p.motion}u"
                lines.append(f"  {{{p.type_id}u, {p.index}u, {{{tr}}}, {motion}, {picks.get(p.model_key, 0)}, "
                             f"{box_names.get(p.model_key, 'NULL')}}},")
            lines.append("};")
        table.append(f"  {{{x}, {z}, {_cstring(tile.key)}, ff_ground_{i}, "
                     f"{placements}, {len(tile.placements)}u, {flags}, {water}}},")
    lines.extend(["static const FlyffTile ff_world_tiles[] = {", *table, "};"])
    return "\n".join(lines) + "\n", refs, bindings
