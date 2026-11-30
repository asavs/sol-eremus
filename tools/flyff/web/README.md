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
