"""Resolve an explicit HUD and cue selection from a verified local pack."""

import hashlib
import json
import math
import re
import shutil
import subprocess
import wave
from pathlib import Path

from .models import _glb


def _need(condition, message):
    if not condition:
        raise ValueError(message)


def _lookup(mapping, key, what):
    if not isinstance(key, str) or not isinstance(mapping, dict) or key not in mapping:
        raise ValueError(f"unknown {what}: {key!r}")
    return mapping[key]


def _integer(value, low, high, what):
    _need(type(value) is int and low <= value <= high, f"invalid {what}: {value!r}")
    return value


def _pair(value, what):
    _need(isinstance(value, list) and len(value) == 2, f"invalid {what}")
    return tuple(_integer(n, -16777216, 16777216, what) for n in value)


def _size(value):
    w, h = _pair(value, "pixel size")
    _need(0 < w <= 16384 and 0 < h <= 16384 and w*h <= 16777216, "invalid image dimensions")
    return w, h


def _c(value):
    data = value.encode("utf-8")
    _need(0 not in data, "NUL in asset key")
    return '"' + ''.join(chr(b) if 32 <= b < 127 and chr(b) not in '"\\?' else f"\\{b:03o}" for b in data) + '"'


def _derived(pack, identity, suffix):
    name = hashlib.sha256(json.dumps(identity, ensure_ascii=True, separators=(",", ":")).encode()).hexdigest() + suffix
    directory = pack.derived_root / "media"
    directory.mkdir(parents=True, exist_ok=True)
    return directory / name, "flyff-derived/media/" + name


def _bake_frame(src, dest, page_size, size, uv):
    from PIL import Image
    _need(isinstance(uv, list) and len(uv) == 4 and
          all(isinstance(p, list) and len(p) == 2 and all(type(v) in (int, float)
              and math.isfinite(v) and abs(v) <= 65536 for v in p) for p in uv), "invalid atlas quad UVs")
    with Image.open(src, formats=["PNG"]) as source:
        _need(source.size == page_size, "atlas page dimensions differ from image")
        page = source.convert("RGBA")
    sw, sh = page_size
    w, h = size
    out = Image.new("RGBA", size)
    source, pixels = page.load(), out.load()
    (u0,v0),(u1,v1),(u2,v2),(u3,v3) = uv
    for y in range(h):
        t = (y + 0.5) / h
        for x in range(w):
            s = (x + 0.5) / w
            if s + t <= 1:
                u, v = u0 + s*(u1-u0) + t*(u2-u0), v0 + s*(v1-v0) + t*(v2-v0)
            else:
                u, v = u3 + (1-t)*(u1-u3) + (1-s)*(u2-u3), v3 + (1-t)*(v1-v3) + (1-s)*(v2-v3)
            pixels[x,y] = source[math.floor(u*sw) % sw, math.floor(v*sh) % sh]
    out.save(dest, format="PNG")


def _presentation(image, mode):
    if mode == "neutral":
        return image["asset"]
    if mode == "ui":
        return image.get("uiAsset") or image["asset"]
    _need(isinstance(mode, str) and re.fullmatch(r"0x[0-9a-f]{8}", mode), "invalid image presentation")
    if mode == "0x00000000":
        return image["asset"]
    return _lookup(image.get("variants"), mode, "image color key")


