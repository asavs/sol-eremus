# Local WebGPU playtest

Start with an already prepared FlyFF stage immediately inside the repo's ignored
`.flyff-build/`, mode 0700. **Do not build from the repo root.** The web target
cooks assets; never use it on the source checkout. For an independent baseline,
copy the stage once, before beginning other builds:

```sh
umask 077
cp -a --reflink=auto .flyff-build/project .flyff-build/web-probe
(cd .flyff-build/web-probe && kaigen engine add wasm)  # once per pinned SDK install
python3 tools/flyff/web/build.py .flyff-build/web-probe
python3 tools/flyff/web/serve.py .flyff-build/web-probe/web-preview.sqlite --port 3765
```

The build uses `kaigen wasm --release` against the pinned 0.7.1.002 engine, then
atomically seals an allowlist into a private file. The pinned SDK embeds a
private API ingest bearer and a separate license stamp in the release WASM.
The packager verifies the generated ingest declaration against the local SDK
and zeroes only its single NUL-terminated field in the **served copy**.
It leaves the engine license stamp and executable code intact, scans every
served input for remaining token bytes, and produces fresh Brotli bytes from
the sanitized module with Node. If the SDK changes this layout, packaging fails.
Never serve the raw SDK build or its pre-compressed output.
The package also includes six runtime/worker JS bundles and cooked HZA, KTX
and QOA files. It supplies its own small production HTML/JS entry point.
The SDK's distribution directory is **not** a safe document root: it includes
an `assets` symlink to source, an `obj` directory and build metadata. None are
served. There are no SDK development endpoints, directory listings, source
maps, file uploads, source pack or disk path routing. The server reads exact
entries in the sealed file; it never serves an arbitrary directory.

Open `http://127.0.0.1:3765/` locally. This server has **no login**; whoever
can reach an authorized HTTPS preview can download the game and its cooked
assets. A preview URL is a bearer link, not account-level authorization. Do
not publish it, log it, use a public gallery, or forward the service without
the playtest owner's approval. Keep the database, screenshots and logs off
Git, Drive and external services. Stop the server to end access. Re-run the
build after changing the staged game; stop the server before replacing its bundle.

Use current desktop Chromium with WebGPU enabled in a secure top-level tab.
A reverse proxy must preserve the isolation headers, MIME and Brotli encoding,
byte ranges and content lengths. The page disallows framing and cross-origin
asset requests; open the preview directly instead of embedding it. WASM
requires shared memory. Audio resumes on a click or keypress when required by
browser autoplay policy. Safari, mobile, hardware GPUs and external proxy
headers need their own tests; a local software adapter cannot establish them.

Capy's *Machines → Previews* documentation confirms the bearer-link access
model but does not guarantee COOP/COEP, CSP, X-Frame-Options, or byte-range
behavior at its proxy. The exposure owner should compare the HTTPS responses
against these local expectations before announcing the link:

| Request | Expected response |
| --- | --- |
| `HEAD /` | 200, COOP `same-origin`, COEP `require-corp`, X-Frame-Options `DENY`, no-store |
| `HEAD /game.wasm.br` | 200, `application/wasm`, Content-Encoding `br` |
| `GET /cooked/catalog.hza` with `Range: bytes=0-3` | 206, four bytes and a matching Content-Range |
| `GET /src/`, `/assets/`, `/cooked/`, `/fp_modules.json`, `/main.js.map` | 404, empty body |

Then open the HTTPS URL as a top-level page and confirm
`window.isSecureContext && window.crossOriginIsolated && !!navigator.gpu`
and a rendered game. A 200 on the page or WASM alone is not sufficient.

## Playable readiness

The page never uncovers the game on `game.ready`, which only means "first frame drawn". `src/flyff/browser_ready.h`
declares a `browser_ready` TO_HOST message, sent once, when all of these hold after `renderer_update`:

- the avatar's draw parts are asset-READY, uploaded to the renderer and linked into the ECS render graph, with a pose sampled;
- the ground tile under the player is resident the same way;
- every pipeline made so far is compiled and the renderer's texture-upload queue is empty;
- two frames have been drawn.

Distant tiles, streaming rings and the HUD never gate it. The page keeps an `aria-live` cover over a hidden,
non-clickable canvas until the message arrives, then reveals the world and focuses it. Cover text is static: it
never shows a percentage or progress the page cannot measure. A build without the message (old bundle) keeps the
cover and offers one explicit "show the world without the readiness signal" button; it never guesses.

Integrating the signal into the game (four edits, done by the app owner):

1. Add `"browser_ready.h"` to the headers `tools/flyff/prepare.py` copies.
2. After `#include "media.h"` in `src/flyff/flyff.c.in`: `#include "browser_ready.h"`. Codegen already includes it
   from `host_messages.gen.h`; this second include is where the helpers compile, once `HZ_HOST_TAG_BROWSER_READY` exists.
3. Add `b32 browser_ready_sent;` to `FlyffRuntime`.
4. At the end of `app_update_and_render`, after `renderer_update(...)`:
   `if (is_main_thread()) ff_browser_ready_tick(s->ecs, s->assets, s->renderer, &s->field, &s->player, s->focus, s->player_live, true, &s->browser_ready_sent);`
   Pass a real predicate instead of `true` only if guide art must be resident first.

Measured on this VM (Chromium 158, SwiftShader, 4 cores under load): the cover held past the first frame and
released on frame 104 with 6 avatar parts and terrain resident; the first revealed canvas frame was 0.1% near-black;
`smoke.py` fails if the cover drops at the first frame, if the signal is missing terrain, or if the revealed frame
is mostly black. Keyboard and pointer handlers only reach the engine while the revealed canvas has focus, so the
loading page, the Controls list and any in-page tutorial keep their normal behaviour.

## Verify

```sh
python3 -m unittest discover -s tools/flyff/web -v
uv venv ~/.capy/work/asa10-web-venv
uv pip install --python ~/.capy/work/asa10-web-venv/bin/python playwright pillow
~/.capy/work/asa10-web-venv/bin/python tools/flyff/web/smoke.py .flyff-build/web-probe/web-preview.sqlite
```

The HTTP tests use only synthetic bytes. The browser test needs `chromium` on
PATH (or `CHROMIUM_PATH`); the build and tests use Node's built-in Brotli codec.
The smoke starts an ephemeral loopback server, runs the real game with matched
SwiftShader Vulkan and ANGLE compositor backends, checks isolation, keyboard
scope, suspended-to-running audio on a real click and frame color variation, and
writes its console log and two frames into `web-evidence/` **beside the
private database**. It reports scalar measurements only. Do not submit those
frames, the engine log or the database as public test fixtures.
