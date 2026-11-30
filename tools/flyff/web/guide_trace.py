"""Report a walkthrough trace: guide console lines with the input before each one.

Reads the trace.jsonl a session of mouse_walkthrough.py wrote and prints, in
order, every guide or tutorial console line with the wall clock of the input
that preceded it, then each frame's change against the spawn frame and the
first frame large enough to be a new panel. Frames and the game's own console
output only; nothing reads game state.
"""

import argparse
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from mouse_walkthrough import cell_change  # noqa: E402

GUIDE = re.compile(r"\b(guide|tutorial|chapter|quest)\b", re.IGNORECASE)


def load(path):
    return [json.loads(line) for line in path.read_text().splitlines() if line.strip()]


def main(trace_path, panel_fraction):
    events = load(trace_path)
    folder = trace_path.parent
    last_input, guide, frames = None, [], []
    for n, event in enumerate(events):
        stamp, kind, value = event.get("clock", f"event {n}"), event["event"], event["value"]
        if kind == "command" and not value.startswith("note"):
            last_input = (stamp, value)
        elif kind == "console" and GUIDE.search(value):
            guide.append((stamp, value.splitlines()[0].strip(), last_input))
        elif kind == "frame":
            screen = event.get("screen")
            if screen is None and (folder / "00-start.png").exists() and value != "00-start.png":
                screen = cell_change(str(folder / "00-start.png"), str(folder / value))
            if screen:
                frames.append((stamp, value, screen, event.get("scene")))

    print("## Guide console lines, in order")
    if not guide:
        print("none in this session")
    for stamp, text, previous in guide:
        after = f"after `{previous[1]}` at {previous[0]}" if previous else "before any input"
        print(f"- {stamp}  {text}\n    {after}")

    still = next((f for f in frames if (f[3] or {}).get("fraction", 1) < 0.02
                  and 0.02 <= f[2]["fraction"] < 0.6), None)
    print("\n## Screen change against the spawn frame")
    for stamp, name, screen, scene in frames:
        calm = "" if scene is None else f" motion={scene['fraction']}"
        mark = "  <- first change while the camera is still" if still and name == still[1] else ""
        print(f"- {stamp} {name} cells={screen['cells']} fraction={screen['fraction']}"
              f" box={screen['box']}{calm}{mark}")
    print("\nFirst new pane while the view was still:",
          "none" if still is None else f"{still[0]} at {still[1]} box={still[2]['box']}")
    big = next((f for f in frames if f[2]["fraction"] >= panel_fraction), None)
    print("First large screen change:", "none" if big is None else f"{big[0]} at {big[1]}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--panel-fraction", type=float, default=0.12)
    options = parser.parse_args()
    main(options.trace, options.panel_fraction)
