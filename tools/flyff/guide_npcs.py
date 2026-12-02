"""Bind the applet and NPC that satisfy the native store and bank guide gates.

CWndTaskBar appends APP_VENDOR_REVISION to the task menu and CWndManager creates
that applet, so the store step opens the player's own Private Shop window. The
bank step runs CWndWorld::ShowMoverMenu -> MMI_BANKING -> SendOpenBankWnd, which
the client answers with APP_COMMON_BANK; the menu exists only on a mover whose
character block declares AddMenu(MMI_BANKING), at less than 20 units.
"""

from .media_runtime import _lookup, _need, _presentation
from .play_data import _one, _uint
from .tutorial_data import GUIDE, _steps, _strings
import math

from .world import CELLS, _cstring, _float, _integer, compile_world


STORE_WINDOW = "APP_VENDOR_REVISION"
BANK_WINDOW = "APP_COMMON_BANK"
BANK_MENU = "MMI_BANKING"
VENDOR_ICON = "client:icon/icon_applet.dds"
MENU_RANGE = 20.0


def _captions(ui):
    _need(isinstance(ui.get("stringTables"), dict) and ui["stringTables"], "missing UI string tables")
    return _one((table["values"] for source, table in ui["stringTables"].items()
                 if source.startswith("client:") and isinstance(table, dict)
                 and isinstance(table.get("values"), dict)), "client resData strings")


def _window(layout, symbol, expected_id):
    win = _lookup(layout["windows"], symbol, symbol + " window")
    _need(win["id"] == expected_id and win["parentId"] is None and win["size"][0] > 0 and win["size"][1] > 0,
          symbol + " is not the expected native root window")
    _need(win["style"]["decodedFlags"] == ["WBS_CAPTION", "WBS_MOVE", "WBS_SOUND"], symbol + " is not a caption window")
    return win


def _image(pack, wanted, why):
    images = pack.catalog("media")["images"]
    matches = [key for key in images if key.casefold() == wanted]
    _need(len(matches) == 1, f"missing or ambiguous native {why} image")
    row = images[matches[0]]
    ref = _presentation(row, "ui")
    try:
        key = pack.key(ref)
    except ValueError:
        ref = row["asset"]
        key = pack.key(ref)
    _need(ref.endswith(".png"), f"{why} is not a PNG output")
    return key, tuple(row["size"])


def _symbols(pack, source, path):
    doc = pack.tables[source, path]
    _need(doc["category"] == "definitions" and doc["status"] == "parsed", f"{path} is not parsed")
    return doc["data"]["symbols"]


def _name(pack, records, character):
    rows = [row for row in records if row["blockPath"][0] == character]
    label = _one((row["fields"]["text"] for row in rows if row["op"] == "SetName"), f"{character} name")
    image = _one((row["fields"]["assetOrText"] for row in rows if row["op"] == "SetImage"), f"{character} portrait")
    strings = _strings(pack, ("client", "character.txt.txt"))
    _need(label in strings and image in strings, f"{character} lacks native name or portrait text")
    portrait = strings[image]
    _need(portrait.endswith(".tga") and "/" not in portrait, f"{character} portrait is not a native portrait file")
    return strings[label], portrait


