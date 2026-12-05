"""Bind selected resData controls to the playable HUD, without substitute images.

Behavior reference: NukeZero/Flyff-v15, revision 937ca24f966410e13a1a8f8330261b49d5751c51,
Source/Source/_Interface: WndField (CWndStatus, CWndNavigator), WndWorld (target),
WndTaskBar (item/queue slots), ITheme (MakeGaugeVertex). In particular, status
loads GauEmptyNormal/Small into *both* texture roles; the empty tracks are baked
into the status plate. Use the layout's texture IDs and vertex tints for fills.
"""

from pathlib import PurePosixPath

from .media_runtime import _c, _derived, _hud_entry, _integer, _lookup, _need, _pair, _presentation, _size
from .world import CELLS


def _layout(ui, selection):
    roles = {}
    for item in selection["media"]["windows"]:
        layout = _lookup(ui["layouts"], item.get("layout", ui["primary"]), "HUD layout")
        hud = layout["hud"]
        name = item["window"]
        role = next((r for r in ("status", "navigator") if hud[r]["window"] == name), None)
        if name in hud["taskbars"]:
            role = "taskbar"
        if not role:
            continue
        _need(role not in roles, f"duplicate playable {role} window")
        win = layout["windows"][name]
        _need(win["symbol"] == name and win["parentId"] is None, "HUD root identity mismatch")
        default = next((r["at"] for r in hud["windows"] if r["window"] == name), None)
        x, y = _pair(item.get("at", default), f"{role} position")
        vw, vh = _size(hud["referenceViewport"])
        anchor = "UI_ATTACH_POINT_LEFT_TOP"
        if default == [x,y] and role == "navigator":
            x -= vw
            anchor = "UI_ATTACH_POINT_RIGHT_TOP"
        if default == [x,y] and role == "taskbar":
            y -= vh
            anchor = "UI_ATTACH_POINT_LEFT_BOTTOM"
        w,h = _size(win["size"])
        l,t,r,b = [_integer(n, 0, 32767, "client inset") for n in win["clientInsets"]]
        _need(l+r < w and t+b < h, "invalid native client rect")
        ctrls = {}
        for ctrl in win["controls"]:
            _need(ctrl["parentId"] == win["id"] and ctrl["parentSymbol"] == name, "HUD control parent mismatch")
            _need(ctrl["symbol"] not in ctrls, "ambiguous HUD control")
            a,c,d,e = ctrl["rect"]
            dx,dy = (0,0) if "WBS_DOCKING" in ctrl["style"]["decodedFlags"] else (l,t)
            ctrls[ctrl["symbol"]] = (ctrl, (x+dx+a,y+dy+c,d-a,e-c,anchor))
        roles[role] = (name, hud, (x,y,w,h,anchor), (x+l,y+t,w-l-r,h-t-b,anchor), ctrls, layout)
    _need(set(roles) == {"status", "navigator", "taskbar"}, "playable HUD needs selected status, taskbar and navigator windows")
    return roles


def _sprite_cells(image, n, argb):
    _need(image.width % n == 0, "native sprite strip has incomplete cells")
    size = image.width // n
    channels = [(argb >> shift) & 255 for shift in (16,8,0,24)]
    image = image.convert("RGBA").point([round(v * k / 255) for k in channels for v in range(256)])
    return [image.crop((i*size, 0, (i+1)*size, image.height)) for i in range(n)]


def _shortcut_icons(pack):
    icons = []
    for path, column, symbols in [
        ("propMotion.txt", "szIconName", ["MOT_BASE_AUTOATTACK"]),
        # ff_skill_specs' rows in order, so a shortcut slot indexes its icon (call-path spec 09)
        ("propSkill.txt", "szIcon", ["SI_VAG_ONE_CLEANHIT", "SI_ASS_KNU_BURSTCRACK", "SI_VAG_ONE_BRANDISH",
                                     "SI_VAG_ONE_OVERCUTTER", "SI_MER_ONE_SPLMASH", "SI_MER_ONE_KEENWHEEL",
                                     "SI_MER_ONE_BLINDSIDE"]),
    ]:
        data = pack.tables[("client", path)]["data"]
        index = data["columns"].index(column)
        for symbol in symbols:
            rows = [r for r in data["records"] if r["key"].get("symbol") == symbol]
            _need(len(rows) == 1, f"missing or ambiguous client shortcut {symbol}")
            name = rows[0]["values"][index].strip('"')
            _need(name and PurePosixPath(name).name == name and "\\" not in name, "invalid client icon name")
            icons.append("client:Icon/" + name)
    return icons


