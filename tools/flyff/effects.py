"""Bake the native v15 SFX definitions the playable build spawns.

An SFX id (XI_*) names a MODELTYPE_SFX row of the client's model table; CModelMng::MakeModelName
(ModelMng.cpp L75-L84) keeps a name that already carries '_' and CSfxBase::Load (sfxbase.cpp L1724)
opens SFX/<name>.sfx. Each part's key frames are emitted as authored, in source D3D space, for
effects.h to interpolate and draw exactly as CSfxPart*::Render2 does.
"""

from .media_runtime import _presentation

KINDS = {"billboard": 0, "customMesh": 1}
BLENDS = {"blend": 0, "glow": 1}


def _require(test, message):
    if not test:
        raise ValueError(message)


def _f(v):
    return f"{float(v)!r}f"


def _v3(v):
    _require(isinstance(v, list) and len(v) == 3, "SFX key vector must have three components")
    return "{" + ",".join(_f(x) for x in v) + "}"


def prepare_effects(pack, textures, symbols=("XI_GEN_MOVEMARK01",)):
    models = pack.catalog("models")
    rows = {row.get("symbol"): row for row in models["bindings"].values()
            if isinstance(row, dict) and row.get("kind") == "MODELTYPE_SFX"}
    effects = pack.json(models["effectsCatalog"])["definitions"]
    by_path = {key.casefold(): value for key, value in effects.items()}
    media = pack.catalog("media")
    images = {key.casefold(): key for key in media["images"]}
    effect_rows, part_rows, key_rows, ids = [], [], [], []
    for symbol in symbols:
        row = rows.get(symbol)
        _require(row is not None, f"{symbol}: no MODELTYPE_SFX row")
        name = row["name"]
        _require("_" in name, f"{symbol}: SFX name without a root prefix is not supported")
        entry = by_path.get(f"client:SFX/{name}.sfx".casefold())
        _require(entry is not None and entry.get("status") == "decoded", f"{symbol}: SFX/{name}.sfx not decoded")
        definition = pack.json(entry["decoded"])
        _require(definition.get("coordinateSpace") == "source-D3D" and definition.get("frameUnit") == "process-tick",
                 f"{symbol}: unexpected SFX space or frame unit")
        first = len(part_rows)
        for part in definition["parts"]:
            if not part.get("enabled"):
                continue
            kind = part.get("kind")
            _require(kind in KINDS, f"{symbol}: SFX part kind {kind} is not supported yet")
            _require(part.get("billboard") == "normal", f"{symbol}: only normal billboard type is supported")
            _require(part.get("textureFrameCount") == 1, f"{symbol}: animated SFX textures are not supported yet")
            _require(part.get("blend") in BLENDS, f"{symbol}: SFX blend {part.get('blend')}")
            (ref,) = [r for r in part["references"] if r.get("kind") == "image"]
            source = images.get(ref["sourceId"].casefold())
            _require(source is not None, f"{symbol}: missing SFX texture {ref['expectedPath']}")
            key = pack.key(_presentation(media["images"][source], "neutral"))
            if key not in textures:
                textures.append(key)
            texture = list(dict.fromkeys(textures)).index(key)
            keys = sorted(part["keys"], key=lambda k: k["frame"])
            part_rows.append(f"  {{{KINDS[kind]}, {BLENDS[part['blend']]}, {int(part.get('pointCount', 0))}, {texture}, "
                             f"{len(key_rows)}, {len(keys)}}}")
            for k in keys:
                key_rows.append(f"  {{{int(k['frame'])}, {int(k['alpha'])}, {_v3(k['position'])}, "
                                f"{_v3(k['positionRotation'])}, {_v3(k['rotation'])}, {_v3(k['scale'])}}}")
        _require(len(part_rows) > first, f"{symbol}: no drawable SFX parts")
        effect_rows.append(f"  {{{int(row['index'])}, {first}, {len(part_rows) - first}}}")
        ids.append(f"#define FF_{symbol} {int(row['index'])}")

    def table(ctype, name, rows):
        return f"static const {ctype} {name}[] = {{\n" + ",\n".join(rows) + "\n};"

    return "\n".join(["// native SFX definitions (SFX/*.sfx), source D3D space, frames are client frames",
                      *ids,
                      f"enum {{ FF_SFX_COUNT = {len(effect_rows)}, FF_SFX_PARTS = {len(part_rows)} }};",
                      table("FfSfxKey", "ff_sfx_keys", key_rows),
                      table("FfSfxPartDef", "ff_sfx_parts", part_rows),
                      table("FfSfxDef", "ff_sfx_defs", effect_rows), ""])
