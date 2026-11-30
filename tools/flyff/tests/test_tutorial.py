from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.flyff.tutorial_data import prepare_tutorial


ROOT = Path(__file__).resolve().parents[3]

# Authored fixture in the generated private/tutorial.inc ABI. Every string is a
# placeholder: the real headers carry the sealed US-v15 tables.
STEPS = [
    (1, 0, 0, 0, "", "GUIDE_EVENT_INTRO", "authored welcome"),
    (2, 1, 0, 0, "", "GUIDE_EVENT_INTRO", "authored next page"),
    (3, 1, 1, 0, "", "GUIDE_EVENT_MOUSE_CAMERAMOVE", "authored camera"),
    (4, 1, 3, 32, "", "GUIDE_EVENT_KEY_JUMP", "authored jump"),
    (5, 2, 4, 0, "/s", "GUIDE_EVENT_SHOUT_CHAT", "authored shout"),
    (6, 2, 5, 0, "", "GUIDE_EVENT_MOUSE_MOVE", "authored land"),
    (7, 2, 6, 0, "", "GUIDE_EVENT_KEY_MOVE", "authored keys"),
    (8, 3, 7, 577, "", "GUIDE_EVENT_STATUS_WIN", "authored status"),
    (9, 4, 0, 0, "", "GUIDE_EVENT_END", "authored last"),
]
ARTICLES = [("authored one", "body one"), ("authored two", "body two"), ("authored three", "body three")]


def _c(value):
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


def fixture():
    rows = ",\n".join("{%d,%d,%d,%d,%s,%s,%s}" % (s + (_c(i), _c(e), _c(t)) if len(s) == 4 else s)
                      for s in STEPS)
    rows = ",\n".join("{%d,%d,%d,%d,%s,%s,%s}" % (*s[:4], _c(s[4]), _c(s[5]), _c(s[6])) for s in STEPS)
    articles = ",\n".join("{%s,%s}" % (_c(a), _c(b)) for a, b in ARTICLES)
    return f"""
typedef struct {{ int sequence, level, condition, input; const char *input_string, *event, *text; }} FfGuideStep;
static const FfGuideStep ff_guide_steps[] = {{
{rows}
}};
static const int ff_guide_start = 2;
typedef struct {{ const char *title, *text; }} FfGuideArticle;
static const FfGuideArticle ff_guide_articles[] = {{
{articles}
}};
typedef struct {{ int x, y, w, h; }} FfGuideRect;
static const FfGuideRect ff_guide_model = {{0,0,96,112}};
static const FfGuideRect ff_guide_frame = {{0,0,320,320}};
static const FfGuideRect ff_guide_body = {{22,14,272,226}};
static const FfGuideRect ff_guide_next = {{164,246,72,20}};
static const FfGuideRect ff_guide_hide = {{24,252,14,12}};
static const int ff_guide_backdrop = 0;
static const int ff_guide_next_tex[3] = {{1,2,3}};
static const int ff_guide_hide_tex[3] = {{4,5,6}};
#define FF_GUIDE_MENU 1
static const char *const ff_guide_menu[3] = {{"Hide","Show","Tutorial"}};
#define FF_GUIDE_BOOK 1
static const char ff_guide_book_title[] = "Tutorial";
static const FfGuideRect ff_guide_book = {{0,0,496,352}};
static const FfGuideRect ff_guide_list = {{8,8,242,308}};
static const FfGuideRect ff_guide_topic = {{256,8,468,32}};
static const FfGuideRect ff_guide_content = {{256,46,472,308}};
static const FfGuideRect ff_guide_book_close = {{473,4,16,20}};
static const int ff_guide_book_bg = 7;
static const int ff_guide_book_close_tex[3] = {{8,9,10}};
"""


PANG = """
#define FF_PANG_FAMILIES 1
typedef struct { int first, count; float fps; } FfPangClip;
static const FfPangClip ff_pang_clips[FF_PANG_FAMILIES][3] = {{{0,3,10.0f},{3,2,8.0f},{5,2,10.0f}}};
static const int ff_pang_frames[] = {0,1,2,3,4,5,6};
static const int ff_pang_width = 96;
static const int ff_pang_height = 112;
"""


@unittest.skipUnless(shutil.which("cc") and (ROOT / "hz/src/engine/ui/ui.h").is_file(),
                     "requires a host C compiler and Kaigen UI headers")
class TutorialTests(unittest.TestCase):
    def build(self, pang=True):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        (root / "private").mkdir()
        (root / "private/tutorial.inc").write_text(fixture())
        if pang:
            (root / "private/pang.inc").write_text(PANG)
        shutil.copyfile(ROOT / "src/flyff/tutorial.h", root / "tutorial.h")
        args = ["cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                "-Wno-unused-function", "-Wno-missing-braces", "-DLINUX=1", "-DVULKAN_BACKEND=1",
                "-I", str(root)]
        for d in ["", "engine", "vendor", "generated", "generated/engine", "vendor/Vulkan-Headers/include"]:
            args += ["-isystem", str(ROOT / "hz/src" / d)]
        subprocess.run([*args, str(Path(__file__).with_name("tutorial_probe.c")), "-lm", "-o",
                        str(root / "probe")], check=True)
        subprocess.run([root / "probe"], check=True)

    def test_guide_script_and_panel(self):
        self.build()

    def test_guide_without_mascot_art_still_runs(self):
        self.build(pang=False)

    def test_compiler_include_matches_runtime_abi(self):
        from tools.flyff.tests.test_tutorial_data import TutorialPack
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        pack = TutorialPack(Path(temp.name))
        text, _ = prepare_tutorial(pack, [])
        root = pack.root
        (root / "private").mkdir(exist_ok=True)
        (root / "private/tutorial.inc").write_text(text)
        (root / "private/pang.inc").write_text(PANG)
        shutil.copyfile(ROOT / "src/flyff/tutorial.h", root / "tutorial.h")
        args = ["cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                "-Wno-unused-function", "-Wno-missing-braces", "-DLINUX=1", "-DVULKAN_BACKEND=1",
                "-I", str(root)]
        for d in ["", "engine", "vendor", "generated", "generated/engine", "vendor/Vulkan-Headers/include"]:
            args += ["-isystem", str(ROOT / "hz/src" / d)]
        subprocess.run([*args, str(Path(__file__).with_name("tutorial_abi_probe.c")), "-lm",
                        "-o", str(root / "abi")], check=True)
        subprocess.run([root / "abi"], check=True)


if __name__ == "__main__":
    unittest.main()