def prepare_play_hud(pack, selection):
    """Generate private/play_hud.inc, original cook refs and an ordered prefix for ff_textures."""
    from PIL import Image
    media = pack.catalog("media")
    _need(media.get("uiCatalog") == "catalogs/ui.json", "missing native HUD catalog")
    ui = pack.json(media["uiCatalog"])
    roles = _layout(ui, selection)
    refs, textures, lines = set(), {}, []
    images = {k.casefold(): k for k in media["images"]}
    _need(len(images) == len(media["images"]), "ambiguous case-folded image ID")

    def rect(value):
        return "{" + ",".join(map(str,value)) + "}"

    def table(ctype, name, rows):
        _need(rows, f"no native HUD entries: {name}")
        lines.append(f"static const {ctype} {name}[] = {{\n" + ",\n".join(rows) + "\n};")

    def image(source_id, mode="ui"):
        source_id = _lookup(images, source_id.casefold(), "native HUD image ID")
        row = media["images"][source_id]
        return _presentation(row, mode), _size(row["size"])

    def index(key):
        return textures.setdefault(key, len(textures))

    def original(source_id, mode="ui"):
        ref, (w,h) = image(source_id, mode)
        refs.add(ref)
        return index(pack.key(ref)), w, h

    def strip(source_id, n, tint):
        ref, size = image(source_id)
        with Image.open(pack.path(ref), formats=["PNG"]) as source:
            _need(source.size == size, "native HUD strip dimensions disagree")
            cells = _sprite_cells(source, n, tint)
        ids = []
        for i, cell in enumerate(cells):
            dst,key = _derived(pack, ["play-hud-cell", ref, n, i, tint], ".png")
            cell.save(dst)
            ids.append(index(key))
        return ids, cells[0].size

    sn, sh, sw, _, sc, sl = roles["status"]
    tn, th, tw, _, tc, _ = roles["taskbar"]
    nn, nh, nw, nc, _, nl = roles["navigator"]
    table("FfPlayHudRect", "ff_hud_windows", [rect(v) for v in (sw,tw,nw)])
    for role,win,layout in [("status",sn,sl),("nav",nn,nl)]:
        title = ui["stringTables"][layout["stringTable"]]["values"][layout["windows"][win]["title"]["textId"]]
        lines.append(f"static const char ff_hud_{role}_title[] = " + _c(title) + ";")
    bars = []
    for k in ("hp","mp","fp","exp","targetEmpty","targetHp"):
        g = sh["status"]["gauges"][k if k in ("hp","mp","fp","exp") else "hp"]
        ctrl, p = sc[g["control"]]
        _need(ctrl["creation"] == "custom-anchor", f"{k} is not a status anchor")
        tint = {"targetEmpty":0xc8ffffff, "targetHp":0x80ff0f0f}.get(k,g["tintArgb"])
        ids,(w,h) = strip(g["imageId"],3,_integer(tint,0,0xffffffff,"gauge tint"))
        if k.startswith("target"):
            p = (-100,30,200,h,"UI_ATTACH_POINT_CENTER_TOP")
        bars.append("{" + ",".join([rect(p),str(w),str(h),rect(ids)]) + "}")
    table("FfPlayHudBar","ff_hud_bars",bars)
    task = th["taskbars"][tn]
    table("FfPlayHudRect","ff_hud_slots",[rect(tc[task[k]][1]) for k in ("item","skillQueue")])
    _need(tc[task["item"]][1][2] >= 9*32 and tc[task["skillQueue"]][1][2] >= 5*28,
          "selected taskbar cannot hold nine shortcuts and five queue slots")
    table("FfPlayHudSprite","ff_hud_icons",[rect(original(k)) for k in [
        *_shortcut_icons(pack), "client:Icon/icon_ActionSkill.dds", nh["navigator"]["arrowImageId"]]])
    key, ox, oy, mw, mh = _hud_entry(pack, media, {"atlas":"client:Theme/Default/navigator.inc",
                                               "frame":2,"at":[0,0]}, refs, {})
    _need((ox,oy) == (0,0), "unsupported native monster dot pivot")
    lines.append("static const FfPlayHudSprite ff_hud_dot = " + rect((index(key),mw,mh)) + ";")
    lines.append("static const FfPlayHudRect ff_hud_nav = " + rect(nc) + ";")
    buttons = []
    states = ui["buttonStripStates"]["button4"]
    for sym in ["WIDC_BUTTON1","WIDC_UP","WIDC_DOWN","ButtNavLeft","ButtNavZoomIn","ButtNavZoomOut"]:
        if sym in tc:
            ctrl,p = tc[sym]
            draw = ctrl["buttonDrawing"]
            _need(draw["profile"] == "button4", "unsupported native taskbar button")
            img = draw["imageId"]
        else:
            img = "client:Theme/Default/" + sym + ".tga"
            p = (nc[0], nc[1]+{"ButtNavLeft":1,"ButtNavZoomIn":54,"ButtNavZoomOut":70}[sym],16,16,nc[4])
        ids,(w,h) = strip(img,4,0xffffffff)
        p = (p[0],p[1],min(w,p[2]),min(h,p[3]),p[4])
        buttons.append("{" + rect(p) + "," + rect([ids[states.index(k)] for k in ("normal","hover","pressedOrChecked")]) + "}")
    table("FfPlayHudButton","ff_hud_buttons",buttons)

    worlds = pack.catalog("worlds")
    wk = selection.get("world_key") or worlds["registry"][str(selection["world_id"])]["worldKey"]
    world, = [r for r in worlds["worlds"] if r["key"] == wk]
    span = CELLS * _integer(world["descriptor"]["mpu"],1,1024,"minimap MPU")
    cx,cz = _pair(selection["tile"], "minimap center tile")
    radius = _integer(selection["tile_radius"],0,4,"minimap radius") + 1
    tiles = []
    for tile in world["tiles"]:
        x,z = tile["tile"]
        if tile.get("asset") and max(abs(x-cx),abs(z-cz)) <= radius:
            path = PurePosixPath(tile["path"]).with_suffix(".dds")
            i,_,_ = original(tile["source"]+":"+str(path),"neutral")
            tiles.append(rect((x,z,i)))
    table("FfPlayHudTile","ff_hud_tiles",tiles)
    lines.append(f"enum {{ FF_HUD_LAND_SPAN = {span} }};")
    return "\n".join(lines) + "\n", refs, list(textures)
