"""Run runner.py under a watch that keeps a progress file and stops a run that has stopped making progress.

  python3 tools/flyff/parity/watch.py PROGRESS_MD LOG -- RUNNER_ARGS...

The runner's output goes to LOG. After every scenario PROGRESS_MD is rewritten with ids, times and end
reasons only: completed, deadline (a walk ran out its 900 s), blocked (a walk gave up because the player
could not move) or harness_error. The watch stops the runner when no scenario finishes for 30 minutes, or
when two scenarios in a row end on a deadline, and says so in the file.
"""

import os
import queue
import re
import signal
import subprocess
import sys
import threading
import time
from datetime import datetime, timezone
from pathlib import Path

HERE = Path(__file__).resolve().parent
STALL_S = 30 * 60
LINE = re.compile(r"^(\S+) (?:played in (\d+) s(?:, ended (\w+))?|harness error)")
RULE = "stop when no scenario finishes for 30 min, or when two scenarios in a row end on a deadline"


def stamp(t=None):
    return datetime.fromtimestamp(t or time.time(), timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def main():
    progress, log, rest = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3:]
    if rest[:1] != ["--"]:
        sys.exit(__doc__)
    args = rest[1:]
    sys.path.insert(0, str(HERE))
    import json
    from runner import selected
    opts = {"phase": [], "only": [], "from": None}
    for flag, value in zip(args, args[1:]):
        if flag in ("--phase", "--only"):
            opts[flag[2:]].append(value)
        elif flag == "--from":
            opts["from"] = value
    order = [s["id"] for s in selected(json.loads(Path(args[1]).read_text())["scenarios"],
                                         set(opts["phase"]), set(opts["only"]), opts["from"])]
    done, status, started, last_t = [], "running", time.time(), time.time()

    def write(note=None):
        now_running = order[len(done)] if status == "running" and len(done) < len(order) else None
        lines = ["# Kaigen parity run progress", "", f"- updated: {stamp()}", f"- status: {status}",
                 f"- done: {len(done)}/{len(order)}"]
        if now_running:
            lines.append(f"- running: {now_running}, started {stamp(last_t)}")
        lines += [f"- stall rule: {RULE}", ""] + ([f"- {note}", ""] if note else [])
        lines += ["| scenario | seconds | ended | finished |", "|---|---|---|---|"]
        lines += [f"| {sid} | {secs} | {ended} | {at} |" for sid, secs, ended, at in reversed(done)]
        tmp = progress.with_suffix(".tmp")
        tmp.write_text("\n".join(lines) + "\n")
        os.replace(tmp, progress)

    with log.open("a") as out:
        proc = subprocess.Popen([sys.executable, "-u", str(HERE / "runner.py")] + args, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, start_new_session=True)
        lines = queue.Queue()
        threading.Thread(target=lambda: [lines.put(line) for line in proc.stdout], daemon=True).start()
        write()
        note = None
        while True:
            while not lines.empty():
                line = lines.get()
                out.write(line)
                out.flush()
                m = LINE.match(line)
                if m:
                    done.append((m[1], m[2] or "-", m[3] or ("completed" if m[2] else "harness_error"), stamp()))
                    last_t = time.time()
                    write()
            if proc.poll() is not None:
                break
            deadlines = [d[2] for d in done[-2:]]
            if time.time() - last_t > STALL_S:
                note = f"stopped: no scenario finished since {stamp(last_t)}"
            elif len(deadlines) == 2 and deadlines == ["deadline", "deadline"]:
                note = f"stopped: {done[-2][0]} and {done[-1][0]} both ended on a deadline"
            if note:
                os.killpg(proc.pid, signal.SIGTERM)
                proc.wait(60)
                status = "stalled"
                write(note)
                print(note, flush=True)
                sys.exit(3)
            time.sleep(5)
        time.sleep(1)
        while not lines.empty():
            line = lines.get()
            out.write(line)
            m = LINE.match(line)
            if m:
                done.append((m[1], m[2] or "-", m[3] or ("completed" if m[2] else "harness_error"), stamp()))
    status = "finished" if proc.returncode == 0 and len(done) == len(order) else f"exited {proc.returncode}"
    write()
    sys.exit(proc.returncode)


if __name__ == "__main__":
    main()