def _hud_entry(pack, cat, item, refs, baked):
    _need(isinstance(item, dict), "expected a HUD entry")
    x, y = _pair(item.get("at"), "HUD pivot")
    if "image" in item:
        _need(not (item.keys() - {"image","presentation","at"}), "unexpected HUD image field")
        image = _lookup(cat["images"], item["image"], "image ID")
        ref = _presentation(image, item.get("presentation", "ui"))
        key = pack.key(ref)
        _need(ref.endswith(".png"), "UI image is not a PNG output")
        refs.add(ref)
        w, h = _size(image["size"])
    else:
        _need(not (item.keys() - {"atlas","frame","locale","at"}), "unexpected HUD atlas field")
        atlas = _lookup(cat["atlases"], item.get("atlas"), "atlas ID")
        locale = item.get("locale", "")
        layout = _lookup(atlas["locales"], locale, "atlas locale")
        _need(layout.get("sampler") == {"addressU":"repeat", "addressV":"repeat", "filter":"nearest"},
              "unsupported atlas sampler")
        index = _integer(item.get("frame"), 0, len(layout["frames"])-1, "populated atlas frame")
        frame = layout["frames"][index]
        page = layout["pages"][_integer(frame["page"], 0, len(layout["pages"])-1, "atlas page")]
        image = _lookup(cat["images"], page["imageId"], "atlas image ID")
        argb = _integer(page["keyArgb"], 0, 0xffffffff, "atlas color key")
        ref = _presentation(image, f"0x{argb:08x}")
        _need(ref == page["asset"] and ref.endswith(".png"), "atlas page/key binding mismatch")
        _need(_size(page["size"]) == _size(image["size"]), "atlas page/image size mismatch")
        w, h = _size(frame["size"])
        cx, cy = _pair(frame["center"], "atlas pivot")
        x, y = x - cx, y - cy
        ident = (item["atlas"], locale, index)
        if ident not in baked:
            dest, key = _derived(pack, ["frame", *ident], ".png")
            _bake_frame(pack.path(ref), dest, _size(page["size"]), (w,h), frame["uv"])
            baked[ident] = key
        key = baked[ident]
    return key, x, y, w, h


