from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from PIL import Image

from tools.flyff.play_hud import _sprite_cells, prepare_play_hud


ROOT = Path(__file__).resolve().parents[3]


class HudPack:
    def __init__(self, root):
        self.root, self.derived_root = root, root / "derived"
        self.images = {}

        def picture(name, size):
            ref = f"fixture-{len(self.images)}.png"
            Image.new("RGBA", size, (10,20,30,128)).save(root / ref)
            self.images[name] = {"asset":ref, "size":list(size)}
            return name

        def control(name, rect, button=False):
            row = {"symbol":name,"rect":rect,"style":{"decodedFlags":[]},"creation":"custom-anchor"}
            if button:
                row["buttonDrawing"] = {"profile":"button4","imageId":picture(name,(20,5))}
            return row

        gauge = picture("fixture-strip",(9,6))
        gs = {k:{"control":k,"imageId":gauge,"tintArgb":0x8f231704} for k in ("hp","mp","fp","exp")}
        arrow = picture("fixture-arrow",(8,8))
        hud = {"status":{"window":"status","gauges":gs}, "navigator":{"window":"nav","arrowImageId":arrow},
               "taskbars":{"bar":{"item":"item","skillQueue":"queue"}},"referenceViewport":[1200,900],
               "windows":[{"window":"nav","at":[1080,0]},{"window":"bar","at":[0,850]},{"window":"status","at":[7,8]}]}

        def window(symbol, size, controls):
            for c in controls:
                c.update(parentId=7,parentSymbol=symbol)
            return {"symbol":symbol,"parentId":None,"id":7,"size":size,"clientInsets":[1,2,3,4],
                    "title":{"textId":"title"},"controls":controls}

        status = window("status",[150,100],[control(k,[21,1+i*12,111,9+i*12]) for i,k in enumerate(gs)])
        nav = window("nav",[120,130],[])
        bar = window("bar",[750,50],[control("item",[42,4,332,36]),control("queue",[409,6,549,38]),
                                    *[control(n,[x,4,x+5,9],True) for n,x in
                                      [("WIDC_BUTTON1",2),("WIDC_UP",346),("WIDC_DOWN",352)]]])
        self.ui = {"primary":"layout","layouts":{"layout":{"windows":{"status":status,"nav":nav,"bar":bar},
                      "hud":hud,"stringTable":"fixture"}},"stringTables":{"fixture":{"values":{"title":"Fixture"}}},
                   "buttonStripStates":{"button4":["hover","normal","pressedOrChecked","disabled"]}}
        self.selection = {"media":{"windows":hud["windows"][:]},"world_id":1,"tile":[6,4],"tile_radius":0}
        self.tables = {}
        for path,col,syms in [("propMotion.txt","szIconName",["MOT_BASE_AUTOATTACK"]),
                              ("propSkill.txt","szIcon",["SI_VAG_ONE_CLEANHIT","SI_ASS_KNU_BURSTCRACK",
                                                                "SI_VAG_ONE_BRANDISH","SI_VAG_ONE_OVERCUTTER",
                                                                "SI_MER_ONE_SPLMASH","SI_MER_ONE_KEENWHEEL",
                                                                "SI_MER_ONE_BLINDSIDE"])]:
            records = []
            for sym in syms:
                picture("client:Icon/"+sym+".DDS",(32,32))
                records.append({"key":{"symbol":sym},"values":['"'+sym+'.dds"']})
            self.tables["client",path] = {"data":{"columns":[col],"records":records}}
        picture("client:Icon/icon_ActionSkill.dds",(32,32))
        for name in ("ButtNavLeft","ButtNavZoomIn","ButtNavZoomOut"):
            picture("client:Theme/Default/"+name+".tga",(20,5))
        page = picture("marker-page",(10,10))
        layout = {"sampler":{"addressU":"repeat","addressV":"repeat","filter":"nearest"},
                  "pages":[{"imageId":page,"size":[10,10],"keyArgb":0,"asset":self.images[page]["asset"]}],
                  "frames":[{"page":0,"center":[0,0],"size":[5,5],"uv":[[0,0],[.5,0],[0,.5],[.5,.5]]}]*3}
        self.media = {"images":self.images,"atlases":{"client:Theme/Default/navigator.inc":{"locales":{"":layout}}},
                      "uiCatalog":"catalogs/ui.json"}
        picture("client:fixture/land06-04.dds",(24,24))
        self.worlds = {"registry":{"1":{"worldKey":"w"}},"worlds":[{"key":"w","descriptor":{"mpu":3},
                       "tiles":[{"tile":[6,4],"asset":"some.gltf","source":"client","path":"fixture/land06-04.lnd"}]}]}

    def path(self, ref):
        return self.root/ref

    def key(self, ref):
        if not self.path(ref).is_file():
            raise ValueError(ref)
        return "flyff-local/"+ref

    def catalog(self, k):
        return {"media":self.media,"worlds":self.worlds}[k]

    def json(self, ref):
        assert ref == "catalogs/ui.json"
        return self.ui


class PlayHudTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.pack = HudPack(Path(temp.name))

    def prepare(self):
        return prepare_play_hud(self.pack,self.pack.selection)

    def test_tinted_caps_preserve_rgb_alpha_and_strip_order(self):
        src = Image.new("RGBA",(3,1))
        src.putdata([(200,100,80,0),(150,100,60,200),(20,10,200,255)])
        caps = _sprite_cells(src,3,0x8040ff00)
        self.assertEqual([c.getpixel((0,0)) for c in caps],[(50,100,0,0),(38,100,0,100),(5,10,0,128)])

    def test_bindings_are_relative_to_selected_controls(self):
        text, refs, textures = self.prepare()
        self.assertIn("{29,11,90,8,UI_ATTACH_POINT_LEFT_TOP}",text)
        self.assertIn("{43,-44,290,32,UI_ATTACH_POINT_LEFT_BOTTOM}",text)
        self.assertIn("{-119,2,116,124,UI_ATTACH_POINT_RIGHT_TOP}",text)
        self.assertIn("FF_HUD_LAND_SPAN = 384",text)
        self.assertEqual(len(textures),len(set(textures)))
        self.assertEqual({"flyff-local/"+r for r in refs}, {k for k in textures if k.startswith("flyff-local/")})
        for key in textures:
            if key.startswith("flyff-derived/"):
                self.assertTrue((self.pack.derived_root/key.removeprefix("flyff-derived/")).is_file())
        self.pack.selection["media"]["windows"][0] = {"window":"nav","at":[92,63]}
        self.assertIn("{93,65,116,124,UI_ATTACH_POINT_LEFT_TOP}",self.prepare()[0])

    def test_unavailable_native_tile_or_window_cannot_be_substituted(self):
        del self.pack.images["client:fixture/land06-04.dds"]
        with self.assertRaisesRegex(ValueError,"land06-04.dds"):
            self.prepare()
        self.pack.selection["media"]["windows"].pop()
        with self.assertRaisesRegex(ValueError,"needs selected"):
            self.prepare()

    def run_probe(self, *mode):
        area = self.pack.root
        (area/"private").mkdir()
        (area/"private/play_hud.inc").write_text(self.prepare()[0])
        shutil.copyfile(ROOT/"src/flyff/play_hud.h",area/"play_hud.h")
        args = ["clang","-std=c11","-O2","-D_GNU_SOURCE=1","-DLINUX=1","-DVULKAN_BACKEND=1",
                "-ffunction-sections","-fdata-sections","-Wl,--gc-sections","-I",str(area)]
        for d in ["","engine","vendor","generated","generated/engine","vendor/Vulkan-Headers/include"]:
            args += ["-isystem",str(ROOT/"hz/src"/d)]
        subprocess.run([*args,str(Path(__file__).with_name("play_hud_probe.c")),"-lm","-o",str(area/"probe")],check=True)
        subprocess.run([area/"probe",*mode],check=True)

    @unittest.skipUnless(shutil.which("clang") and (ROOT/"hz/src/engine/ui/ui.h").exists(),"needs Kaigen SDK headers and clang")
    def test_slot_dispatch_and_rejected_queue_do_not_consume_slots(self):
        self.run_probe()

    @unittest.skipUnless(shutil.which("clang") and (ROOT/"hz/src/engine/ui/ui.h").exists(),"needs Kaigen SDK headers and clang")
    def test_revival_window_follows_server_hp_and_its_lodestar_button_asks(self):
        # finding 6: APP_REVIVAL opens while the replicated HP is 0, a press and release on WIDC_REVIVAL_TO_LODESTAR asks
        # for the revival each time, a press dragged off asks nothing, clicking never closes it, and it is gone only once
        # the server's HP is above 0 (resdata.inc:10964-10974; WndField.cpp:12205-12208, 12268-12270; DPClient.cpp:3271-3273)
        self.run_probe("revival")

    @unittest.skipUnless(shutil.which("clang") and (ROOT/"hz/src/engine/ui/ui.h").exists(),"needs Kaigen SDK headers and clang")
    def test_taskbar_job_skill_runs_melee_or_asks_a_cast(self):
        self.run_probe("job_shortcut")
