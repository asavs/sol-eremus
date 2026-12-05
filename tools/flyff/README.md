# Run the local FlyFF preview

The runtime consumes a selection from a converted `sol-eremus.flyff-local/v1` pack. It does not read original client files or fall back to the village, procedural assets or the test fixture. A successful boot verifies the selected content path, not the completeness of the original game.

## Verify and prepare

Start in the repository root on Linux or macOS with Python 3.11+, a stable private pack, and its matching private selection JSON. The pack directory must contain `manifest.json` and the four catalogs. Keep the verifier **outside** the pack and staging tree: it is executable Python from your trusted US v15 converter distribution. Install that converter's pinned Pillow requirements in the Python environment you will use here, and run `npm ci --ignore-scripts --no-audit` in its converter directory once to install its pinned local Khronos validator. A selected non-PCM16 WAV also needs `ffmpeg` on PATH. Verification and fixture generation do not fetch assets.

```sh
PACK=/private/path/to/assets/flyff-local
SELECTION=/private/path/to/flyff-selection.local.json
VERIFIER=/trusted/converter/whole_contract.py

python3 -m tools.flyff.prepare probe "$PACK" --verifier "$VERIFIER"
python3 -m tools.flyff.prepare prepare "$PACK" --verifier "$VERIFIER" --selection "$SELECTION"
```

Inspect the reported coverage before cooking. An `accounted` manifest refers to the observed inputs, not a fidelity certification. For a known `partial` pack only, append `--allow-partial` to **prepare** after reviewing `coverage.reasons` in the local manifest. It permits gaps; it does not skip integrity, catalog or glTF checks or fill in missing assets. On verification failure, stop and obtain a consistent pack rather than removing checks. Both commands perform whole-pack deep verification, which can take time on a retail-sized pack.

The selection identifies the world by numeric `world_id`, the center by `tile: [x,z]`, and the prepared window by `tile_radius` (0–4); optional `extra_tiles` (up to 16 `[x,z]` tiles) joins far tiles to it, e.g. `[[16,6],[16,7],[7,8]]` for Saint Morning and Darkon's first-job instructors with a `tile: [13,7]`, `tile_radius: 2` window. Set `focus_gltf` only when you have a world-space position on a prepared tile; do not negate its Z or add a tile origin. HUD selections use exact image IDs or an atlas ID, locale and populated frame index. Music and SFX resolve against separate default cue tables, even when their numbers match. An optional player uses a typed model key, e.g. `"type:index"` with actual decimal IDs. Take IDs from **this pack's** verified catalogs; a source filename, array offset or guessed texture name is not a loader key.

Select native HUD frames with `media.windows: [{"window":"<catalog symbol>","at":[x,y]}]`. The preview draws bound window skins, control images and button states. It doesn't fabricate text, a portrait, minimap contents, inventory items or live HP/MP/FP/EXP values. For a modular player, `parts` selects named slots and `motions` lists MTI tokens from the player binding. Optional `idle_motion` and `walk_motion` must name selected tokens; otherwise the preview uses MTI_STAND and MTI_WALK only if selected. A prepared player at the camera focus is a diagnostic preview, not a character fetched from a game server. RGN respawn rectangles are not placed creatures.

## Cook and run (private)

Preparation replaces the isolated project under `.flyff-build/project`. Stop any running preview before preparing again; old cooked output and captures inside the project are discarded. Its generated C, staged assets, cooked output and captures are private. Run the engine **only there**, not alongside the root village project's assets. Install the Kaigen CLI first; the project pins its SDK in `hzproject.hzt`.

```sh
cd .flyff-build/project
kaigen restore
hz/hzbuild run --commands "8:screenshot;10:quit" -- --offscreen
```

