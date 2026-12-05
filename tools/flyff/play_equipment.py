"""Resolve the two active-hand weapons and the ground Penya tiers from verified records."""

import math

from .models import _glb
from .play_data import _need, _one, _radius, _row, _uint, mover_drop_items
from .world import _cstring, _float


def _socket(chr_data, doc, suffix, role):
    bones = chr_data["bones"]
    i = _one((i for i, b in enumerate(bones) if b["name"][6:].lower() == suffix), role + " CHR joint")
    skin = _one(doc["skins"], "carrier skin")
    _need(len(skin["joints"]) == len(bones), "carrier/CHR joint count mismatch")
    n = doc["nodes"][skin["joints"][i]]
    _need(n.get("extras", {}).get("sourceJointName", n["name"]) == bones[i]["name"],
          "carrier joint disagrees with native CHR order")
    native = chr_data["attachments"][role]
    _need(isinstance(native, list) and len(native) == 16 and all(type(v) in (float, int)
          and math.isfinite(v) and abs(v) < 3.4e38 for v in native), "invalid attachment matrix")
    local = [-v if (i // 4 == 2) != (i % 4 == 2) else v for i, v in enumerate(native)]
    meta = doc["extras"]["flyffRig"]["skeleton"]
    _need(meta["sha256"] == chr_data["sha256"] and local == meta["attachmentMatricesColumnMajor"][role],
          "carrier and CHR attachment matrices disagree")
    _need(all(abs(local[k] - expected) < 1e-5 for k, expected in [(3, 0), (7, 0), (11, 0), (15, 1)]),
          "projective socket is unsupported")
    for a in range(3):
        for b in range(a, 3):
            dot = sum(local[a*4+c] * local[b*4+c] for c in range(3))
            _need(abs(dot - (a == b)) < 1e-4, "non-rigid attachment matrix")
    return n["name"], local


def prepare_equipment(pack, selection):
    """Return private/equipment.inc and the extra typed model keys to stage."""
    cfg = selection["gameplay"]
    sheets = [pack.tables[origin, "propItem.txt"]["data"] for origin in ("server", "client")]
    typ = _uint(pack.tables["server", "define.h"]["data"]["symbols"]["OT_ITEM"])
    models = pack.catalog("models")
    owner = selection["player"]
    player = models["bindings"][owner]
    chr_src = player["chrSource"]
    skel = models["skeletons"]["client:" + chr_src]
    _need(skel["sourceRoot"] == "client" and skel["source"] == chr_src, "mismatched CHR source")
    shard = pack.json(skel["decoded"])
    _need(shard["schema"] == "flyff-chr-source-v1" and shard["basis"] == "native D3D LH row vectors",
          "unsupported decoded CHR schema/basis")
    slot = selection["parts"][0]
    provider, tag = (owner, slot) if isinstance(slot, str) else (slot["binding"], slot["slot"])
    part = models["bindings"][provider]["parts"][tag]
    _need(part["chrSource"] == chr_src and part["motionBinding"] == owner, "carrier is not bound to player CHR")
    carrier, _ = _glb(pack.path(part["asset"]))
    keys, weapons, tiers, ground = set(), [], [], []

    def item(symbol):
        rows = [_row(sheet, "item", symbol) for sheet in sheets]
        ident = rows[0][2]
        _need(rows[1][2] == ident, "client and server equipment identities differ")
        idx = _uint(ident["id"])
        key = f"{typ}:{idx}"
        mesh = models["bindings"][key]
        _need(mesh["index"] == idx and mesh["type"] == typ and mesh["symbol"] == symbol
              and mesh["kind"] in ("MODELTYPE_MESH", "1") and mesh["status"] == "ready"
              and not mesh.get("ambiguous") and not mesh.get("modular") and mesh.get("asset")
              and mesh["asset"].endswith(".glb"), f"missing rigid OT_ITEM render binding for {symbol}")
        pack.key(mesh["asset"])
        keys.add(key)
        return idx, rows[0][0], rows[1][0], mesh

    for field, kind, suffix, role in (("sword", "IK3_SWD", "r hand", "rightHand"),
                                       ("knuckle", "IK3_KNUCKLEHAMMER", "r forearm", "knuckle")):
        idx, server, client, _ = item(cfg[field])
        for row in (server, client):
            _need(row["dwItemKind1"] == "IK1_WEAPON" and row["dwItemKind3"] == kind
                  and row["dwParts"] == "PARTS_RWEAPON" and row["bPartFile"] == 0,
                  f"not a supported native active-hand {field}")
        joint, local = _socket(shard["data"], carrier, suffix, role)
        cols = ",".join("{" + ",".join(map(_float, local[i:i+4])) + "}" for i in range(0, 16, 4))
        weapons.append(f"  {{{idx}u,{_cstring(joint)},{{.m={{{cols}}}}}}},")
    def on_ground(mesh):
        scale = mesh["scale"]
        _need(type(scale) in (float, int) and 0 < scale < 1024, "invalid ground item scale")
        source = _one((row["source"] for row in models["meshes"].values()
                       if row["sourceRoot"] == "client" and any(v["asset"] == mesh["asset"] for v in row["variants"])),
                      "native geometry for ground item mesh")
        return scale, _radius(pack, models, [{"source": source, "asset": mesh["asset"]}], scale)

    previous = 0
    for n in range(1, 5):
        idx, server, client, mesh = item(f"II_GOLD_SEED{n}")
        _need(client["dwItemKind1"] == server["dwItemKind1"] == "IK1_GOLD", "not native gold")
        upper = _uint(server["dwAbilityMax"]) if n != 4 else 0xffffffff
        _need(previous < upper, "non-increasing native gold brackets")
        previous = upper
        scale, radius = on_ground(mesh)
        tiers.append(f"  {{{idx}u,{upper}u,{_float(scale)},{_float(radius)}}},")
    # every item a selected mover can drop lies on the ground as its OT_ITEM mesh (CItem, ADDOBJ in Mover.cpp:7827, 7503)
    drops = mover_drop_items(pack, cfg["movers"])
    for ident, symbol in drops:
        idx, _server, _client, mesh = item(symbol)
        _need(idx == ident, f"drop table id disagrees with propItem for {symbol}")
        scale, radius = on_ground(mesh)
        ground.append(f"  {{{idx}u,{_float(scale)},{_float(radius)}}},")
    # and every item the region respawner lays down (Respawn.cpp:512-528)
    for symbol in cfg.get("items", []):
        idx, _server, _client, mesh = item(symbol)
        if any(idx == ident for ident, _ in drops):
            continue
        scale, radius = on_ground(mesh)
        ground.append(f"  {{{idx}u,{_float(scale)},{_float(radius)}}},")
    return "\n".join([f"static const u32 ff_equipment_type = {typ}u;",
                     "static const FfSocketDef ff_equipment_sockets[] = {", *weapons, "};",
                     "static const FfGoldDef ff_gold_tiers[] = {", *tiers, "};",
                     "static const FfGroundDef ff_ground_items[] = {", *(ground or ["  {0},"]), "};", ""]), keys