def prepare_guide_npcs(pack, selection):
    """Return private/guide_npcs.inc, its PNG refs and the gate step numbers."""
    media = pack.catalog("media")
    _need(media.get("uiCatalog") == "catalogs/ui.json", "missing native UI catalog")
    ui = pack.json(media["uiCatalog"])
    layout = _lookup(ui["layouts"], ui["primary"], "primary layout")
    values = _captions(ui)
    store = _window(layout, STORE_WINDOW, 591)
    bank = _window(layout, BANK_WINDOW, 396)
    for win in (store, bank):
        _need(values.get(win["title"]["textId"]), "window title has no native string")
    text = _symbols(pack, "client", "defineText.h")
    for name in ("TID_MMI_DIALOG", "TID_MMI_BANKING"):
        _need(type(text.get(name)) is int, f"missing native text id {name}")
    menu = _uint(text["TID_MMI_BANKING"] - text["TID_MMI_DIALOG"])
    applets = {win["id"] for win in layout["windows"].values() if win["parentId"] is None}
    steps = _steps(pack.tables[GUIDE], _strings(pack, ("client", "Client/Guide.txt.txt")), applets)
    gates = {sequence: argument for sequence, _, condition, argument, *_ in steps if condition == 7}
    _need(gates.get(28) == store["id"] and gates.get(29) == bank["id"],
          "guide no longer gates the store on the private shop applet and the bank on APP_COMMON_BANK")
    icon, _ = _image(pack, VENDOR_ICON, "applet icon")
    records = pack.tables["client", "character.inc"]["data"]["records"]
    banks = {row["blockPath"][0] for row in records if row["op"] == "AddMenu"
             and row["fields"].get("menu") == BANK_MENU}
    _need(banks, "no character declares the native bank menu")
    world, mover, found = window_movers(pack, selection)
    choices = []
    for placement, row in found:
        character = (row or {}).get("mover", {}).get("character_key")
        if character in banks:
            dx, dz = placement.position[0] - world.focus[0], placement.position[2] - world.focus[2]
            choices.append((dx * dx + dz * dz, character, placement))
    _need(choices, "no bank NPC on the prepared tiles; widen the selected window")
    _, character, placement = min(choices, key=lambda c: (c[0], c[1]))
    name, portrait = _name(pack, records, character)
    art, (art_w, art_h) = _image(pack, "client:char/" + portrait.casefold(), "bank portrait")
    index = placement.model_key.partition(":")[2]
    lines = ["static const FfGuideApplet ff_guide_store = {",
             f"  {store['id']}u,{_cstring(values[store['title']['textId']])},{_cstring(icon)},"
             f"{store['size'][0]},{store['size'][1]}}};",
             "static const FfGuideNpc ff_guide_bank = {",
             f"  {mover}u,{_uint(int(index))}u,"
             + "{" + ",".join(_float(v) for v in placement.position) + "},",
             f"  {_cstring(name)},{_cstring(art)},{art_w},{art_h},{_cstring(values[bank['title']['textId']])},"
             f"{menu}u,{bank['id']}u,{_float(MENU_RANGE)}}};", ""]
    return "\n".join(lines), {r.removeprefix("flyff-local/") for r in (icon, art)}, (28, 29)


def window_movers(pack, selection):
    """Every DYO mover the selected tile window owns, with its sidecar row.

    A mover belongs to the tile its reflected position floors into, so only the selected
    window may satisfy a gate, however a world is bucketed later.
    """
    mover = _uint(_symbols(pack, "server", "define.h")["OT_MOVER"])
    world = compile_world(pack, selection)
    center = tuple(_integer(n, 0, 1023, "tile") for n in selection["tile"])
    radius = _integer(selection["tile_radius"], 0, 4, "tile_radius")
    span = CELLS * world.mpu
    rows = {(p["modelKey"], tuple(p["position_gltf"])): p for p in pack.json(_sidecar(pack, selection))
            if p.get("mover")}
    found = []
    for tile in world.tiles.values():
        for placement in tile.placements:
            owner = (math.floor(placement.position[0] / span), math.floor(-placement.position[2] / span))
            if (placement.type_id == mover and owner == tuple(tile.coord)
                    and max(abs(owner[0] - center[0]), abs(owner[1] - center[1])) <= radius):
                found.append((placement, rows.get((placement.model_key, tuple(placement.position)))))
    return world, mover, found


def _sidecar(pack, selection):
    catalog = pack.catalog("worlds")
    entry = catalog["registry"][str(selection["world_id"])]
    world = _one((w for w in catalog["worlds"] if w["key"] == entry["worldKey"]), "world descriptor")
    side = world["sidecars"][".dyo"]
    _need(side and side.get("asset"), "world has no DYO sidecar")
    return side["asset"]
