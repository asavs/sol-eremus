"""Resolve the two active-hand weapons and the ground Penya tiers from verified records."""

import math

from .models import _glb
from .guide_npcs import _symbols
from .play_data import _motion, _need, _one, _radius, _ref, _row, _uint, mover_drop_items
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


def _carrier(pack, selection, models):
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
    return shard["data"], carrier


def _item_mesh(pack, models, typ, symbol):
    rows = [_row(pack.tables[origin, "propItem.txt"]["data"], "item", symbol) for origin in ("server", "client")]
    ident = rows[0][2]
    _need(rows[1][2] == ident, "client and server equipment identities differ")
    idx = _uint(ident["id"])
    key = f"{typ}:{idx}"
    mesh = models["bindings"].get(key, {})
    _need(mesh.get("index") == idx and mesh["type"] == typ and mesh["symbol"] == symbol
          and mesh["kind"] in ("MODELTYPE_MESH", "1") and mesh["status"] == "ready"
          and not mesh.get("ambiguous") and not mesh.get("modular") and mesh.get("asset")
          and mesh["asset"].endswith(".glb"), f"missing rigid OT_ITEM render binding for {symbol}")
    pack.key(mesh["asset"])
    return key, idx, rows[0], rows[1], mesh


def prepare_rides(pack, selection):
    """The starter broom and board as their rider shows them: private/rides.inc, the selection with the rider's mounted
    clips added, and the ride meshes' typed model keys. OBJMSG_MODE_FLY loads the ride's OT_ITEM model
    (ActionMoverMsg.cpp:1090); ProcessState2 plays the item's dwUseMotion + MTA_FSTAND1, MTA_FRUNNING1, MTA_FLTURN1 and
    MTA_FRTURN1 (ActionMoverState2.cpp:468-512); a broom (IK3_STICK) is lifted to CHR bone 0 (MoverRender.cpp:601-608)."""
    models = pack.catalog("models")
    typ = _uint(pack.tables["server", "define.h"]["data"]["symbols"]["OT_ITEM"])
    symbols = _symbols(pack, "client", "defineNeuz.h")
    player = models["bindings"][selection["player"]]
    chr_data, carrier = _carrier(pack, selection, models)
    skin = _one(carrier["skins"], "carrier skin")
    root = carrier["nodes"][skin["joints"][0]]
    _need(root.get("extras", {}).get("sourceJointName", root["name"]) == chr_data["bones"][0]["name"],
          "broom carrier root disagrees with native CHR bone 0")
    keys, clips, defs = set(), list(selection["motions"]), []
    for symbol, kind in (("II_RID_RID_STI_MAGIC", "IK3_STICK"), ("II_RID_RID_BOR_HOVER", "IK3_BOARD")):
        key, idx, (server, refs, _), (client, _, _), _ = _item_mesh(pack, models, typ, symbol)
        use = _one((k for k in server if k.startswith("dwUseMotion")), "ride use motion")
        base = server[use]
        _need(client["dwParts"] == server["dwParts"] == "PARTS_RIDE"
              and client["dwItemKind3"] == server["dwItemKind3"] == kind
              and client.get(use) == base and isinstance(base, str) and base.startswith("MTI_FSTAND1_"),
              f"{symbol}: inconsistent ride type or base motion")
        first = _ref(server, refs, use, "motionSlot")
        keys.add(key)
        poses = []
        for action in ("FSTAND1", "FRUNNING1", "FLTURN1", "FRTURN1"):
            token = f"MTI_{action}_{base.removeprefix('MTI_FSTAND1_')}"
            _need(_motion(player, token) == first + _uint(symbols["MTA_" + action]),
                  f"{symbol}: incorrect mounted motion slot for {token}")
            poses.append(_cstring(token))
            if token not in clips:
                clips.append(token)
        defs.append(f"  {{{idx}u,{int(kind == 'IK3_STICK')},{','.join(poses)}}},")
    return ({**selection, "motions": clips},
            "\n".join([f"static const u32 ff_ride_type = {typ}u;",
                       f"static const CString ff_broom_root = {_cstring(root['name'])};",
                       "static const FfRideDef ff_ride_defs[] = {", *defs, "};", ""]), keys)


def prepare_equipment(pack, selection):
    """Return private/equipment.inc and the extra typed model keys to stage."""
    cfg = selection["gameplay"]
    typ = _uint(pack.tables["server", "define.h"]["data"]["symbols"]["OT_ITEM"])
    models = pack.catalog("models")
    chr_data, carrier = _carrier(pack, selection, models)
    keys, weapons, tiers, ground = set(), [], [], []

    def item(symbol):
        key, idx, server, client, mesh = _item_mesh(pack, models, typ, symbol)
        keys.add(key)
        return idx, server[0], client[0], mesh

    for field, kind, suffix, role in (("sword", "IK3_SWD", "r hand", "rightHand"),
                                       ("knuckle", "IK3_KNUCKLEHAMMER", "r forearm", "knuckle")):
        idx, server, client, _ = item(cfg[field])
        for row in (server, client):
            _need(row["dwItemKind1"] == "IK1_WEAPON" and row["dwItemKind3"] == kind
                  and row["dwParts"] == "PARTS_RWEAPON" and row["bPartFile"] == 0,
                  f"not a supported native active-hand {field}")
        joint, local = _socket(chr_data, carrier, suffix, role)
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
