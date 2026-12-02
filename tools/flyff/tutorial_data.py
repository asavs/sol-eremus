"""Bind the private US-v15 Info Pang guide and its reference articles.

Authoring rules come from NukeZero/Flyff-v15 at 937ca24: CWndGuideSystem::LoadGuide
and Process for the ordered declarations, CWndGuideTextMgr::_SetGuideText for the
panel, and CWndTutorial::LoadTutorial for the unlocked articles.
"""

from itertools import pairwise

from PIL import Image

from .media_runtime import _c, _derived, _integer, _lookup, _need, _presentation, _size
from .play_hud import _sprite_cells

GUIDE = ("client", "Client/Guide.inc")
GUIDE_TEXT = ("client", "Client/Guide.txt.txt")
TUTORIAL = ("client", "Client/tutorial.inc")
TUTORIAL_TEXT = ("client", "Client/tutorial.txt.txt")

# Raw archive members this binder was written against; any other client cannot bind.
PINS = {
    "Client/Guide.inc": "1d02497e4ba6c00fea5070c9c4cfdf1514e9babce5ae870c1cfe8f723a3497b3",
    "Client/Guide.txt.txt": "6f53c4e20b33ace025acdbf29bf078081a1626b6e87c19b5a220f580c29edec3",
    "Client/tutorial.inc": "19db06459330d67710a5540faf7b2f8f63e3514aca0d99972fbe1e918812a3e3",
    "Client/tutorial.txt.txt": "c458370c8f74f457a192cd01cbedf9521fbf093e961724fa4ed4062a6aac9fd0",
}

# Native button4 strip order, from the resdata button profile.
STATES = ("hover", "normal", "pressed", "disabled")
PANEL = {"WIDC_TEXT1": "body", "WIDC_NEXT": "next", "WIDC_BUTTON3": "hide"}


def _text(value, what):
    _need(isinstance(value, str) and value.strip(), f"empty {what}")
    return value.replace("\\n", "\n")


def _number(fields, name):
    _need(name in fields and fields[name].isdigit(), f"guide field {name} missing")
    return _integer(int(fields[name]), 0, 1 << 20, f"guide {name}")


def _steps(doc, strings, applets):
    _need(doc["category"] == "helpDeclarations" and doc["status"] == "parsed", "Guide.inc is not parsed")
    tokens = doc["data"]["tokens"]
    steps, seen, i = [], set(), 0
    while i < len(tokens):
        _need(i + 1 < len(tokens) and tokens[i + 1] == "{", f"missing guide block at token {i}")
        block = tokens[i:i + 22]
        _need(len(block) == 22 and block[21] == "}", f"malformed guide block at token {i}")
        _need(list(block[11:19:2]) == ["SEQUENCE", "LEVEL", "CONDITION", "INPUTCHAR"],
              f"unexpected guide field order at token {i}")
        fields = dict(zip(block[2:10:2], block[3:10:2]))
        fields.update(zip(block[11:19:2], block[12:19:2]))
        _need(_number(fields, "KEY") == 1, "guide text is not inline")
        for label in ("BEGINNER", "SHOWLEVEL", "FLAG"):
            _number(fields, label)
        text = strings.get(block[10])
        _need(text is not None, f"missing guide string {block[10]}")
        sequence, level = _number(fields, "SEQUENCE"), _number(fields, "LEVEL")
        condition, argument = _number(fields, "CONDITION"), _number(fields, "INPUTCHAR")
        _need(condition <= 7, f"unknown guide condition {condition}")
        if condition == 7:
            _need(argument in applets, f"guide needs unknown native window {argument}")
        if condition == 3:
            _need(0 < argument <= 255, f"guide needs unknown native key {argument}")
        _need(condition != 4 or (block[20].strip() and block[20] != "0"), "guide needs no chat prefix")
        if sequence:
            _need(sequence not in seen, f"duplicate guide sequence {sequence}")
            seen.add(sequence)
            prefix = "" if block[20] == "0" else _text(block[20], "guide input")
            steps.append((sequence, level, condition, argument, prefix, block[0], _text(text, "guide text"), block[10]))
        i += 22
    _need(steps, "guide declares no sequential steps")
    steps.sort()
    _need([s[0] for s in steps] == list(range(1, len(steps) + 1)), "guide sequences are not contiguous")
    _need(all(a[1] <= b[1] for a, b in pairwise(steps)), "guide levels are not ordered")
    return steps


def _strings(pack, identity):
    doc = pack.tables[identity]
    _need(doc["category"] == "locale" and doc["status"] == "parsed", f"{identity[1]} is not parsed")
    data = doc["data"]["strings"]
    _need(isinstance(data, dict) and data, f"missing strings in {identity[1]}")
    return data


def _articles(pack, strings):
    doc = pack.tables[TUTORIAL]
    _need(doc["category"] == "helpDeclarations" and doc["status"] == "parsed", "tutorial.inc is not parsed")
    tokens = doc["data"]["tokens"]
    _need(tokens and len(tokens) % 4 == 0, "malformed tutorial.inc")
    articles = []
    for i in range(0, len(tokens), 4):
        _need(tokens[i] == "{" and tokens[i + 3] == "}", f"malformed tutorial entry at token {i}")
        article = []
        for name in tokens[i + 1:i + 3]:
            _need(name in strings, f"missing tutorial string {name}")
            article.append(_text(strings[name], "tutorial text"))
        articles.append(tuple(article))
    return articles


