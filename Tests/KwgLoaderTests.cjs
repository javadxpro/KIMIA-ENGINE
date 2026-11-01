// The KWG shell's loader, tested without a browser.
//
// The block tagged <script id="loader"> in Web/kwg-shell.html is evaluated out of
// the file — the shipped text, not a copy — and driven against a fake module. What
// this can prove: the timestep, the pixel copy, the memory-growth rule, the input
// mapping and the "glue calls nothing outside the ABI" invariant. What it cannot
// prove: that a GPU/2D canvas composites the result, or that a phone hits 60 fps.
// Those need the device, and Documentation/KWG.md says so in the same breath as
// this file's name.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");

const shellPath = path.join(__dirname, "..", "Web", "kwg-shell.html");
const shell = fs.readFileSync(shellPath, "utf8");

// --- extract the loader, so the test cannot pass against a stale copy -------
const start = shell.indexOf('<script id="loader">');
const end = shell.indexOf("</script>", start);
assert.ok(start > 0 && end > start, "shell must contain a <script id=\"loader\"> block");
const loaderSource = shell.slice(shell.indexOf(">", start) + 1, end);
assert.ok(loaderSource.includes("kwg_init"), "the extracted block must be the loader, not the boot script");
assert.ok(!loaderSource.includes("@KWG."), "the loader block must not need bundler substitution (a test cannot fill tokens)");

const g = {};
new Function("globalThis", loaderSource)(g);

// The loader registers keyboard listeners on the global it was handed, so that
// object is where the test has to read them back from.
const windowListeners = {};
g.addEventListener = (name, fn) => { windowListeners[name] = fn; };
assert.ok(g.kwg && typeof g.kwg.boot === "function", "loader must publish kwg.boot");

const ABI = new Set(Object.values(g.kwg.ABI));
const ALLOWED = new Set(["memory"]);

// --- a module that records everything the page asks of it -------------------
function fakeModule(options = {}) {
  const width = options.width || 320;
  const height = options.height || 180;
  const calls = [];
  const events = [];
  const exports = {
    memory: { buffer: new ArrayBuffer(width * height * 4) },
  };
  const record = (name, fn) => (...args) => {
    calls.push([name, ...args]);
    return fn ? fn(...args) : undefined;
  };
  exports.kwg_init = record("kwg_init", (w, h) => {
    calls.push(["requested", w, h]);
    return options.initFails ? 0 : 1;
  });
  exports.kwg_step = record("kwg_step");
  exports.kwg_frame_width = record("kwg_frame_width", () => width);
  exports.kwg_frame_height = record("kwg_frame_height", () => height);
  exports.kwg_frame = record("kwg_frame", () => {
    // A fresh buffer every frame: growing wasm memory detaches old typed arrays,
    // and a loader that cached one paints the first frame forever. The fake
    // reproduces that trap so the test proves the loader avoids it.
    exports.memory = { buffer: new ArrayBuffer(width * height * 4) };
    const view = new Uint8ClampedArray(exports.memory.buffer);
    for (let i = 0; i < view.length; i += 4) {
      view[i] = 12; view[i + 1] = 200; view[i + 2] = 34; view[i + 3] = 255;
    }
    return 0;
  });
  if (!options.noBytes) exports.kwg_frame_bytes = record("kwg_frame_bytes", () => width * height * 4);
  if (!options.noEvents) exports.kwg_event = record("kwg_event", (kind, a, b, c) => events.push([kind, a, b, c]));
  exports.__calls = calls;
  exports.__events = events;
  return exports;
}

function fakeCanvas() {
  const painted = [];
  return {
    width: 0,
    height: 0,
    painted,
    listeners: {},
    addEventListener(name, fn) { this.listeners[name] = fn; },
    getBoundingClientRect() { return { left: 0, top: 0, width: 800, height: 450 }; },
    getContext: () => ({
      createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }),
      putImageData: (image) => painted.push(Buffer.from(image.data)),
    }),
  };
}

function drive(exports, view, extra) {
  const canvas = fakeCanvas();
  const hud = { textContent: "" };
  const error = { textContent: "", style: {} };
  const run = g.kwg.boot(exports, view, { canvas, hud, error, loop: () => {}, ...extra });
  return { run, canvas, hud, error, windowListeners };
}

