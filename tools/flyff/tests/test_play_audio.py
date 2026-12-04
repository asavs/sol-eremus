import copy
from pathlib import Path
import tempfile
import unittest
import wave

from tools.flyff.media_runtime import prepare_media
from tools.flyff.tests.smoke_pack import glb


class AudioPack:
    def __init__(self, root):
        self.root = root
        self.derived_root = root / "derived"
        attrs = [{"seconds":0, "soundId":71, "flags":2}, {"seconds":0.6,"soundId":72,"flags":3},
                 {"seconds":0.5, "soundId":73,"flags":1}]
        meta = {"clips":[{"durationSeconds":1,"attributes":attrs}]}
        (root / "action.glb").write_bytes(glb({"asset":{"version":"2.0"},"extras":{"flyffRig":meta},
                                               "buffers":[{"byteLength":4}]}, b"TEST"))
        for key in ("town.wav", "field.wav", "short.wav"):
            with wave.open(str(root / key),"wb") as out:
                out.setparams((2,2,22050,0,"NONE",""))
                out.writeframes(bytes(4*5121))
        self.regions = [{"kind":"region","rect":[1,2,5,6],"music":86,"direct_music":0},
                        {"kind":"respawn","index":22},
                        {"kind":"region","rect":[3,4,7,8],"music":42,"direct_music":1}]
        self.catalogs = {
            "worlds":{"registry":{"1":{"worldKey":"opaque"}},"worlds":[
                {"key":"opaque","sidecars":{".rgn":{"asset":"zones.json"}}}]},
            "models":{"bindings":{
                "5:7":{"type":5,"index":7,"motions":{"MTI_ATK1":{"asset":"action.glb"}}},
                "5:9":{"type":5,"index":9,"motions":{"MTI_DIE1":{"asset":"action.glb"}}}}},
            "media":{"schema":"sol-eremus.flyff-local/media/v1","defaultTables":{"music":"T","sfx":"S"},
                     "cues":{"T":{"kind":"music","byId":{}},"S":{"kind":"sfx","byId":{}}},"audio":{}},
        }
        med = self.catalogs["media"]
        for table, num, symbol, path in [
                ("T",42,"BGM_TO_FLARIS","town.wav"),("T",86,"BGM_FI_FLARIS","field.wav"),
                ("T",15,"BGM_IN_LEVELUP","short.wav"),
                *(("S",i,f"SND_{i}","short.wav") for i in (71,72,42,44,45))]:
            sid = f"client:{table}/{num}"
            med["audio"][sid] = {"asset":path}
            med["cues"][table]["byId"][str(num)] = {
                "id":num,"symbols":[symbol],"sourceId":sid,"asset":path,"status":"bound"}
        self.tables = {
            ("client","propItem.txt"):{"data":{"columns":["dwSndAttack1"],"records":[
                {"key":{"id":i,"symbol":s},"values":[c],
                 "references":{"dwSndAttack1":{"domain":"sound","id":c}}}
                for i,s,c in [(19,"A",42),(20,"B",44),(21,"C",45)]]}},
            ("client","propMover.txt"):{"data":{"columns":["dwAtk1","dwVirtItem1"],"records":[
                {"key":{"id":9,"symbol":"M"},"values":[21,19],
                 "references":{"dwAtk1":{"domain":"item","id":21},"dwVirtItem1":{"domain":"item","id":19}}}]}}}

    def catalog(self, kind):
        return copy.deepcopy(self.catalogs[kind])

    def json(self, path):
        assert path == "zones.json"
        return self.regions

    def path(self, path):
        target = self.root / path
        assert target.is_file()
        return target

    def key(self, path):
        self.path(path)
        return "flyff-local/" + path


class PlayAudioTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.pack = AudioPack(Path(scratch.name))
        self.selection = {"world_id":1,"gameplay":{"sword":"A","knuckle":"B","movers":["M"]},
                          "player":"5:7","motions":["MTI_ATK1"],"model_motions":{"5:9":["MTI_DIE1"]}}

    def test_exact_region_order_motion_times_weapons_and_stream_metadata(self):
        text, refs = prepare_media(self.pack, self.selection)
        self.assertEqual(refs, {"short.wav","town.wav","field.wav"})
        self.assertLess(text.index("{1,2,5,6,86u,false}"),text.index("{3,4,7,8,42u,true}"))
        self.assertIn("FF_LEVEL_MUSIC 15u", text)
        self.assertIn('{42u,"cooked/flyff-local/town.qoa",4200ull}', text)
        self.assertIn('{86u,"cooked/flyff-local/field.qoa",4200ull}', text)
        self.assertIn('{9u,"MTI_DIE1",6.000000000e-01f,72u}', text)
        self.assertIn('{7u,"MTI_ATK1",0.000000000e+00f,71u}', text)
        self.assertNotIn('73u', text)
        for ref in ('{9u,21u}', '{19u,42u}', '{20u,44u}', '{21u,45u}'):
            self.assertIn(ref,text)
        self.assertIn('{42u,true,"flyff-local/town.wav"}',text)
        self.assertIn('{42u,false,"flyff-local/short.wav"}',text)

    def test_missing_field_trigger_refuses_invented_default(self):
        self.pack.regions.pop(0)
        with self.assertRaisesRegex(ValueError,"both Flaris"):
            prepare_media(self.pack,self.selection)

    def test_unbound_marker_rejects_wrong_sound(self):
        self.pack.catalogs["media"]["cues"]["S"]["byId"]["71"]["status"] = "unmapped"
        with self.assertRaisesRegex(ValueError,"unresolved sfx cue 71"):
            prepare_media(self.pack,self.selection)

    def test_combat_cue_without_a_file_plays_nothing(self):
        self.pack.catalogs["media"]["cues"]["S"]["byId"]["72"].update(status="unmapped",asset=None,sourceId=None)
        text, refs = prepare_media(self.pack,self.selection)
        self.assertIn('{72u,false,NULL},',text)
        self.assertIn('{9u,"MTI_DIE1",6.000000000e-01f,72u}',text)

    def test_combat_cue_unmapped_with_a_source_still_fails(self):
        self.pack.catalogs["media"]["cues"]["S"]["byId"]["72"].update(status="unmapped",asset=None)
        with self.assertRaisesRegex(ValueError,"unresolved sfx cue 72"):
            prepare_media(self.pack,self.selection)

    def test_hud_extra_texture_prefix_preserves_order_deduplicates_and_never_draws(self):
        self.pack.derived_root.mkdir()
        (self.pack.derived_root / "first.png").touch()
        (self.pack.root / "next.png").touch()
        keys = ["flyff-derived/first.png","flyff-local/next.png","flyff-derived/first.png"]
        text, refs = prepare_media(self.pack,{},keys)
        self.assertIn('FF_TEXTURES_COUNT = 2',text)
        self.assertIn('FF_PLACEMENTS_COUNT = 0',text)
        self.assertLess(text.index(keys[0]),text.index(keys[1]))
        self.assertEqual(refs,{"next.png"})
