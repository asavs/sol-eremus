import { createGame } from "./main.js";

const status = document.querySelector("output");
const canvas = document.querySelector("canvas");
canvas.addEventListener("pointerdown", () => canvas.focus({ preventScroll: true }));
canvas.addEventListener("contextmenu", (event) => {
  if (document.activeElement !== canvas) event.stopImmediatePropagation();
}, true);
canvas.addEventListener("keydown", (event) => {
  if (/^(F([1-9]|10)|Space|Tab)$/.test(event.code)) event.preventDefault();
});
for (const type of ["keydown", "keyup"]) {
  document.querySelector("details").addEventListener(type, (event) => event.stopPropagation());
}
const fail = (message) => {
  document.body.dataset.state = "failed";
  status.textContent = String(message);
};
try {
  if (!crossOriginIsolated || !navigator.gpu)
    throw new Error("This playtest requires WebGPU and a cross-origin isolated, secure browser.");
  const game = createGame({ canvas });
  game.oncrash = fail;
  game.onexit = () => fail("The game has stopped.");
  await game.ready;
  document.body.dataset.state = "running";
  status.textContent = "";
} catch (error) {
  fail(error.message);
}