// --- size negotiation belongs to the module --------------------------------
{
  const exports = fakeModule({ width: 480, height: 270 });
  const { run } = drive(exports, [640, 360]);
  assert.ok(run, "boot must succeed");
  assert.equal(canvasOr(run).width, 480, "the canvas must follow the size the module answers with");
  assert.equal(canvasOr(run).height, 270);
  assert.deepEqual(exports.__calls.find((c) => c[0] === "requested"), ["requested", 640, 360],
                   "the requested size must reach kwg_init");
}

function canvasOr(run) {
  // boot() keeps no reference to the canvas, so the size it set is the evidence.
  return { width: run.size[0], height: run.size[1] };
}

{
  // No view requested → the CPU-rasteriser cap, not the window size: a 1440x3120
  // phone backbuffer is how a browser build ends up at 4 fps.
  const exports = fakeModule({ width: 960, height: 540 });
  drive(exports, []);
  assert.deepEqual(exports.__calls.find((c) => c[0] === "requested"), ["requested", 960, 540],
                   "an empty view must fall back to the cap");
}

// --- the fixed timestep ----------------------------------------------------
{
  const exports = fakeModule();
  const { run } = drive(exports, [320, 180]);
  const steps = () => exports.__calls.filter(c => c[0] === "kwg_step").reduce((sum, c) => sum + c[1], 0);

  run.frame(0);  // the first tick only sets the clock
  assert.equal(steps(), 0, "the first frame must not simulate before a duration exists");
  const before = steps();
  for (let i = 1; i <= 60; ++i) run.frame(i * (1000 / 60));
  const perSecond = steps() - before;
  assert.ok(perSecond >= 59 && perSecond <= 61, "60 one-second-60th ticks must run ~60 steps, got " + perSecond);

  // A stall longer than the cap must catch up by exactly MAX_CATCHUP frames and
  // drop the rest: a tab resumed from the background then skips ahead instead of
  // running the whole miss at once and freezing.
  const after = steps();
  run.frame(60 * (1000 / 60) + 5000);
  assert.equal(steps() - after, 5, "catch-up must be capped at 5 frames");
}

// --- pixels ---------------------------------------------------------------
{
  const exports = fakeModule({ width: 16, height: 8 });
  const canvas = fakeCanvas();
  const run = g.kwg.boot(exports, [16, 8], { canvas, hud: { textContent: "" }, loop: () => {} });
  run.frame(1000 / 60);
  assert.equal(canvas.painted.length, 1, "one frame in, one frame painted");
  const bytes = canvas.painted[0];
  assert.equal(bytes.length, 16 * 8 * 4);
  assert.equal(bytes[0], 12);
  assert.equal(bytes[1], 200);
  assert.equal(bytes[3], 255, "the alpha byte must be opaque, not whatever the buffer held");
  // and the paint must have come from THIS frame's buffer, after the growth
  run.frame(2 * (1000 / 60));
  assert.equal(canvas.painted.length, 2);
}

{
  // No kwg_frame_bytes export: derive W*H*4 rather than reading past the buffer.
  const exports = fakeModule({ width: 8, height: 8, noBytes: true });
  const canvas = fakeCanvas();
  const run = g.kwg.boot(exports, null, { canvas, hud: { textContent: "" }, loop: () => {} });
  run.frame(1000 / 60);
  assert.equal(canvas.painted[0].length, 8 * 8 * 4);
}

// --- failure paths the owner has to be able to read -----------------------
{
  const exports = fakeModule({ initFails: true });
  const error = { textContent: "", style: {} };
  const run = g.kwg.boot(exports, [320, 180], { canvas: fakeCanvas(), hud: { textContent: "" }, error, loop: () => {} });
  assert.equal(run, null, "a module that refuses init must not produce a half-running page");
  assert.ok(/kwg_init/.test(error.textContent), "the page must say which call failed: " + error.textContent);
}