def _window_entries(pack, cat, ui, item):
    from PIL import Image
    _need(isinstance(item, dict) and not (item.keys() - {"window","layout","at"}), "invalid window selection")
    layout_id = item.get("layout", ui.get("primary"))
    layout = _lookup(ui["layouts"], layout_id, "UI layout")
    symbol = item.get("window")
    win = _lookup(layout["windows"], symbol, "native window")
    _need(win["symbol"] == symbol and win["parentId"] is None, "native root identity mismatch")
    hud = layout.get("hud", {})
    default = next((p["at"] for p in hud.get("windows", []) if p["window"] == symbol), None)
    x, y = _pair(item.get("at", default), "desktop position (supply at for a non-HUD window)")
    w, h = _size(win["size"])
    anchor = "UI_ATTACH_POINT_LEFT_TOP"
    if default == [x,y]:
        vw, vh = _size(hud["referenceViewport"])
        if symbol == hud.get("navigator", {}).get("window"):
            x -= vw
            anchor = "UI_ATTACH_POINT_RIGHT_TOP"
        elif symbol in hud.get("taskbars", {}):
            y -= vh
            anchor = "UI_ATTACH_POINT_LEFT_BOTTOM"

    def picture(image_id):
        img = _lookup(cat["images"], image_id, "native window image")
        ref = _presentation(img, "ui")
        with Image.open(pack.path(ref), formats=["PNG"]) as source:
            _need(source.size == _size(img["size"]), "window image dimensions differ from catalog")
            return source.convert("RGBA")

    def tile(row, size, root):
        count, step = (12,16) if root else (9,8)
        ids = row.get("skinTileImageIds")
        _need(isinstance(ids,list) and len(ids) == count, "incomplete native tile set")
        cells = [picture(i) for i in ids]
        _need(all(c.size == (step,step) for c in cells), "invalid native skin tile dimensions")
        nx, ny = (n//step for n in size)
        surface = Image.new("RGBA", size)
        for j in range(ny):
            for i in range(nx):
                col = 0 if i == 0 else 2 if i == nx-1 else 1
                if root:
                    band = 0 if j == 0 else 1 if j == 1 else 3 if j == ny-1 else 2
                else:
                    band = 0 if j == 0 else 2 if j == ny-1 else 1
                surface.paste(cells[band*3+col], (step*i,step*j))
        return surface

    background = None
    tiled = bool(win["tileRaw"])
    if not "WBS_NODRAWFRAME" in win["style"]["decodedFlags"]:
        if tiled:
            w, h = _size([(w+15)//16*16,(h+15)//16*16])
            background = tile(win,(w,h),True)
        elif win["imageId"] is not None:
            background = picture(win["imageId"]).crop((0,0,w,h))
        elif win.get("texture"):
            raise ValueError(f"unresolved window texture for {symbol}")
    insets = win["clientInsets"]
    _need(isinstance(insets, list) and len(insets) == 4, "invalid native client insets")
    left, top, _, _ = [_integer(n, 0, 32767, "client inset") for n in insets]
    buttons = []
    for ordinal, ctrl in enumerate(win["controls"]):
        _need(ctrl["parentId"] == win["id"] and ctrl["parentSymbol"] == symbol, "control parent mismatch")
        if ctrl["creation"] != "native-widget" or not ctrl["flags"]["visible"]:
            continue
        style = ctrl["style"]["decodedFlags"]
        if "WBS_NODRAWFRAME" in style:
            continue
        rect = ctrl["rect"]
        _need(isinstance(rect,list) and len(rect) == 4, "invalid native control rect")
        l,t,r,b = [_integer(n,-65536,65536,"control coordinate") for n in rect]
        cw, ch = r-l, b-t
        if cw <= 0 or ch <= 0:
            continue
        ox, oy = (0,0) if "WBS_DOCKING" in style else (left,top)
        l,t = l+ox,t+oy
        draw = ctrl.get("buttonDrawing")
        if ctrl["typeSymbol"] == "WTYPE_BUTTON":
            _need(isinstance(draw, dict), "missing button drawing contract")
            profile = draw["profile"]
            if profile in ("text","menuItem","untextured"):
                continue
            states = _lookup(ui["buttonStripStates"], profile, "button strip profile")
            _need(profile in ("button4","toggle6") and len(states) == (4 if profile == "button4" else 6),
                  "invalid native button strip")
            img = picture(draw["imageId"])
            fw, fh = _size(draw["frameSize"])
            _need(img.size == (fw*len(states),fh), "button strip/frame dimensions disagree")
            bounds = max(0,-l), max(0,-t), min(cw,fw,w-l), min(ch,fh,h-t)
            cl,ct,cr,cb = bounds
            if cl >= cr or ct >= cb:
                continue
            if ctrl["flags"]["disabled"]:
                chosen = ["disabled" if profile == "button4" else "disabledOff"]
            elif profile == "button4":
                chosen = ["normal","hover","pressedOrChecked"]
            else:
                chosen = ["normalOff","hoverOff"]
            keys = []
            for state in chosen:
                _need(state in states, "missing button strip state")
                dx = fw*states.index(state)
                dest, key = _derived(pack, ["button",layout_id,symbol,ordinal,state], ".png")
                img.crop((dx+cl,ct,dx+cr,cb)).save(dest)
                keys.append(key)
            buttons.append((keys, x+l+cl,y+t+ct,cr-cl,cb-ct,anchor))
        elif tiled and background is not None and ctrl["typeSymbol"] in {
                "WTYPE_STATIC","WTYPE_EDITCTRL","WTYPE_TEXT","WTYPE_LISTBOX","WTYPE_LISTCTRL",
                "WTYPE_COMBOBOX","WTYPE_TREECTRL"} and ctrl.get("texture"):
            if ctrl["tileRaw"]:
                sw = cw - (16 if "WBS_VSCROLL" in style else 0)
                if sw <= 0:
                    continue
                child = tile(ctrl, _size([sw,ch]), False)
            else:
                child = picture(ctrl["imageId"])
            background.alpha_composite(child,(l,t))
    rows = []
    if background is not None:
        dest, key = _derived(pack, ["window",layout_id,symbol], ".png")
        background.save(dest)
        rows.append(([key], x,y,w,h,anchor))
    return rows + buttons


def _audio_key(pack, ref, refs, converted, *, stream=False):
    original = pack.key(ref)
    ext = Path(ref).suffix.lower()
    _need(ext in {".mp3",".flac",".wav",".ogg",".opus"}, "unsupported cooked audio type")
    if stream or ext in {".wav",".ogg",".opus"}:
        path = pack.path(ref)
        try:
            with wave.open(str(path), "rb") as wav:
                native = wav.getsampwidth() == 2 and wav.getcomptype() == "NONE"
        except (wave.Error, EOFError):
            native = False
        if not native:
            if ref not in converted:
                ffmpeg = shutil.which("ffmpeg")
                _need(ffmpeg, "ffmpeg is required to prepare this audio as PCM16 for Kaigen")
                dest, key = _derived(pack, ["pcm16", original], ".wav")
                run = subprocess.run([ffmpeg, "-nostdin", "-y", "-v", "error", "-xerror",
                                      "-f", "ogg" if ext in (".opus",".ogg") else ext[1:],
                                      "-i", str(path), "-map_metadata", "-1",
                                      "-map", "0:a:0", "-c:a", "pcm_s16le", str(dest)],
                                     capture_output=True, check=False)
                _need(not run.returncode, f"could not decode verified audio: {ref}")
                converted[ref] = key
            return converted[ref]
    refs.add(ref)
    return original


def _music_regions(pack, selection, music):
    worlds = pack.catalog("worlds")
    reg = _lookup(worlds["registry"], str(selection["world_id"]), "music world")
    world, = [w for w in worlds["worlds"] if w["key"] == reg["worldKey"]]
    def cue_id(symbol):
        rows = [r for r in music.values() if symbol in r.get("symbols", [])]
        _need(len(rows) == 1 and rows[0]["status"] == "bound", "unbound or ambiguous music: " + symbol)
        return rows[0]["id"]
    zone_ids = [cue_id("BGM_TO_FLARIS"), cue_id("BGM_FI_FLARIS")]
    level = cue_id("BGM_IN_LEVELUP")
    zones = []
    for row in pack.json(world["sidecars"][".rgn"]["asset"]):
        if row["kind"] != "region" or row.get("music") not in zone_ids:
            continue
        rect = row["rect"]
        _need(len(rect) == 4 and all(type(x) is int and -2147483648 <= x < 2147483648 for x in rect)
              and rect[0] < rect[2] and rect[1] < rect[3] and row["direct_music"] in (0,1),
              "invalid native music region")
        zones.append((*rect, row["music"], bool(row["direct_music"])))
    _need(set(zone_ids) == {z[4] for z in zones}, "selected world does not contain both Flaris BGM triggers")
    return zone_ids, zones, level


def _combat_audio(pack, selection):
    game = selection["gameplay"]
    models = pack.catalog("models")["bindings"]
    motion_sets = dict(selection.get("model_motions", {}))
    player = selection["player"]
    motion_sets[player] = selection.get("motions", motion_sets.get(player, []))
    events, impacts, monsters, sfx, cache = [], {}, {}, set(), {}
    for key, tokens in motion_sets.items():
        binding = _lookup(models, key, "actor")
        if binding["type"] != 5:
            continue
        for token in dict.fromkeys(tokens):
            if token in ("MTI_STAND","MTI_WALK","MTI_RUN"):
                continue
            motion = _lookup(binding["motions"], token, "combat motion")
            ref = motion["asset"]
            if ref not in cache:
                doc, _ = _glb(pack.path(ref))
                clips = doc["extras"]["flyffRig"]["clips"]
                _need(len(clips) == 1, "ambiguous bound combat motion")
                cache[ref] = clips[0]
            clip = cache[ref]
            for a in clip["attributes"]:
                if not (a["flags"] & 2) or a["soundId"] <= 0:
                    continue
                delay = a["seconds"]
                _need(math.isfinite(delay) and 0 <= delay <= clip["durationSeconds"] + 0.001,
                      "sound attribute outside combat motion")
                cue = _integer(a["soundId"], 1, 0xffffffff, "animation sound ID")
                events.append((binding["index"], token, delay, cue))
                sfx.add(cue)

    table = pack.tables["client", "propMover.txt"]["data"]
    wanted = set(game["movers"])
    for row in table["records"]:
        if row["key"].get("symbol") not in wanted:
            continue
        wanted.remove(row["key"]["symbol"])
        item = row["references"].get("dwAtk1")
        _need(item and item["domain"] == "item" and type(item["id"]) is int,
              "unresolved native monster active-hand item dwAtk1")
        monsters[row["key"]["id"]] = item["id"]
    _need(not wanted, f"unresolved client mover(s) for combat sound: {sorted(wanted)}")
    table = pack.tables["client", "propItem.txt"]["data"]
    symbols = {game["sword"], game["knuckle"]}
    virtual_items = set(monsters.values())
    for row in table["records"]:
        item_id, symbol = row["key"]["id"], row["key"].get("symbol")
        if symbol not in symbols and item_id not in virtual_items:
            continue
        symbols.discard(symbol)
        virtual_items.discard(item_id)
        field = row["values"][table["columns"].index("dwSndAttack1")]
        if field is None or field == 0:
            continue
        link = row["references"].get("dwSndAttack1")
        _need(link and link["domain"] == "sound" and type(link.get("id")) is int,
              "unresolved active-hand impact cue")
        impacts[item_id] = link["id"]
        sfx.add(link["id"])
    _need(not symbols and not virtual_items, "missing client active-hand item")
    return events, impacts, monsters, sorted(sfx)


def prepare_media(pack, selection, extra_textures=()):
    """Return C data and original cook refs; write native-size frame/audio derivatives in private staging."""
    cfg = selection.get("media", {})
    _need(isinstance(cfg, dict) and not (cfg.keys() - {"windows","hud","music","sfx"}), "unexpected media selection")
    cat = pack.catalog("media")
    _need(cat.get("schema") == "sol-eremus.flyff-local/media/v1", "unsupported media catalog")
    refs, baked, converted = set(), {}, {}
    hud = cfg.get("hud", [])
    _need(isinstance(hud, list) and len(hud) <= 1024, "invalid HUD entry list")
    textures, placements = {}, []
    for key in extra_textures:
        _need(isinstance(key,str) and key.endswith(".png"), "extra HUD texture must be a PNG key")
        if key.startswith("flyff-local/"):
            ref = key.removeprefix("flyff-local/")
            _need(pack.key(ref) == key, "unverified extra HUD texture")
            refs.add(ref)
        else:
            rel = Path(key.removeprefix("flyff-derived/"))
            _need(key.startswith("flyff-derived/") and not rel.is_absolute() and ".." not in rel.parts and
                  (pack.derived_root / rel).resolve().is_relative_to(pack.derived_root.resolve()) and
                  (pack.derived_root / rel).is_file(), "unverified derived HUD texture")
        textures.setdefault(key, len(textures))
    rows = []
    windows = cfg.get("windows", [])
    _need(isinstance(windows, list) and len(windows) <= 128, "invalid native window list")
    if windows:
        _need(cat.get("uiCatalog") == "catalogs/ui.json", "missing or redirected native UI catalog")
        ui = pack.json(cat["uiCatalog"])
        _need(ui.get("schema") == "sol-eremus.flyff-local/ui/v1", "unsupported native UI catalog")
        for item in windows:
            rows.extend(_window_entries(pack,cat,ui,item))
    for item in hud:
        key, x, y, w, h = _hud_entry(pack, cat, item, refs, baked)
        rows.append(([key],x,y,w,h,"UI_ATTACH_POINT_LEFT_TOP"))
    _need(len(rows) < 32767, "too many native HUD layers")
    for keys, x, y, w, h, anchor in rows:
        tex = [textures.setdefault(key, len(textures)) for key in keys]
        hover = 1+tex[1] if len(tex)>1 else 0
        press = 1+tex[2] if len(tex)>2 else 0
        placements.append(f"  {{{tex[0]}u,{x},{y},{w},{h},{anchor},{hover}u,{press}u}},")
    cues = []
    sfx = cfg.get("sfx", [])
    _need(isinstance(sfx, list) and len(sfx) <= 4096, "invalid SFX list")
    music_ids = [cfg["music"]] if "music" in cfg else []
    region_ids, zones, level, events, impacts, mob_items, streams = [], [], 0, [], {}, {}, []
    combat_cues = set()
    if "gameplay" in selection:
        table = _lookup(cat["cues"], cat["defaultTables"]["music"], "music table")
        region_ids, zones, level = _music_regions(pack, selection, table["byId"])
        events, impacts, mob_items, combat_sfx = _combat_audio(pack, selection)
        music_ids += [i for i in [*region_ids, level] if i not in music_ids]
        sfx = [*sfx, *(i for i in combat_sfx if i not in sfx)]
        combat_cues = set(combat_sfx) - set(cfg.get("sfx", []))
    for kind, ids in [("music",music_ids), ("sfx",sfx)]:
        seen = set()
        for number in ids:
            _integer(number, 0, 0xffffffff, kind+" cue ID")
            _need(number not in seen, f"duplicate {kind} cue {number}")
            seen.add(number)
            table_id = _lookup(cat["defaultTables"], kind, "default cue table")
            table = _lookup(cat["cues"], table_id, "cue table")
            _need(table["kind"] == kind, "cue table kind mismatch")
            cue = _lookup(table["byId"], str(number), f"{kind} ID in {table_id}")
            _need(cue["id"] == number, "cue identity mismatch")
            # a combat cue found from the selected motions whose sound.inc row names a file the install lacks, with no source
            # or asset (MI_BABARI's SND_NPC_FLYBATDMGDIE1), plays nothing, as the client's load of an absent file does
            if cue["status"] == "silent" or (kind == "sfx" and number in combat_cues and cue["status"] == "unmapped"
                                          and cue.get("asset") is None and cue.get("sourceId") is None):
                _need(cue.get("asset") is None, "silent cue unexpectedly has audio")
                key = "NULL"
            else:
                _need(cue["status"] == "bound", f"unresolved {kind} cue {number} in {table_id}")
                audio = _lookup(cat["audio"], cue.get("sourceId"), "cue audio ID")
                ref = audio.get("asset")
                _need(ref and cue["asset"] == ref, "cue source/asset mismatch")
                stream = kind == "music" and number in region_ids
                loader_key = _audio_key(pack, ref, refs, converted, stream=stream)
                key = _c(loader_key)
                if stream:
                    cooked_wav = (pack.derived_root / loader_key.removeprefix("flyff-derived/")
                                  if loader_key.startswith("flyff-derived/") else pack.path(ref))
                    with wave.open(str(cooked_wav), "rb") as wav:
                        frames, channels = wav.getnframes(), wav.getnchannels()
                        _need(frames > 0 and channels in (1,2), "invalid BGM stream")
                    qoa_bytes = 8 + ((frames+5119)//5120)*(8+16*channels) + ((frames+19)//20)*8*channels
                    path = _c("cooked/" + Path(loader_key).with_suffix(".qoa").as_posix())
                    streams.append(f"  {{{number}u,{path},{qoa_bytes}ull}},")
            cues.append(f"  {{{number}u,{'true' if kind == 'music' else 'false'},{key}}},")
    def data(name, ctype, rows, empty):
        return "\n".join([f"enum {{ FF_{name.upper()}_COUNT = {len(rows)} }};",
                          f"static {ctype} ff_{name}[{max(1,len(rows))}] = {{",
                          *(rows or [empty]), "};"])
    return "\n".join([data("textures", "const char *const", [_c(k) + "," for k in textures], "NULL"),
                      data("placements", "const FfHudPlacement", placements, "{0}"),
                      data("zones", "const FfAudioZone", [
                          f"  {{{x},{z},{r},{b},{i}u,{str(loop).lower()}}}," for x,z,r,b,i,loop in zones], "{0}"),
                      data("sounds", "const FfMotionSound", [
                          f"  {{{i}u,{_c(t)},{delay:.9e}f,{cue}u}}," for i,t,delay,cue in events], "{0}"),
                      data("impacts", "const FfAudioPair", [f"  {{{i}u,{j}u}}," for i,j in impacts.items()], "{0}"),
                      data("mob_items", "const FfAudioPair", [f"  {{{i}u,{j}u}}," for i,j in mob_items.items()], "{0}"),
                      data("streams", "const FfMusicStream", streams, "{0}"),
                      f"#define FF_LEVEL_MUSIC {level}u",
                      data("cues", "const FfCue", cues, "{0}"), ""]), refs
