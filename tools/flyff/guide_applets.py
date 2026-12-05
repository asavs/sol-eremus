"""Bind the native applet windows (resdata plates, names, geometry) for the Flaris slice.

Reference: NukeZero/Flyff-v15 937ca24f966410e13a1a8f8330261b49d5751c51.
FuncApplet.cpp registers each applet ID with its hotkey; WndManager.cpp:2478 creates a window
only when it is absent (focus otherwise), and the applet shortcut destroys an open window, so
keys toggle. WndMap.cpp (__VER >= 9) makes APP_MAP toggle the world-map overlay instead of a
window, painting ``Theme/<language>/<continent>.tga``. WndTaskBar.cpp builds the Start menu
over ``WndTaskMenu.tga`` with 20 px rows at x=10, y=50+22*i. Item grids use 32 px cells
(WndItemCtrl.cpp). Menu captions are each applet's own resdata window title: the TID text
table (Client/Text.txt) is not part of the exported pack, so no caption is invented.
"""

from .media_runtime import _c, _derived, _integer, _lookup, _need, _pair, _presentation, _size, _window_entries
from .play_hud import _sprite_cells

APPLETS = [
    ("APP_STATUS1", "T"),
    ("APP_NAVIGATOR", "N"),
    ("APP_CHARACTER3", "H"),
    ("APP_INVENTORY", "I"),
    ("APP_VENDOR_REVISION", None),
    ("APP_QUEST_EX_LIST", "Q"),
    ("APP_MOTION", "O"),
    ("APP_PARTY", "P"),
    ("APP_MESSENGER_EX", "E"),
    ("APP_MAP", "M"),
    ("APP_COMMON_BANK", None),
    ("APP_SHOPEX", None),
    ("APP_CONFIRM_BUYEX", None),
    ("APP_CONFIRM_SELL", None),
    ("APP_CONFIRM_BANK", None),
    ("APP_BANK_PASSWORD", None),
    ("APP_TRADE_GOLD", None),
    ("APP_COMMUNICATION_CHAT", None),
    ("APP_SKILL3", "K"),
    ("APP_STATE_CONFIRM", None),
    ("APP_QUEITMWARNING", None),
    ("APP_MESSAGEBOX", None),
]

VALUES = {"WIDC_GOLD_NUM", "WIDC_LEVEL", "WIDC_EXP", "WIDC_POINT", "WIDC_NAME",
          "WIDC_BANKGOLD_0", "WIDC_BANKGOLD_1", "WIDC_BANKGOLD_2"}
AREAS = {"WIDC_INVENTORY", "WIDC_CUSTOM1", "WIDC_TABCTRL1", "WIDC_QUEST_LIST_TABCTRL",
         "WIDC_BANK_0", "WIDC_BANK_1", "WIDC_BANK_3", "WIDC_EDIT", "WIDC_HEAD", "WIDC_EDIT1", "WIDC_CONTROL2",
         "WIDC_EDITSELL"}
MENU_IDS = [577, 1000, 764, 1003, 591, 859, 172, 228]
WORLD_MAP_PLATE = "client:Theme/English/Entire Continents.tga"


def _symbol_id(pack, symbol):
    data = pack.tables[("client", "ResData.h")]["data"]["symbols"]
    _need(symbol in data, f"missing native applet symbol {symbol}")
    return _integer(data[symbol], 0, 0xffff, f"{symbol} applet ID")


def _caption(ui, layout, row):
    token = (row.get("title") or {}).get("textId")
    if not token:
        return ""
    values = ui["stringTables"][layout["stringTable"]]["values"]
    _need(token in values, f"missing native caption {token}")
    return values[token]


def _kind(ctrl):
    symbol, type_symbol = ctrl["symbol"], ctrl["typeSymbol"]
    if symbol == "WIDC_CLOSE":
        return 6
    if symbol in ("WIDC_HEAD", "WIDC_EDIT") or type_symbol == "WTYPE_EDITCTRL":
        return 2
    if symbol in AREAS or type_symbol == "WTYPE_CUSTOM":
        return 5
    if symbol in VALUES and type_symbol == "WTYPE_STATIC":
        return 1
    if type_symbol == "WTYPE_TABCTRL":
        return 4
    if type_symbol == "WTYPE_BUTTON":
        return 3
    return 0