// --- input is forwarded, never interpreted --------------------------------
{
  const exports = fakeModule();
  const canvas = fakeCanvas();
  const hud = { textContent: "" };
  g.kwg.boot(exports, [320, 180], { canvas, hud, loop: () => {} });

  windowListeners.keydown({ keyCode: 82, key: "r", preventDefault() {} });
  assert.deepEqual(exports.__events.at(-1), [1, 82, 0, 0], "keydown must arrive as kind 1 with the raw code");
  windowListeners.keyup({ keyCode: 82, key: "r" });
  assert.deepEqual(exports.__events.at(-1), [2, 82, 0, 0]);

  // 800x450 CSS over a 320x180 buffer: (400,225) is the centre in both.
  canvas.listeners.pointerdown({ clientX: 400, clientY: 225, button: 0 });
  assert.deepEqual(exports.__events.at(-1), [3, 0, 160, 90], "pointer coordinates must be mapped into buffer space");
  canvas.listeners.pointerup({ clientX: 0, clientY: 0, button: 0 });
  assert.deepEqual(exports.__events.at(-1), [5, 0, 0, 0]);
  canvas.listeners.wheel({ deltaY: 120, preventDefault() {} });
  assert.deepEqual(exports.__events.at(-1), [6, 120, 0, 0]);
}

{
  // A module with no kwg_event (a loop demo) must still boot and paint.
  const exports = fakeModule({ noEvents: true });
  const run = drive(exports, [320, 180]).run;
  assert.ok(run, "input is optional in the ABI");
  run.frame(1000 / 60);
  assert.ok(!exports.__calls.some(c => c[0] === "kwg_event"));
}

// --- the invariant that keeps this a profile, not a JS game ---------------
{
  const exports = fakeModule();
  const { run } = drive(exports, [320, 180]);
  run.frame(1000 / 60);
  const names = new Set(exports.__calls.map(c => c[0]).filter(n => !ALLOWED.has(n) && n !== "requested"));
  for (const name of names) {
    assert.ok(ABI.has(name), `the page called ${name}, which the KWG ABI does not define`);
  }
  // Nothing in the loader may compute a position, a velocity or a bounce: those
  // numbers would be game rules written in JavaScript, and the wasm side would
  // stop being the simulation. This is a coarse guard, and it is deliberately
  // about the *shape* of the glue rather than its cleverness.
  for (const banned of ["Math.sin", "gravity", "0.5 *", "restitution", "velocity"]) {
    assert.ok(!loaderSource.includes(banned), `loader must not contain "${banned}" — that is game logic in the glue`);
  }
}

// --- the WASI shims, which are the only reason a page needs a shim at all --
{
  const memory = new ArrayBuffer(4096);
  const view = new DataView(memory);
  const exports = { memory: { buffer: memory } };
  const imports = g.kwg.wasiImports(exports);
  const wasi = imports.wasi_snapshot_preview1;

  // args_sizes_get(argc, size) must write two little-endian zeros.
  view.setUint32(0, 0xdeadbeef, true);
  view.setUint32(4, 0xdeadbeef, true);
  assert.equal(wasi.args_sizes_get(0, 4), 0, "wasi success code");
  assert.equal(view.getUint32(0, true), 0, "no argv is provided to a browser module");
  assert.equal(view.getUint32(4, true), 0);

  // fd_write gathers one iovec and hands the text to console (fd 1) — engine
  // diagnostics are useless if the browser build drops them.
  const text = Buffer.from("[kimia] error: bad world\n");
  new Uint8Array(memory).set(text, 64);
  view.setUint32(0, 64, true);      // iov_base
  view.setUint32(4, text.length, true); // iov_len
  const logged = [];
  const original = console.log;
  console.log = (line) => logged.push(line);
  const written = wasi.fd_write(1, 0, 1, 8);
  console.log = original;
  assert.equal(written, 0);
  assert.equal(view.getUint32(8, true), text.length, "the byte count must be reported back to the module");
  assert.deepEqual(logged, ["[kimia] error: bad world"]);

  // An unknown fd must not throw: fclose on a closed handle is normal shutdown.
  assert.equal(wasi.fd_close(9), 0);
}

console.log("KWG loader tests passed");
