from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/lib/hzmath.h").is_file(),
                     "requires a host C compiler and Kaigen math headers")
class QuestRuleTests(unittest.TestCase):
    def test_begin_end_rewards_and_kills(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "private").mkdir()
            shutil.copyfile(HERE / "quests_fixture.inc", root / "private/quests.inc")
            shutil.copyfile(ROOT / "src/flyff/quests.h", root / "quests.h")
            subprocess.run(["cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                            "-Wno-unused-function", "-Wno-missing-field-initializers",
                            "-isystem", str(ROOT / "hz/src"), "-I", str(root),
                            str(HERE / "quests_probe.c"), "-lm", "-o", str(root / "probe")], check=True)
            subprocess.run([root / "probe"], check=True)


if __name__ == "__main__":
    unittest.main()
