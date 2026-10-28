const assert = require("node:assert/strict");
const { normalize, attach } = require("../Web/touch-stick.js");

function magnitude(value) {
  return Math.hypot(value.x, value.y);
}

assert.deepEqual(normalize(0, 0, 100), { x: 0, y: 0 }, "center must be neutral");
assert.deepEqual(normalize(5, -5, 100), { x: 0, y: 0 }, "dead-zone jitter must be ignored");
assert.ok(Math.abs(normalize(56, 0, 100).x - 0.5) < 1e-12, "dead-zone response must be rescaled smoothly");

const diagonal = normalize(100, 100, 100);
assert.ok(Math.abs(magnitude(diagonal) - 1) < 1e-12, "diagonal input must be radially clamped");
assert.ok(Math.abs(diagonal.x - diagonal.y) < 1e-12, "diagonal directions must remain balanced");

const saturated = normalize(300, 0, 100);
assert.ok(Math.abs(saturated.x - 1) < 1e-12 && saturated.y === 0, "overtravel must clamp to full speed");
assert.deepEqual(normalize(20, 20, 0), { x: 0, y: 0 }, "invalid geometry must fail neutral");
assert.deepEqual(normalize(Number.NaN, 1, 100), { x: 0, y: 0 }, "invalid pointer coordinates must fail neutral");
assert.deepEqual(normalize(0, 30, 100, Number.NaN), normalize(0, 30, 100), "invalid deadzone must use the default");

const windowListeners = {};
global.window = { addEventListener(name, callback) { windowListeners[name] = callback; } };
const listeners = {};
const classes = new Set();
const surface = {
  style: {},
  addEventListener(name, callback) { listeners[name] = callback; },
  setPointerCapture(id) { this.captured = id; },
  getBoundingClientRect() { return { left: 10, top: 20, width: 100, height: 100 }; },
  classList: {
    add(name) { classes.add(name); },
    remove(name) { classes.delete(name); },
  },
};
const knob = { style: {} };
const sent = [];
attach(surface, knob, (x, y) => sent.push({ x, y }));
function pointer(pointerId, clientX, clientY) {
  return { pointerId, clientX, clientY, prevented: false, preventDefault() { this.prevented = true; } };
}
listeners.pointerdown(pointer(3, 110, 70));
assert.equal(surface.captured, 3);
assert.ok(classes.has("active"));
assert.ok(Math.abs(sent.at(-1).x - 1) < 1e-12);
listeners.pointermove(pointer(4, 10, 70));
assert.ok(Math.abs(sent.at(-1).x - 1) < 1e-12, "another pointer must not steal the stick");
listeners.pointermove(pointer(3, 10, 70));
assert.ok(Math.abs(sent.at(-1).x + 1) < 1e-12);
listeners.pointerup(pointer(3, 10, 70));
assert.deepEqual(sent.at(-1), { x: 0, y: 0 }, "release must neutralize movement");
assert.ok(!classes.has("active"));
assert.equal(knob.style.transform, "translate(-50%, -50%)");
listeners.pointerdown(pointer(8, 110, 70));
windowListeners.blur();
assert.deepEqual(sent.at(-1), { x: 0, y: 0 }, "window blur must release movement");

delete global.window;
console.log("WebGL touch-stick tests passed");
