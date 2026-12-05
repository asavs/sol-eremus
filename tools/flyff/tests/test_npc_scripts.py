import json
import unittest
from pathlib import Path

from tools.flyff import npc_scripts

SCRIPT = """
int g_nKeys[] = {
	0,
	1,
	2,
	9,
	10,
};
void CNpcScript::mafl_test_1()
{
	LaunchQuest();
}
void CNpcScript::mafl_test_2()
{
	AddKey( 9 );
	// AddKey( 37 );
	AddKey( 10, 9, 3 );
}
void CNpcScript::mafl_test_9()
{
	Say( 591 );
	SetScriptTimer( 15 );
}
void CNpcScript::mafl_test_10()
{
	Speak( NpcId(), 65 );
	Exit();
}
void CNpcScript::mafl_test_37()
{
	if( GetPlayerLvl() >= 40 )
		InitStat();
}
void CNpcScript::mafl_test_4()
{
	InitStat();
}
void CNpcScript::mafl_test_5()
{
}
void CNpcScript::mafl_unregistered_1()
{
	Say( 1 );
}
void CNpcScript::masa_other_1()
{
	Say( 1 );
}
"""

HELPER = """
FUNCTION g_functions[] = {
	{"mafl_test_1", &CNpcScript::mafl_test_1},
	{"mafl_test_2", &CNpcScript::mafl_test_2},
	{"mafl_test_9", &CNpcScript::mafl_test_9},
	{"mafl_test_10", &CNpcScript::mafl_test_10},
	{"mafl_test_37", &CNpcScript::mafl_test_37},
	{"mafl_test_4", &CNpcScript::mafl_test_4},
	{"mafl_test_5", &CNpcScript::mafl_test_5},
	{"masa_other_1", &CNpcScript::masa_other_1},
};
"""


class NpcScriptTranslationTests(unittest.TestCase):
    def setUp(self):
        self.doc = npc_scripts.translate(SCRIPT, HELPER, ("mafl_",))
        self.fns = self.doc["scripts"]["mafl_test"]

    def test_keys_and_registered_prefixed_scripts_only(self):
        self.assertEqual(self.doc["keys"], [0, 1, 2, 9, 10])
        self.assertEqual(set(self.doc["scripts"]), {"mafl_test"})

    def test_straight_line_bodies_become_ops(self):
        self.assertEqual(self.fns["1"], {"ops": [["launchquest"]]})
        self.assertEqual(self.fns["2"], {"ops": [["addkey", 9, -1], ["addkey", 10, 9]]})
        self.assertEqual(self.fns["9"], {"ops": [["say", 591]]})
        self.assertEqual(self.fns["10"], {"ops": [["speak", 65], ["exit"]]})
        self.assertEqual(self.fns["5"], {"ops": []})

    def test_server_state_is_recorded_not_run(self):
        self.assertEqual(self.fns["37"], {"needs": ["GetPlayerLvl", "InitStat"]})
        self.assertEqual(self.fns["4"], {"needs": ["InitStat"]})

    def test_job_instructor_body_becomes_a_job_change(self):
        script = """int g_nKeys[] = { 0, 1, 8 };
void CNpcScript::mafl_hyuit_8()
{
\tif( GetQuestState(QUEST_VOCMER_TRN3) == QS_END && GetPlayerJob() == 0 && GetPlayerLvl() == 15 )
\t{
\t\tChangeJob(1);
\t\tInitStat();
\t}

\telse
\t{
\t\tExit();
\t}
}
void CNpcScript::mafl_hyuit_9()
{
\tif( GetPlayerLvl() == 15 ) { ChangeJob(1); }
}
"""
        helper = """{"mafl_hyuit_8", &CNpcScript::mafl_hyuit_8},
{"mafl_hyuit_9", &CNpcScript::mafl_hyuit_9},"""
        doc = npc_scripts.translate(script, helper, ("mafl_",))
        self.assertEqual(doc["job_changes"], [{"script": "mafl_hyuit", "key": 8, "quest": "QUEST_VOCMER_TRN3", "job": 0,
                                               "level": 15, "to": 1}])
        self.assertEqual(doc["scripts"]["mafl_hyuit"]["8"]["needs"],
                         ["ChangeJob", "Exit", "GetPlayerJob", "GetPlayerLvl", "GetQuestState", "InitStat"])

    def test_committed_table_has_every_first_job_change(self):
        doc = json.loads(Path(npc_scripts.__file__).with_name("npc_scripts.json").read_text(encoding="utf-8"))
        changes = {c["script"]: (c["quest"], c["job"], c["level"], c["to"]) for c in doc["job_changes"]}
        # NpcScript.cpp L7218-7231, L8125-8137, L11784-11796, L4733-4746
        self.assertEqual(changes, {"mafl_hyuit": ("QUEST_VOCMER_TRN3", 0, 15, 1),
                                   "mafl_kidmen": ("QUEST_VOCASS_TRN3", 0, 15, 3),
                                   "masa_lopaze": ("QUEST_VOCMAG_TRN3", 0, 15, 4),
                                   "mada_tailer": ("QUEST_VOCACR_TRN3", 0, 15, 2)})
        self.assertTrue(all(c["key"] == 8 for c in doc["job_changes"]))

    def test_committed_table_is_well_formed(self):
        doc = json.loads(Path(npc_scripts.__file__).with_name("npc_scripts.json").read_text(encoding="utf-8"))
        self.assertEqual(doc["source"], npc_scripts.SOURCE)
        self.assertTrue(doc["keys"] and doc["scripts"])
        for fns in doc["scripts"].values():
            for entry in fns.values():
                self.assertEqual(len(entry), 1)
                for op in entry.get("ops", []):
                    self.assertIn(op[0], ("say", "addkey", "speak", "exit", "launchquest", "removeallkey", "removekey"))


if __name__ == "__main__":
    unittest.main()
