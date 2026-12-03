"""Prepare a bounded window of one verified FlyFF world for Kaigen."""

import math
import struct
import zlib
from dataclasses import dataclass, field


CELLS = 128
GRID = struct.Struct("<16641f")
MAX_RADIUS = 4


def _integer(value, lo, hi, label):
    if type(value) is not int or not lo <= value <= hi:
        raise ValueError(f"{label} must be an integer in [{lo}, {hi}]")
    return value


def _coord(value, label):
    if not isinstance(value, list) or len(value) != 2:
        raise ValueError(f"{label} must contain two tile coordinates")
    return tuple(_integer(n, 0, 1023, label) for n in value)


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


def _flags(path):
    """Decode a tile's 129x129 8-bit grayscale attribute PNG: 1 NOWALK, 2 NOFLY, 3 NOMOVE, 4 DIE."""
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
    if header != (129, 129, 8, 0, 0, 0, 0):
        raise ValueError(f"attribute layer {path.name} must be a 129x129 8-bit grayscale PNG")
    raw = zlib.decompress(b"".join(idat))
    if len(raw) != 129 * 130:
        raise ValueError(f"attribute layer {path.name} has a truncated image")
    out, prev = bytearray(), bytearray(129)
    for y in range(129):
        kind, line = raw[y * 130], bytearray(raw[y * 130 + 1:(y + 1) * 130])
        for x in range(129):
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
    if max(out) > 4:
        raise ValueError(f"attribute layer {path.name} holds a value above HATTR_DIE")
    return bytes(out)


@dataclass
class World:
    mpu: int
    tiles: dict
    focus: tuple
    size: tuple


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
    radius = _integer(selection["tile_radius"], 0, MAX_RADIUS, "tile_radius")
    desc = world["descriptor"]
    mpu = _integer(desc["mpu"], 1, 256, "MPU")
    width, depth = desc["size"]
    tiles = {}
    for item in world["tiles"]:
        coord = _coord(item["tile"], "catalog tile")
        x, z = coord
        if not (x < width and z < depth):
            raise ValueError(f"tile {coord} outside descriptor bounds")
        if max(abs(x-center[0]), abs(z-center[1])) > radius or item["asset"] is None:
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
    return World(mpu, tiles, focus, (width, depth))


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


def prepare_world(pack, selection):
    world = compile_world(pack, selection)
    focus = ", ".join(map(_float, world.focus))
    define = getattr(pack, "tables", {}).get(("server", "define.h"))
    # a pack without the server's define.h (the authored fixtures) declares no mover type, so no placement matches
    mover = _integer(define["data"]["symbols"]["OT_MOVER"], 0, 0xffffffff, "OT_MOVER") if define else 0xffffffff
    lines = [f"#define FF_OT_MOVER {mover}u",
             f"static const i32 ff_world_mpu = {world.mpu};",
             f"static const v3 ff_world_start = {{{focus}}};",
             # WORLD_WIDTH and WORLD_HEIGHT times MPU: the native extent ClipX and ClipZ keep 10 m inside
             f"static const f32 ff_world_extent[2] = {{{world.size[0] * 128 * world.mpu}.0f, "
             f"{world.size[1] * 128 * world.mpu}.0f}};"]
    table = []
    refs, bindings = set(), set()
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
        if tile.placements:
            placements = f"ff_places_{i}"
            lines.append(f"static const FlyffPlacement {placements}[] = {{")
            for p in tile.placements:
                bindings.add(p.model_key)
                tr = ", ".join("{" + ",".join(map(_float, v)) + "}"
                               for v in (p.position, p.rotation, p.scale))
                motion = "0, 0u" if p.motion is None else f"1, {p.motion}u"
                lines.append(f"  {{{p.type_id}u, {p.index}u, {{{tr}}}, {motion}}},")
            lines.append("};")
        table.append(f"  {{{x}, {z}, {_cstring(tile.key)}, ff_ground_{i}, "
                     f"{placements}, {len(tile.placements)}u, {flags}}},")
    lines.extend(["static const FlyffTile ff_world_tiles[] = {", *table, "};"])
    return "\n".join(lines) + "\n", refs, bindings
