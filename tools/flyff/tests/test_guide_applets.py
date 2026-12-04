from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from PIL import Image

from tools.flyff.guide_applets import APPLETS, MENU_IDS, prepare_guide_applets


ROOT = Path(__file__).resolve().parents[3]
ID_OF = {"APP_STATUS1":577,"APP_NAVIGATOR":1000,"APP_CHARACTER3":764,"APP_INVENTORY":1003,
         "APP_VENDOR_REVISION":591,"APP_QUEST_EX_LIST":859,"APP_MOTION":172,"APP_PARTY":195,
         "APP_MESSENGER_EX":302,"APP_MAP":228,"APP_COMMON_BANK":396,"APP_COMMUNICATION_CHAT":1014,
         "APP_SHOPEX":280,"APP_CONFIRM_BUYEX":306,"APP_CONFIRM_SELL":114,"APP_CONFIRM_BANK":256,"APP_BANK_PASSWORD":248,
         "APP_TRADE_GOLD":116,"APP_SKILL3":622,"APP_STATE_CONFIRM":287,"APP_QUEITMWARNING":482,"APP_MESSAGEBOX":500}
SIZES = {577:(220,112), 1000:(144,160), 764:(208,512), 1003:(240,464), 591:(448,464),
         859:(336,416), 172:(304,320), 195:(448,336), 302:(352,368), 228:(300,300),
         396:(528,256), 1014:(528,128), 280:(272,416), 306:(272,208), 114:(272,176), 256:(272,176), 248:(272,208),
         116:(272,128), 622:(256,624), 287:(304,128), 482:(320,160), 500:(256,144)}
CONTROLS = {1003:[("WIDC_INVENTORY","WTYPE_TABCTRL",(8,250,226,400)),
                 ("WIDC_GOLD_NUM","WTYPE_STATIC",(102,404,206,424)),
                 ("WIDC_GOLD","WTYPE_CUSTOM",(72,403,93,424))],
            1014:[("WIDC_HEAD","WTYPE_EDITCTRL",(2,104,86,120)),
                  ("WIDC_EDIT","WTYPE_CUSTOM",(120,110,482,124)),
                  ("WIDC_CUSTOM1","WTYPE_CUSTOM",(-4,8,508,78)),
                  ("WIDC_CLOSE","WTYPE_BUTTON",(498,80,513,94))],
            764:[("WIDC_TABCTRL1","WTYPE_TABCTRL",(8,12,204,466))],
            280:[("WIDC_INVENTORY","WTYPE_TABCTRL",(8,20,228,244))],
            396:[("WIDC_BANK_0","WTYPE_CUSTOM",(8,30,168,222))],
            306:[("WIDC_OK","WTYPE_BUTTON",(44,132,100,152))],
            256:[("WIDC_OK","WTYPE_BUTTON",(8,92,80,112)), ("WIDC_EDIT1","WTYPE_EDITCTRL",(100,48,232,68)),
                 ("WIDC_CHANGE_PASS","WTYPE_BUTTON",(180,92,252,112)), ("WIDC_CANCEL","WTYPE_BUTTON",(92,92,164,112))],
            248:[("WIDC_EDIT1","WTYPE_EDITCTRL",(114,44,246,64)), ("WIDC_EDIT2","WTYPE_EDITCTRL",(114,72,242,92)),
                 ("WIDC_EDIT3","WTYPE_EDITCTRL",(114,100,242,120)), ("WIDC_OK","WTYPE_BUTTON",(48,136,120,156)),
                 ("WIDC_CANCEL","WTYPE_BUTTON",(144,136,216,156))]}


class AppletPack:
    """Synthetic native catalog: resdata windows, captions and the start-menu art."""

    def __init__(self, root):
        self.root, self.derived_root = root, root / "derived"
        self.images, self.windows = {}, {}
        self.symbols = dict(ID_OF)
        for symbol in self.symbols:
            ident = self.symbols[symbol]
            w, h = SIZES[ident]
            self.windows[symbol] = {
                "symbol":symbol, "parentId":None, "id":100 + ident, "size":[w,h],
                "clientInsets":[4,22,8,10], "imageId":"plate-"+symbol, "tileRaw":0,
                "texture":"", "style":{"decodedFlags":["WBS_CAPTION","WBS_MOVE","WBS_SOUND"]},
                "title":{"textId":"cap-"+symbol},
                "controls":[{"symbol":s,"parentSymbol":symbol,"parentId":100+ident,"rect":list(r),
                             "typeSymbol":t,"creation":"native-widget" if t != "WTYPE_CUSTOM" else "custom-anchor",
                             "style":{"decodedFlags":["WBS_CHILD"]},
                             "flags":{"visible":0,"disabled":0,"group":0,"tabStop":0},
                             "title":{"textId":"cap-"+s} if s != "WIDC_EDIT" else {}}
                            for s, t, r in CONTROLS.get(ident, [])]}
            self.picture("plate-"+symbol, (w, h))
        self.picture("client:Theme/English/Entire Continents.tga", (1280, 960))
        self.picture("client:Theme/Default/WndTaskMenu.tga", (192, 496))
        self.picture("client:Theme/Default/ButtWndExit.tga", (60, 14))
        self.ui = {
            "primary":"layout",
            "layouts":{"layout":{"windows":self.windows,"stringTable":"text",
                                 "hud":{"referenceViewport":[1024,768]}}},
            "stringTables":{"text":{"values":{**{f"cap-{s}": s.title() for s in self.windows},
                                              **{f"cap-{c}":("0" if c == "WIDC_GOLD_NUM" else "Custom")
                                                 for controls in CONTROLS.values() for c, _, _ in controls}}}},
            "buttonStripStates":{"button4":["hover","normal","pressedOrChecked","disabled"]},
        }
        self.media = {"images":self.images,"uiCatalog":"catalogs/ui.json"}

    def picture(self, ident, size):
        ref = f"fixture-{len(self.images)}.png"
        Image.new("RGBA", size, (12, 34, 56, 200)).save(self.root / ref)
        self.images[ident] = {"asset":ref, "size":list(size)}

    def catalog(self, kind):
        return {"media":self.media}[kind]

    def json(self, ref):
        assert ref == "catalogs/ui.json"
        return self.ui

    def path(self, ref):
        return self.root / ref

    def key(self, ref):
        if not self.path(ref).is_file():
            raise ValueError(ref)
        return "flyff-local/" + ref

    @property
    def tables(self):
        return {("client","ResData.h"):{"data":{"symbols":self.symbols}}}


class GuideAppletTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.pack = AppletPack(Path(temp.name))

    def prepare(self, selection=None):
        return prepare_guide_applets(self.pack, selection or {})

    def test_windows_controls_menu_and_close_come_from_the_catalog(self):
        text, refs, textures = self.prepare()
        self.assertIn("FF_APPLET_WINDOW_COUNT = 22", text)
        for symbol, _ in APPLETS:
            self.assertIn(f'"{symbol}"', text)
        self.assertIn('{1003,5,{12,272,218,150},"WIDC_INVENTORY",', text)         # grid area, inset applied
        self.assertIn('{1003,1,{106,426,104,20},"WIDC_GOLD_NUM","0"', text)      # value anchor
        self.assertIn('{1014,6,{502,102,15,14},"WIDC_CLOSE"', text)               # native close
        self.assertIn('{1014,2,{124,132,362,14},"WIDC_EDIT"', text)              # chat body field
        self.assertIn('{1014,2,{6,126,84,16},"WIDC_HEAD"', text)                 # native channel prefix
        self.assertEqual(len(textures), len(set(textures)))
        self.assertEqual({"flyff-local/" + r for r in refs},
                         {k for k in textures if k.startswith("flyff-local/")})
        menu = [int(line.split(",")[1].rstrip("},")) for line in
                text.split("ff_applet_menu[] = {")[1].split("};")[0].splitlines() if line.startswith("{")]
        self.assertEqual(menu, MENU_IDS)
        self.assertIn("ff_applet_close_tex[] = {", text)
        self.assertIn("ff_applet_menu_size[2] = {192,496}", text)

    def test_selection_narrows_windows_and_missing_plate_is_not_substituted(self):
        text, _, _ = self.prepare({"applets":{"windows":["APP_INVENTORY"]}})
        self.assertIn("FF_APPLET_WINDOW_COUNT = 1", text)
        self.assertNotIn('"APP_CHARACTER3"', text)
        del self.pack.images["plate-APP_CHARACTER3"]
        with self.assertRaisesRegex(ValueError, "plate-APP_CHARACTER3"):
            self.prepare()

    def test_hud_owned_plates_open_at_start_and_unimplemented_rows_are_absent(self):
        text, _, _ = self.prepare()
        owned = [line for line in text.splitlines() if line.startswith(("{577,", "{1000,"))]
        self.assertTrue(all(line.split(",")[9].startswith("1") for line in owned))
        self.assertNotIn('{"Bank"', text)          # bank is NPC-opened, never a Start row

    @unittest.skipUnless(shutil.which("clang") and (ROOT / "hz/src/engine/ui/ui.h").is_file(),
                         "requires clang and the Kaigen SDK headers")
    def run_ui_probe(self, *args):
        from tools.flyff.tests.test_items import items_inc, shops_inc
        area = self.pack.root
        (area / "private").mkdir()
        (area / "private/applets.inc").write_text(self.prepare()[0])
        (area / "private/items.inc").write_text(items_inc())
        (area / "private/shops.inc").write_text(shops_inc())
        (area / "private/icons.inc").write_text("enum {FF_ITEM_ICON_COUNT=0}; static const FfItemIcon ff_item_icons[]={{0}};")
        for name in ("guide_applets.h", "play_items.h", "items.h"):
            shutil.copyfile(ROOT / "src/flyff" / name, area / name)
        build = ["clang", "-std=c11", "-O1", "-D_GNU_SOURCE=1", "-DLINUX=1", "-DVULKAN_BACKEND=1",
                "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", "-I", str(area)]
        for d in ["", "engine", "vendor", "generated", "generated/engine", "vendor/Vulkan-Headers/include"]:
            build += ["-isystem", str(ROOT / "hz/src" / d)]
        subprocess.run([*build, str(Path(__file__).with_name("guide_applets_probe.c")), "-lm",
                        "-o", str(area / "probe")], check=True)
        subprocess.run([area / "probe", *args], check=True)

    def test_open_toggle_notification_and_chat_typing(self):
        self.run_ui_probe()

    def test_shop_drag_funds_dialog_confirm_and_full_bag(self):
        self.run_ui_probe("shop")

    def test_bank_pin_prompts(self):
        self.run_ui_probe("bank")
