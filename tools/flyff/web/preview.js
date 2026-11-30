import { createGame } from "./main.js";
import { HOST_SCHEMA, hostMessages } from "./host_messages.gen.js";

const canvas = document.querySelector("#game");
const loading = document.querySelector("#loading");
const title = document.querySelector("#loading-title");
const detail = document.querySelector("#loading-detail");
const note = document.querySelector("#loading-note");
const fallback = document.querySelector("#loading-continue");
const controls = document.querySelector("#controls");
const playable = () => document.body.dataset.state === "ready" || document.body.dataset.state === "unverified";

const fail = (message) => {
  document.body.dataset.state = "failed";
  title.textContent = "Flaris could not start";
  detail.className = "failure";
  detail.textContent = String(message);
  note.hidden = fallback.hidden = true;
};

const reveal = (state, message) => {
  clearTimeout(slow);
  document.body.dataset.state = state;
  document.body.dataset.detail = message;
  canvas.tabIndex = 0;
  canvas.focus({ preventScroll: true });
};

// game input belongs to the focused canvas only: keys aimed at the loading page, the controls list or
// any other page element keep their normal browser behaviour even though the engine listens on window
const gameFocused = () => document.activeElement === canvas && playable();
for (const type of ["keydown", "keyup"]) {
  window.addEventListener(type, (event) => {
    if (!gameFocused()) event.stopImmediatePropagation();
    else if (/^(F([1-9]|10)|Space|Tab)$/.test(event.code)) event.preventDefault();
  }, true);
}
canvas.addEventListener("pointerdown", () => canvas.focus({ preventScroll: true }));
window.addEventListener("pointerdown", (event) => {
  if (!gameFocused() && event.target !== canvas) canvas.blur();
}, true);
canvas.addEventListener("contextmenu", (event) => {
  if (gameFocused()) event.preventDefault();
});
controls.addEventListener("toggle", () => {
  if (controls.open) {
    controls.querySelector("summary").focus();
    canvas.blur();
  }
});

// nothing below claims progress: the cover stays until the game reports its own first drawable frame
const slow = setTimeout(() => { note.hidden = false; }, 15000);

try {
  if (!crossOriginIsolated || !navigator.gpu)
    throw new Error("This playtest needs WebGPU in a secure, cross-origin isolated page.");
  const game = createGame({ canvas });
  game.oncrash = fail;
  game.onexit = () => fail("The game has stopped.");
  if ("browser_ready" in HOST_SCHEMA.messages) {
    hostMessages(game).on.browser_ready((message) => {
      window.testPlayable = { ...message, atMs: performance.now() };
      if (message.terrain) reveal("ready", `ready frame ${message.frame}`);
    });
  } else {
    fallback.hidden = false;
    fallback.addEventListener("click", () => {
      fallback.hidden = true;
      reveal("unverified", "no readiness signal in this build");
    });
  }
  await game.ready;
  window.testBooted = { state: document.body.dataset.state, atMs: performance.now() };
} catch (error) {
  fail(error.message);
}