Inspect the local render at `out/screenshot_commands.png` and the runtime log. Increase the capture delay if your GPU or software renderer needs more time. Do not run a root cook, use the publish command, or share a retail capture/build to show a test pass. Retail originals, converted pack files, derived images/audio, selection JSON, generated tables, caches and screenshots must stay off Git and Drive. Prefer a pack outside the checkout; if placed inside it, the only pack location intended for this is the ignored `assets/flyff-local/`. When finished, the ignored `.flyff-build/` can be deleted without changing the source pack.

In a window, use WASD to move the focus over prepared terrain, hold the right mouse button to orbit, scroll to zoom, and press F to preview the first selected SFX. The log distinguishes a music voice from an accepted SFX request and reports when the player's MTI clock advances on every part. A changing palette count is evidence of evaluated skinning, not a comparison against native-client frames.

Press M to cycle between the player and other bindings with explicitly selected motions. This inspects the model and its first selected clip at the current focus. It does not instantiate a monster from a region rectangle or claim that a creature would spawn there.

For ordinary O3D draw blocks the private cook uses the recorded effect flags and amount, following the native [SetState](https://github.com/NukeZero/Flyff-v15/blob/937ca24f966410e13a1a8f8330261b49d5751c51/Source/Source/_Common/Object3D.cpp#L2764-L2821) branch. Diffuse material alpha alone does not enable transparency. This leaves the sealed GLBs unchanged and doesn't emulate instance fades, nighttime additive passes or effects.

## Reproduce without retail data

See the [playable Flaris instructions](#playable-flaris) for the full local game instead of inspection mode.

Run from the repository root. This explicit test generator writes into a **new** directory; the runtime never invokes it. Its plane has external PNG and vertex-buffer dependencies, and its two static marker placements share one GLB. The selected tile has a nonzero origin so adding that origin twice fails the placement check.

```sh
d=$(mktemp -d)
python3 tools/flyff/tests/smoke_pack.py "$d/pack" --selection "$d/selection.json"
VERIFIER=/trusted/converter/whole_contract.py
FLYFF_WHOLE_CONTRACT="$VERIFIER" python3 -m unittest -v tools.flyff.tests.test_smoke
python3 -m tools.flyff.prepare probe "$d/pack" --verifier "$VERIFIER"
python3 -m tools.flyff.prepare prepare "$d/pack" --verifier "$VERIFIER" \
  --selection "$d/selection.json" --allow-partial
```

The synthetic selection is world `91001`, tile `[1,2]`, radius 0. Expect a spawn focus at `[192,2,-320]`, model `0:92001` from both LND and DYO, a keyed image and a horizontally flipped atlas frame, distinct music and SFX files for cue `93001`, and parsed table `(server, FixtureSheet.txt)`. The fixture is intentionally partial because it supplies only one tile. The smoke suite checks the joins, image pixels and both glTFs; follow the isolated cook steps above for an actual engine run. None of these assets or IDs represent retail Flaris.

The optional test helper `tools.flyff.tests.rig_fixture.generate(new_pack_path)` adds two authored skinned parts and a separate motion GLB to a fresh smoke pack and returns its selection dictionary. The two-part pack should probe as five validated glTF/GLB files; this checks its structure, not any retail character's animation fidelity.

## Playable Flaris

World input uses the host’s ordered key and button messages. For example, release W **before**
clicking an already selected mob to resume auto-attack; press W **after** the click to cancel it
without losing the queued next target. Chat and PIN edits consume typed movement keys.
Mob and item clicks sample the movement keys at the click, not at the end of the draw.
An X press seen by a click toggles walk mode before the next move; an ordinary X press
seen by the periodic poll toggles after that move. Prediction and the server apply the
accepted transition once. A tap between passes does not toggle.
PIN confirmation uses the text present when the OK button is released. F1–F9 poll one
binding on the page selected at that poll, including a page-arrow release in the same draw;
a full down/up tap before the poll does not execute it. An open Start menu takes a row
click before the inventory or another window underneath it.
The host still supplies one pointer position and one motion delta per draw, not per-message
coordinates or timestamps. RMB drag uses the logical button state rather than the host’s
delayed release flag.

Give `prepare` an additional private JSON profile with `--gameplay /private/gameplay.json`. It must contain exactly `movers` (an array of distinct server mover symbols), `sword` (the server item symbol of a level-one one-handed Vagrant sword) and `knuckle` (the server item symbol of a compatible Assist knuckle), and may list `items` (up to 16 distinct server item symbols whose single region-file OT_ITEM respawn row lies inside the window, e.g. `II_SYS_SYS_QUE_UNKLETTER`, `II_SYS_SYS_QUE_UNKID` and `II_SYS_SYS_QUE_YORN` for Mikyel's 2001/2002 and Loyah's `QUEST_NEWPETYORN`, whose rows lie in tile row 8: a window of `tile: [13,7]`, `tile_radius: 2` holds them, and the native-Z-2560 window edge the stride tests walk against, with Flaris's start, revival and mover groups unchanged). Each listed item must have exactly one row in the window. The existing selection must identify the real Flaris world, a bounded window containing its native start and revival point, the modular player, and the status, navigator and taskbar windows. The loader checks the pack's references; unsupported AI, weapons or required animations fail preparation instead of falling back. Neither selection file is modified.

**Static-object click surfaces:** A fresh playable prepare with the US15 v3 pack needs the original `mdlObj.inc`: its model bindings omit `m_bPick`. Set `FLYFF_MODEL_REGISTRY` to an absolute private path (also for `parity/branch.py`). Use the loose file from the authorized client inputs or the byte-identical `Server/Resource/mdlObj.inc` from the pinned server checkout. For that checkout, this extracts the exact Git bytes without checkout-time line-ending conversion:

```sh
export FLYFF_MODEL_REGISTRY=/private/path/to/mdlObj.inc
(umask 077; git -C "$PRIVATE_V15_SOURCE" show \
  937ca24f966410e13a1a8f8330261b49d5751c51:Server/Resource/mdlObj.inc > "$FLYFF_MODEL_REGISTRY")
```

The pinned file’s SHA-256 is `07ca49a52b0b53acdef8b3e03128e49681f5af906fececa0e469b0b8be42c585`. Prepare verifies the bytes against **this pack’s client inventory** before reading column seven of a matching object row ([native reader](https://github.com/NukeZero/Flyff-v15/blob/937ca24f966410e13a1a8f8330261b49d5751c51/Source/Source/_Common/ModelMng.cpp#L391-L399)). The original stays outside the pack, repo, Drive and staging tree. No loose input is needed when all selected static bindings already export `topPick` (boolean or integer 0/1), or for the non-gameplay preview.

**Flaris ground movement (levels 1–15):** Both player movement paths test NOWALK/NOMOVE after X and again after Z. The §22 retail W trials stop at native Z 3036.090 (client) / 3036.098 (server); the headless suite checks the prepared tile at that boundary. Bridge standing, landing and head clearance use collision faces, not render bounds. The network stride uses the v15 WorldServer slope rule on both peers; the offline mover uses the Neuz rule. Bridge tests use authored geometry, not a retail bridge oracle.

Click dispatch checks NPCs, mobs and items before scenery. A railing cannot veto a genuine interaction, but a ray through an empty corner of a rotated target’s world bounds is not an interaction: the ray must hit the target’s native box in its current orientation. For a walk, the picker tests visible, top-pick **render faces** in model-origin distance order. The model’s oriented box gates the raw camera ray against the far plane; the resulting face competes with bilinear terrain (terrain wins a tie). The terrain march stops its sample centres at half the far plane, not its intersections. An object-only hit borrows the land normal for the mark; this is separate from walking support. See `Model.cpp:104–142`, `World3D.cpp:2318–2459,2585–2729` and `Object3D.cpp:2326–2458` at the pinned revision.

Collision contact order follows the native link map, not asset order. The bake keeps distinct Neuz and WorldServer lists, including collisionless objects where they affect insertion order. Pickable skinned models require a matching single native physique joint per vertex. Preparation checks the client dynamic registry or explicit flags and rejects unsupported pickable model types and ship-relative destinations rather than treating them as static ground.

The playable build always includes the Info Pang guide, so the selection also needs `"guide": {"job": "vagrant", "clips_dir": "/private/pang-supply/extract/motions"}`. The pack has no verified Mvr_Guidepang motions, so they come from SOER-5's private `pang-supply.tar.gz` (sha256 `7fbbb5479ecdd3f8f66f784b9bb935374a275a871b948cb8653f65f10bc8efd0`). On a fresh machine, copy `~/.capy/work/pang-supply/` from a machine that already has it, check the tarball's hash, extract it to `extract/`, and run `sha256sum -c SHA256SUMS` inside. Without the clips, prepare stops with `Mvr_Guidepang: appear motion is not a single verified GLB`. Like the pack, this is private game data and stays off Git and Drive.

```sh
python3 -m tools.flyff.prepare prepare "$PACK" --selection "$SELECTION" \
  --gameplay "$GAMEPLAY" --verifier "$VERIFIER" --allow-partial
(cd .flyff-build/project && kaigen restore)
python3 tools/flyff/web/build.py .flyff-build/project
python3 tools/flyff/web/serve.py .flyff-build/project/web-preview.sqlite --port 3765
```

Use a current desktop Chromium browser with WebGPU in a secure top-level tab. A click or keypress unlocks browser sound. Only the sealed Web build, not the raw project or pack, should ever be served. The optional preview has no login: anyone who receives its URL can fetch the game files. Do not publish to the Kaigen gallery.

**Playing:** W runs, S backs off at a fifth of running speed (W wins when both are held), A and D turn (A wins), and X toggles walking. Space jumps, and holding it jumps again on landing; a jump keeps the move it took off with. Like a move key, Space also ends auto-attack and a pending approach. Double-tapping W to auto-run and the two-button jump are not supported. Turning, jumping or toggling walk ends a click-to-move walk, and a swing holds the character in place until its animation ends. Right-drag or the arrow keys orbit and tilt the camera, and the wheel or PageUp/PageDown zoom. Click the ground to travel; click an original monster to approach and attack. Tab selects the next available target by distance; F1 approaches and attacks it. Escape cancels. F1–F9 activate occupied shortcut slots (empty slots do nothing). Drag a skill onto consecutive Action Slot boxes; C runs the queue and right-click removes an entry. E collects nearby dropped Penya. Shift+1 through Shift+4 spend earned stat points on STR, STA, DEX and INT. Enter revives a defeated character at the named Flaris lodestar.

The normal session starts as a level-one Vagrant. F10 then Enter deliberately starts a **new** level-28 Assist practice session to test gathering monsters and Burst Crack without claiming the level was earned. Repeat to start a fresh Vagrant; Escape cancels before the reset. Refreshing the page starts over. Only the chosen native RGN groups are populated: this is local, solo PvE with a bounded set of abilities, not a server, multiplayer world, persistent character or full skill tree.

## Session smoke test

`tools/flyff/session_smoke.py` plays the town on a dedicated server with timed engine `--commands` input: every touch, key and screenshot is scripted at a fixed time, and nothing reacts to the screen. Build the prepared project natively first (`kaigen restore`, then `hz/hzbuild macos` or `linux`), then run it from the repository root with a free UDP 4470 and TCP 4471:

```sh
python3 tools/flyff/session_smoke.py /private/session-run --project .flyff-build/project
```

It starts `--server --offscreen` on a fresh roster in the output directory and joins 1280x720 clients on its tickets. The shop and restart clients run offscreen; the two-client loot check opens windows. The runner judges each check from the server log and the clients' `Flaris: parity` lines, prints one JSON line per run, and exits 0 only when every check passes.

- **Checks 1 and 2** (`--checks 12`): dragging the Wooden Sword at 0 Penya opens the "Not enough penya." message box. The character dismisses it with OK, sells the biscuit for 8 and buys the sword. The server is then restarted on the same roster, and the client rejoins on a new ticket with the sword and 0 Penya.
- **Shop preflight** (`--checks 13`): dragging the Long Sword at 0 Penya opens the same message box. OK dismisses it without opening a buy confirmation, adding an item, or changing the balance.
- **Check 3** (`--checks 3`): client A kills a Small Aibatt and both clients see its Penya. Client B clicks the Penya inside the 7 s loot priority and gets "Another player has priority on this item.", then takes it after 7 s.
  - Client B runs as a copy of the binary named `sol-eremus-b`. The engine keeps app data per executable name, so the copy has its own guest key and joins as a second character.
  - Both clients run with `--fixed-dt`, but loot priority and combat follow the server's real-time clock and dice. The check therefore retries (`--tries`, default 6) and passes on the first try that meets every step. On the Mac it took 1 of 4 tries; the misses were B's click landing beside the Penya or after the priority had run out.

Click positions assume the native Flaris start and a 1280x720 canvas. The logs and the `shots/` it moves into the output directory show pack content, so keep that directory private.

## Server rosters

The default save is `roster.hzt` under the server's Flaris app-data directory; `--roster <path>` overrides it. Keep the directory private: guest identities are bearer credentials. Version 5 stores reflected, named character fields, occupied slots and remaining consumable durations, not connection IDs, open bank sessions or native component bytes. An exclusive lock protects each roster. Checkpoints replace the primary atomically after saving the previous primary as `.bak`; recovery keeps a damaged primary as `.bad`. An unsupported version refuses startup even if an older backup could be read.

To carry forward a **v4** roster, stop the server and run:

```sh
python3 tools/flyff/migrate_roster.py /private/flaris/roster.bin /private/flaris/roster.hzt
```

The importer accepts the v4 little-endian release layout and verifies its checksum. It leaves the input alone and refuses an existing destination or backup. Supply the v4 `.bak` as input if the primary is damaged. Restart on the new path and verify a character before archiving the old files. Without an HZT primary or backup, default startup notices a legacy roster rather than silently creating an empty town. For any other version, retain the original and use its matching server until there is an explicit migration.

## Fonts

The original client draws text with Windows system fonts (Arial, Arial Black, and Gulim at sizes 8, 9, 13 and 20). Those fonts are not part of the game's files, so the one sanctioned substitute is the metric-compatible free set bundled under `assets/fonts/`, each with its licence beside it. `tools/flyff/fonts.py` maps a client font name to a bundled face (`resolve(name, bold)`): Arial to Liberation Sans, Arial Black to Liberation Sans Bold, and Gulim (`굴림`) to Nanum Gothic. Any other name is refused rather than guessed. Each directory also holds a family manifest (`liberation-sans.hzt`, `nanum-gothic.hzt`, Regular 400 and Bold 700) that the cook turns into a `UIFontFamilyBlobAsset`; the root cook finds them under `assets/`, and `prepare` copies the faces, manifests and licences into the private project's `assets/fonts/`. The client loads Liberation Sans as its default UI family with Nanum Gothic as the per-glyph fallback for Hangul, and logs `default font family Liberation Sans ready` once its faces are drawable. Do not add Windows fonts or other substitutes.

Open question: the client also names MS Sans Serif. It has no bundled substitute yet and `resolve` refuses it until the Captain picks one.

| File | Licence | Source | sha256 |
|---|---|---|---|
| `liberation-sans/LiberationSans-Regular.ttf` | SIL OFL 1.1 (`LICENSE`) | [liberation-fonts-ttf-2.1.5.tar.gz](https://github.com/liberationfonts/liberation-fonts/files/7261482/liberation-fonts-ttf-2.1.5.tar.gz) from the [2.1.5 release](https://github.com/liberationfonts/liberation-fonts/releases/tag/2.1.5) (archive sha256 `7191c669bf38899f73a2094ed00f7b800553364f90e2637010a69c0e268f25d0`) | `76d04c18ea243f426b7de1f3ad208e927008f961dc5945e5aad352d0dfde8ee8` |
| `liberation-sans/LiberationSans-Bold.ttf` | SIL OFL 1.1 (`LICENSE`) | same archive | `788abee4c806d660e8aee46689dd8540cd4bb98da03dcc9d171ce3efd99a9173` |
| `liberation-sans/LICENSE` | | same archive | `93fed46019c38bbe566b479d22148e2e8a1e85ada614accb0211c37b2c61c19b` |
| `nanum-gothic/NanumGothic-Regular.ttf` | SIL OFL 1.1 (`OFL.txt`) | [google/fonts ofl/nanumgothic](https://github.com/google/fonts/tree/659809eda7ec80537c26fcc286990c183a71dab0/ofl/nanumgothic) at `659809e` | `76f45ef4a6bcff344c837c95a7dcc26e017e38b5846d5ae0cdcb5b86be2e2d31` |
| `nanum-gothic/NanumGothic-Bold.ttf` | SIL OFL 1.1 (`OFL.txt`) | same directory | `f96298f9fb18e364d2370f4c3ce948ac67a2b61af992d7234bc15c42b033c674` |
| `nanum-gothic/OFL.txt` | | same directory | `eeacf16032901d0ed0456876ec77b8f0fda6b3fecec7d972f8543eb602e6c30f` |

## Parity scores

`tools/flyff/parity/` plays the scenarios in the Captain's `handoffs/parity/scenarios.json` against a sealed Web build with ordinary mouse and keyboard input (`runner.py`), and scores the traces against the original reference traces (`score.py`, one line per scenario: pass or the first differing field). Traces, screenshots and builds are private and never go into Git or Drive. The runner launches headless Chromium only: `--gpu metal` (the default on macOS) uses the Mac GPU without a window, and `--gpu swiftshader` (the default elsewhere) renders in software.

For a long run, `watch.py PROGRESS_MD LOG -- RUNNER_ARGS...` runs the runner and rewrites a progress file after every scenario with its time and end reason (completed, deadline, blocked, harness_error). It stops the run when no scenario finishes for 30 minutes or when two in a row end on a walk deadline.

To score a branch, `branch.py` checks the branch out in its own worktree, prepares and cooks that branch's build, serves it on a free 127.0.0.1 port, plays the named subset with this checkout's runner and writes `WORKDIR/<branch>-<sha>.score.md`:

```sh
FLYFF_PACK=… FLYFF_SELECTION=… FLYFF_GAMEPLAY=… FLYFF_VERIFIER=… FLYFF_MODEL_REGISTRY=… \
python3 tools/flyff/parity/branch.py feat/my-branch ~/parity-runs scenarios.json reference-traces/ \
  --phase town --only S303-TOWN-BUY-LUDA-LONGSWORD --route route
```

A machine without the verifier plays a stage prepared elsewhere from the same commit: run `--prepare-only` where the pack is verified, move `<branch>-<sha>.stage.tar` privately, and pass `--stage` there. A stage from another commit is refused. Each run starts a fresh character, so a scenario whose preconditions come from earlier scenarios is reported `blocked` unless the subset includes them; use `--from ID` for a contiguous stretch. `--serve-python` names a Python 3.11+ for the server when the runner's Python is older.

**Asking for a score.** Branch owners don't run this themselves: comment on ASA-14 with the branch name and the subset (phases or scenario ids, in scenarios.json order). The parity owner builds that branch, plays it on the Mac and replies with its score.md lines next to the master score for the same subset, so a fix shows as a scenario flipping to pass with no passing scenario flipping back.