def prepare_guide_applets(pack, selection, textures=None):
    """Return (private/applets.inc, original refs, appended texture keys); writes nothing.

    `textures` is the mutable play-HUD texture key list; emitted indices are absolute
    positions in it so the applet tables and the HUD share one atlas index space.
    """
    from PIL import Image
    media = pack.catalog("media")
    _need(media.get("uiCatalog") == "catalogs/ui.json", "missing native UI catalog")
    ui = pack.json(media["uiCatalog"])
    images = {k.casefold(): k for k in media["images"]}
    _need(len(images) == len(media["images"]), "ambiguous case-folded image ID")
    refs, lines, rows, controls, captions = set(), [], [], [], {}
    base = len(textures) if textures is not None else 0
    local_textures = {}

    def index(key):
        if key in local_textures:
            return local_textures[key]
        local_textures[key] = len(local_textures) + base
        return local_textures[key]

    def original(source_id, mode="ui"):
        source_id = _lookup(images, source_id.casefold(), "applet image ID")
        row = media["images"][source_id]
        ref = _presentation(row, mode)
        _need(ref.endswith(".png"), "applet art is not a PNG output")
        refs.add(ref)
        return index(pack.key(ref)), ref, _size(row["size"])

    def local(ref):
        return ref.removeprefix("flyff-local/")

    layout = _lookup(ui["layouts"], ui["primary"], "UI layout")
    wanted = selection.get("applets", {})
    _need(isinstance(wanted, dict) and not (wanted.keys() - {"windows", "at"}), "invalid applets selection")
    chosen = wanted.get("windows") or [w for w, _ in APPLETS]
    _need(isinstance(chosen, list) and all(isinstance(w, str) for w in chosen), "invalid applet window list")
    for symbol, key in APPLETS:
        if symbol not in chosen:
            continue
        ident = _symbol_id(pack, symbol)
        win = _lookup(layout["windows"], symbol, "native applet window")
        _need(win["symbol"] == symbol and win["parentId"] is None, "applet root identity mismatch")
        w, h = _size(win["size"])
        l, t, r, b = [_integer(n, 0, 32767, "client inset") for n in win["clientInsets"]]
        _need(l + r < w and t + b < h, "invalid native client rect")
        if symbol == "APP_MAP":
            plate, _, _ = original(WORLD_MAP_PLATE, "neutral")
            x = y = 0
        else:
            at = (wanted.get("at") or {}).get(symbol)
            x, y = _pair(at, "applet position") if at else (-(w + 16), 150 + 46 * len(rows))
            plate = -1
            if "WBS_NODRAWFRAME" not in win["style"]["decodedFlags"]:
                plan = _window_entries(pack, media, ui, {"window": symbol, "at": [0, 0]})
                _need(plan and len(plan[0][0]) == 1, f"native window plate unavailable: {symbol}")
                plate = index(plan[0][0][0])
        owned = 1 if symbol in ("APP_STATUS1", "APP_NAVIGATOR") else 0
        # WndField.cpp:8435,13669 and WndMessageBox.cpp:202 add WBS_MODAL at InitDialog.
        modal = "WBS_MODAL" in win["style"]["decodedFlags"] or symbol in ("APP_TRADE_GOLD", "APP_QUEITMWARNING", "APP_MESSAGEBOX")
        captions[ident] = _caption(ui, layout, win)
        rows.append("{" + ",".join([str(ident), str(ord(key) if key else 0), str(plate), str(w), str(h),
                                    str(x), str(y), str(w - l - r), str(h - t - b), str(owned),
                                    _c(symbol), _c(captions[ident]), str(int(modal))]) + "},")
        if symbol == "APP_MESSAGEBOX":
            # CWndMessageBox::OnInitialUpdate creates the text and MB_OK button inside the client, not in resdata.
            cw, ch = w - l - r, h - t - b
            controls.append(f'{{{ident},5,{{{l+10},{t+10},{cw-20},{ch-45}}},"WIDC_TEXT","",{{-1,-1,-1}}}},')
            controls.append(f'{{{ident},3,{{{l+cw//2-30},{t+ch-30},60,25}},"WIDC_OK","OK",{{-1,-1,-1}}}},')
        for ctrl in win["controls"]:
            _need(ctrl["parentId"] == win["id"] and ctrl["parentSymbol"] == symbol, "applet control parent mismatch")
            a, c, d, e = ctrl["rect"]
            dx, dy = (0, 0) if "WBS_DOCKING" in ctrl["style"]["decodedFlags"] else (l, t)
            tex = [-1, -1, -1]
            draw = ctrl.get("buttonDrawing")
            if _kind(ctrl) == 3 and isinstance(draw, dict) and draw.get("profile") in ("button4", "toggle6"):
                states = _lookup(ui["buttonStripStates"], draw["profile"], "button strip profile")
                _, ref, size = original(draw["imageId"])
                with Image.open(pack.path(local(ref)), formats=["PNG"]) as source:
                    _need(source.size == size, "applet strip dimensions disagree")
                    cells = _sprite_cells(source, len(states), 0xffffffff)
                ids = []
                for i, cell in enumerate(cells):
                    dst, key = _derived(pack, ["applet-cell", ref, len(states), i], ".png")
                    cell.save(dst)
                    ids.append(index(key))
            controls.append("{" + ",".join([str(ident), str(_kind(ctrl)),
                                            f"{{{a + dx},{c + dy},{d - a},{e - c}}}",
                                            _c(ctrl["symbol"]), _c(_caption(ui, layout, ctrl)),
                                            "{" + ",".join(map(str, tex)) + "}"]) + "},")
    _, close_ref, (cw, ch) = original("client:Theme/Default/ButtWndExit.tga")
    _need(cw % 3 == 0 and 8 <= ch <= 20, "unsupported native close strip")
    with Image.open(pack.path(local(close_ref)), formats=["PNG"]) as source:
        close = _sprite_cells(source, 3, 0xffffffff)
    close_ids = []
    for i, cell in enumerate(close):
        dst, key = _derived(pack, ["applet-close", i], ".png")
        cell.save(dst)
        close_ids.append(index(key))
    _need(close[0].size == (cw // 3, ch), "close strip cell mismatch")

    menu_tex, _, (mw, mh) = original("client:Theme/Default/WndTaskMenu.tga")
    menu_rows = ["{" + _c(captions[i]) + "," + str(i) + "}," for i in MENU_IDS if i in captions]
    _need(menu_rows, "no native Start menu rows")
    lines.append(f"enum {{ FF_APPLET_WINDOW_COUNT = {len(rows)}, FF_APPLET_MENU_COUNT = {len(menu_rows)} }};")
    lines.append("static const FfAppletWindow ff_applet_windows[] = {\n" + "\n".join(rows) + "\n};")
    lines.append("static const FfAppletControl ff_applet_controls[] = {\n" + "\n".join(controls) + "\n};")
    lines.append("static const FfAppletMenuItem ff_applet_menu[] = {\n" + "\n".join(menu_rows) + "\n};")
    lines.append("static const i32 ff_applet_close_tex[] = {" + ",".join(map(str, close_ids)) + "};")
    lines.append(f"static const i32 ff_applet_menu_tex = {menu_tex}, ff_applet_menu_size[2] = {{{mw},{mh}}},"
                 " ff_applet_menu_x = 10, ff_applet_menu_y = 50, ff_applet_menu_w = "
                 f"{mw - 20}, ff_applet_menu_h = 20, ff_applet_menu_pitch = 22;")
    return "\n".join(lines) + "\n", refs, list(local_textures)