def _panel(layout):
    windows = layout["windows"]
    model = _lookup(windows, "APP_GUIDE", "guide model window")
    frame = _lookup(windows, "APP_GUIDE_TEXT", "guide text window")
    _need(model["parentId"] is None and frame["parentId"] is None, "guide windows are not native roots")
    rects = {}
    for control in frame["controls"]:
        name = PANEL.get(control["symbol"])
        if name is None:
            continue
        _need(control["parentId"] == frame["id"], "guide control has a foreign parent")
        x, y, r, b = control["rect"]
        _need(name not in rects and r > x and b > y, "invalid guide control rect")
        rects[name] = (x, y, r - x, b - y)
    _need(set(rects) == set(PANEL.values()), "guide panel lacks a native control")
    return model, frame, rects


def prepare_tutorial(pack, textures):
    """Generate private/tutorial.inc plus the original refs it consumes."""
    _need(isinstance(textures, list), "textures must be the mutable play HUD prefix")
    media = pack.catalog("media")
    _need(media.get("uiCatalog") == "catalogs/ui.json", "missing native UI catalog")
    ui = pack.json(media["uiCatalog"])
    layout = _lookup(ui["layouts"], ui["primary"], "HUD layout")

    for identity in (GUIDE, GUIDE_TEXT, TUTORIAL, TUTORIAL_TEXT):
        _need(pack.tables[identity]["sha256"] == PINS[identity[1]], f"{identity[1]} is not the US-v15 original")
    steps = _steps(pack.tables[GUIDE], _strings(pack, GUIDE_TEXT), {w["id"] for w in layout["windows"].values()})
    articles = _articles(pack, _strings(pack, TUTORIAL_TEXT))
    model, frame, rects = _panel(layout)

    refs = set()
    images = {k.casefold(): k for k in media["images"]}
    _need(len(images) == len(media["images"]), "ambiguous case-folded image ID")

    def rect(values):
        return "{" + ",".join(map(str, values)) + "}"

    def rows(values):
        return ",\n".join("{" + value + "}" for value in values) if values else "{}"

    def index(key):
        if key not in textures:
            textures.append(key)
        return textures.index(key)

    def native(image_id):
        image_id = _lookup(images, image_id.casefold(), "native guide image ID")
        row = media["images"][image_id]
        ref = _presentation(row, "ui")
        refs.add(ref)
        return ref, _size(row["size"])

    def strip(image_id, states):
        ref, size = native(image_id)
        with Image.open(pack.path(ref), formats=["PNG"]) as source:
            _need(source.size == size, "native guide strip dimensions disagree")
            cells = _sprite_cells(source, len(STATES), 0xffffffff)
        picked = []
        for state in states:
            dst, key = _derived(pack, ["guide-button", ref, state], ".png")
            cells[STATES.index(state)].save(dst)
            picked.append(index(key))
        return picked

    mw, mh = _size(model["size"])
    fw, fh = _size(frame["size"])
    hide, next_ = rects["hide"], rects["next"]
    _need(min(hide[0], next_[0]) >= 0 and max(hide[1] + hide[3], next_[1] + next_[3]) <= fh,
          "guide controls fall outside the native panel")
    backdrop_ref, backdrop_size = native("client:Theme/Default/GuideBG.tga")
    _need(backdrop_size == (192, 192), "unexpected native guide backdrop size")
    start = next(s[0] for s in steps if s[1] >= 1)

    lines = [
        "typedef struct { int sequence, level, condition, input; const char *input_string, *event, *text, *key; } FfGuideStep;",
        "static const FfGuideStep ff_guide_steps[] = {",
        rows([",".join(map(str, s[0:4])) + "," + ",".join(_c(v) for v in s[4:8]) for s in steps]),
        "};",
        f"static const int ff_guide_start = {start};",
        "typedef struct { const char *title, *text; } FfGuideArticle;",
        "static const FfGuideArticle ff_guide_articles[] = {",
        rows([",".join(_c(v) for v in a) for a in articles]),
        "};",
        "typedef struct { int x, y, w, h; } FfGuideRect;",
        f"static const FfGuideRect ff_guide_model = {rect((0, 0, mw, mh))};",
        f"static const FfGuideRect ff_guide_frame = {rect((0, 0, fw, fh))};",
        f"static const FfGuideRect ff_guide_body = {rect(rects['body'])};",
        f"static const FfGuideRect ff_guide_next = {rect(next_)};",
        f"static const FfGuideRect ff_guide_hide = {rect(hide)};",
        f"static const int ff_guide_backdrop = {index(pack.key(backdrop_ref))};",
        f"static const int ff_guide_next_tex[3] = {rect(strip('client:Theme/Default/ButtNext.tga', ('normal', 'hover', 'pressed')))};",
        f"static const int ff_guide_hide_tex[3] = {rect(strip('client:Theme/Default/ButtNavZoomOut.tga', ('normal', 'hover', 'pressed')))};",
    ]
    return "\n".join(lines) + "\n", refs
