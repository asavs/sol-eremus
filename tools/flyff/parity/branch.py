"""Score a named branch on a named scenario subset: build the branch's own Kaigen web build and play it.

The branch is checked out in its own git worktree, so its src/flyff and tools/flyff produce the build,
while this checkout's runner and scorer play and score it. Every private input stays private: the
worktree's .flyff-build/ and the run directory are mode 0700 and gitignored or outside the repository,
and the server listens on 127.0.0.1 only.

  python3 tools/flyff/parity/branch.py BRANCH WORKDIR SCENARIOS_JSON REFERENCE_DIR \
      [--phase town ...] [--only ID ...] [--from ID] [--route ROUTE_BIN] [--serve-python PY]

Private inputs come from the environment: FLYFF_PACK, FLYFF_SELECTION, FLYFF_GAMEPLAY and
FLYFF_VERIFIER for prepare (see tools/flyff/README.md). A machine without the verifier can take a
stage prepared elsewhere from the same commit: --prepare-only writes WORKDIR/<branch>-<sha>.stage.tar,
and --stage TAR cooks and plays that stage, refusing one prepared from another commit.
"""

import argparse
import json
import os
import socket
import subprocess
import sys
import tarfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def run(cmd, cwd, log):
    print("$", " ".join(map(str, cmd)), flush=True)
    with log.open("a") as out:
        subprocess.run(list(map(str, cmd)), cwd=cwd, check=True, stdout=out, stderr=subprocess.STDOUT)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("branch")
    ap.add_argument("workdir", type=Path)
    ap.add_argument("scenarios", type=Path)
    ap.add_argument("reference", type=Path)
    ap.add_argument("--phase", action="append", default=[])
    ap.add_argument("--only", action="append", default=[])
    ap.add_argument("--from", dest="start")
    ap.add_argument("--route")
    ap.add_argument("--serve-python", default=sys.executable, help="Python 3.11+ for serve.py (needs sqlite blobopen)")
    ap.add_argument("--prepare-only", action="store_true")
    ap.add_argument("--stage", type=Path, help="stage tar from --prepare-only on another machine")
    args = ap.parse_args()
    if not (args.phase or args.only or args.prepare_only):
        ap.error("name the subset with --phase and/or --only")

    os.umask(0o077)
    work = args.workdir.resolve()
    work.mkdir(mode=0o700, parents=True, exist_ok=True)
    subprocess.run(["git", "fetch", "-q", "origin", args.branch], cwd=ROOT, check=True)
    sha = subprocess.run(["git", "rev-parse", "--short=10", "FETCH_HEAD"], cwd=ROOT, check=True,
                         capture_output=True, text=True).stdout.strip()
    name = f"{args.branch.replace('/', '-')}-{sha}"
    tree, log = work / name, work / f"{name}.log"
    if not tree.exists():
        subprocess.run(["git", "worktree", "add", "-q", "--detach", str(tree), sha], cwd=ROOT, check=True)
    stage = tree / ".flyff-build" / "project"

    if args.stage:
        with tarfile.open(args.stage) as tar:
            stamp = json.loads(tar.extractfile("project/branch-stamp.json").read())
            if stamp["sha"] != sha:
                sys.exit(f"stage was prepared from {stamp['sha']}, branch {args.branch} is at {sha}")
            (tree / ".flyff-build").mkdir(mode=0o700, exist_ok=True)
            tar.extractall(tree / ".flyff-build", filter="data") if sys.version_info >= (3, 12) else tar.extractall(tree / ".flyff-build")
    elif not (stage / "branch-stamp.json").exists():
        env = {k: os.environ.get(k) for k in ("FLYFF_PACK", "FLYFF_SELECTION", "FLYFF_GAMEPLAY", "FLYFF_VERIFIER")}
        if None in env.values():
            sys.exit("set FLYFF_PACK, FLYFF_SELECTION, FLYFF_GAMEPLAY and FLYFF_VERIFIER, or pass --stage")
        run([sys.executable, "-m", "tools.flyff.prepare", "prepare", env["FLYFF_PACK"], "--selection", env["FLYFF_SELECTION"],
             "--gameplay", env["FLYFF_GAMEPLAY"], "--verifier", env["FLYFF_VERIFIER"], "--allow-partial"], tree, log)
        (stage / "branch-stamp.json").write_text(json.dumps({"branch": args.branch, "sha": sha}) + "\n")
    if args.prepare_only:
        out = work / f"{name}.stage.tar"
        with tarfile.open(out, "w") as tar:
            tar.add(stage, arcname="project", filter=lambda i: None if i.name.startswith("project/hz") and i.issym() else i)
        print(f"stage {out}")
        return

    bundle = work / f"{name}.sqlite"
    if not bundle.exists():
        hz = Path.home() / ("Library/Application Support" if sys.platform == "darwin" else ".local/share") / "hz/engines/0.7.1.002"
        if not (stage / "hz").exists() and hz.exists():
            (stage / "hz").symlink_to(hz)
        run(["kaigen", "restore"], stage, log)
        run([sys.executable, ROOT / "tools/flyff/web/build.py", stage], tree, log)
        os.replace(stage / "web-preview.sqlite", bundle)

    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    server = subprocess.Popen([args.serve_python, tree / "tools/flyff/web/serve.py", bundle, "--port", str(port)],
                              cwd=tree, stdout=log.open("a"), stderr=subprocess.STDOUT)
    try:
        time.sleep(3)
        traces = work / f"{name}.traces"
        cmd = [sys.executable, HERE / "runner.py", f"http://127.0.0.1:{port}/", args.scenarios, traces,
               "--build", f"{args.branch}@{sha}", "--run-id", name]
        cmd += [x for p in args.phase for x in ("--phase", p)] + [x for i in args.only for x in ("--only", i)]
        cmd += (["--from", args.start] if args.start else []) + (["--route", args.route] if args.route else [])
        subprocess.run(list(map(str, cmd)), check=False)
    finally:
        server.terminate()
    subprocess.run([sys.executable, HERE / "score.py", args.scenarios, args.reference, traces, "--traced-only",
                    "--build", f"{args.branch}@{sha}", "--out", work / f"{name}.score.md"], check=True)


if __name__ == "__main__":
    main()
