// Exercise the *generated* WebViewer pad code with a mock DOM, not a browser.
// HTML is passed on stdin by test_first3d_example.py after launching the app.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const html = fs.readFileSync(0, 'utf8');
const start = html.indexOf('function post(q)');
const end = html.indexOf('setInterval(showMenu,300)', start);
assert.ok(start >= 0 && end > start, 'generated pad script not found');

const sent = [];
const windowHandlers = {};
const window = {addEventListener(name, handler) { (windowHandlers[name] ||= []).push(handler); }};
function pad() {
  return {handlers: {}, style: {}, innerHTML: '', addEventListener(name, handler) { this.handlers[name] = handler; },
    contains(button) { return button.parent === this; },
    setPointerCapture(id) { this.captured = id; }};
}
const staticPad = pad(), dynamicPad = pad(), look = pad(), title = {style: {}};
let hit = null, menuResponse = null;
const documentHandlers = {};
const document = {hidden: false, addEventListener(name, handler) { (documentHandlers[name] ||= []).push(handler); },
  getElementById(id) { return id === 'staticpad' ? staticPad : id === 'pad' ? dynamicPad : id === 'look' ? look : title; },
  elementFromPoint() { return hit; }};
const context = {window, document, fetch(url) {
  if (url === '/menu') return Promise.resolve({json() { return Promise.resolve(menuResponse); }});
  sent.push(url); return Promise.resolve();
}, playSfx() {}};
// Exercise only the pad bridge; unrelated controls may precede it.
const padStart = html.indexOf('var padPointers=', start);
assert.ok(padStart > start && padStart < end);
vm.runInNewContext(html.slice(start, html.indexOf('\n', start) + 1) + html.slice(padStart, end), context);
const lookStart = html.indexOf("var look=document.getElementById('look')", end);
const lookEnd = html.indexOf("var img=document.getElementById('frame')", lookStart);
assert.ok(lookStart >= 0 && lookEnd > lookStart, 'generated look script not found');
vm.runInNewContext(html.slice(lookStart, lookEnd), context);
function button(parent, key, hold) {
  return {parent, closest() { return this; }, contains(other) { return other === this; },
    getAttribute(name) { return name === 'data-key' ? key : hold ? '1' : '0'; }};
}
const left = button(staticPad, 'a', true);
const tap = button(staticPad, 'r', false);
function event(id, target) { return {pointerId:id, target, clientX:10, clientY:10, preventDefault(){}}; }
function down(el, id, target) { el.handlers.pointerdown(event(id, target)); }
function fire(name, ev) { for (const handler of windowHandlers[name] || []) handler(ev); }
function fireDocument(name) { for (const handler of documentHandlers[name] || []) handler(); }

// Release outside the pad must still end a hold, and a second release is inert.
down(staticPad, 1, left);
fire('pointerup', event(1, {closest(){return null;}}));
fire('pointerup', event(1, left));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);

// Two pointers on the same key must not release it until the last one ends.
down(staticPad, 2, left); down(staticPad, 3, left);
fire('pointerup', event(2, left));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1']);
fire('pointercancel', event(3, left));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=0']);

// Tap fires once on release inside, but never after cancellation/outside/blur.
hit = tap; down(staticPad, 4, tap); fire('pointerup', event(4, tap));
assert.deepEqual(sent.splice(0), ['/input?tap=r']);
hit = null; down(staticPad, 5, tap); fire('pointerup', event(5, tap));
down(staticPad, 6, tap); fire('pointercancel', event(6, tap));
fire('pointerup', event(7, tap));
assert.deepEqual(sent.splice(0), []);

// Blur and a menu refresh release held state; late pointerup is harmless.
down(staticPad, 8, left); fire('blur', {}); fire('pointerup', event(8, left));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);
const dynamicLeft = button(dynamicPad, 'a', true);
down(dynamicPad, 9, dynamicLeft); context.releasePad(dynamicPad); fire('pointerup', event(9, dynamicLeft));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);

// Loss of pointer capture is another cancellation, not a tap.
down(staticPad, 10, left); staticPad.handlers.lostpointercapture(event(10, staticPad));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);

// Replacing one pad must not release a key still held by the other pad.
down(staticPad, 11, left); down(dynamicPad, 12, dynamicLeft);
context.releasePad(staticPad);
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1']);
context.releasePad(dynamicPad);
assert.deepEqual(sent.splice(0), ['/input?key=a&down=0']);

// Backgrounding a tab releases all active holds.
down(staticPad, 13, left);
document.hidden = true; fireDocument('visibilitychange');
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);

// A browser that refuses capture still releases via the window listener.
const originalCapture = staticPad.setPointerCapture;
staticPad.setPointerCapture = () => { throw new Error('capture unavailable'); };
down(staticPad, 17, left); down(staticPad, 17, left);
fire('pointerup', event(17, staticPad));
staticPad.setPointerCapture = originalCapture;
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);
// Look drag follows the initiating pointer only, including when a second
// finger touches the region. Cancels and lost capture must end the drag.
function lookEvent(id, x, y) { return {pointerId: id, clientX: x, clientY: y}; }
look.handlers.pointerdown(lookEvent(21, 10, 20));
look.handlers.pointerdown(lookEvent(22, 100, 100));
look.handlers.pointermove(lookEvent(22, 110, 110));
assert.deepEqual(sent.splice(0), []);
look.handlers.pointermove(lookEvent(21, 14, 17));
assert.deepEqual(sent.splice(0), ['/input?lookX=4&lookY=-3']);
fire('pointerup', lookEvent(22, 110, 110));
look.handlers.pointermove(lookEvent(21, 15, 19));
assert.deepEqual(sent.splice(0), ['/input?lookX=1&lookY=2']);
fire('pointercancel', lookEvent(21, 15, 19));
look.handlers.pointermove(lookEvent(21, 16, 20));
assert.deepEqual(sent.splice(0), []);
look.handlers.pointerdown(lookEvent(23, 1, 1));
look.handlers.lostpointercapture(lookEvent(23, 1, 1));
look.handlers.pointermove(lookEvent(23, 2, 2));
assert.deepEqual(sent.splice(0), []);
look.handlers.pointerdown(lookEvent(24, 1, 1));
fire('pointerup', lookEvent(24, 2, 2));
look.handlers.pointermove(lookEvent(24, 3, 3));
assert.deepEqual(sent.splice(0), []);
look.handlers.pointerdown(lookEvent(25, 1, 1));
fire('blur', {});
look.handlers.pointermove(lookEvent(25, 2, 2));
assert.deepEqual(sent.splice(0), []);
look.handlers.pointerdown(lookEvent(26, 1, 1));
document.hidden = true; fireDocument('visibilitychange');
look.handlers.pointermove(lookEvent(26, 2, 2));
assert.deepEqual(sent.splice(0), []);
const originalLookCapture = look.setPointerCapture;
look.setPointerCapture = () => { throw new Error('capture unavailable'); };
look.handlers.pointerdown(lookEvent(27, 1, 1));
look.handlers.pointermove(lookEvent(27, 3, 4));
fire('pointerup', lookEvent(27, 3, 4));
look.handlers.pointermove(lookEvent(27, 4, 5));
look.setPointerCapture = originalLookCapture;
assert.deepEqual(sent.splice(0), ['/input?lookX=2&lookY=3']);
document.hidden = false;
look.handlers.pointerdown(lookEvent(30, 4, 4));
down(staticPad, 31, left); fire('pointerup', event(31, left));
look.handlers.pointermove(lookEvent(30, 6, 7));
fire('pointerup', lookEvent(30, 6, 7));
assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0',
                               '/input?lookX=2&lookY=3']);

// Exercise showMenu itself: hiding a pad or replacing its HTML releases holds,
// but an unchanged polling response must not interrupt a held button.
async function testMenuTransitions() {
  const poll = async (menu) => {
    menuResponse = menu;
    context.showMenu();
    await new Promise(resolve => setImmediate(resolve));
  };
  const firstMenu = {title: 'Menu', holds: [['Left', 'a']], taps: []};
  down(staticPad, 14, left);
  await poll(firstMenu);
  assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);
  assert.equal(staticPad.style.display, 'none');
  assert.equal(dynamicPad.style.display, 'flex');
  assert.match(dynamicPad.innerHTML, /Left/);

  down(dynamicPad, 15, dynamicLeft);
  await poll(firstMenu);
  assert.deepEqual(sent.splice(0), ['/input?key=a&down=1']);
  await poll({title: 'Menu', holds: [['Other', 'd']], taps: []});
  assert.deepEqual(sent.splice(0), ['/input?key=a&down=0']);
  assert.match(dynamicPad.innerHTML, /Other/);
  fire('pointerup', event(15, dynamicLeft));
  assert.deepEqual(sent.splice(0), []);

  down(dynamicPad, 16, dynamicLeft);
  await poll(null);
  assert.deepEqual(sent.splice(0), ['/input?key=a&down=1', '/input?key=a&down=0']);
  assert.equal(dynamicPad.style.display, 'none');
  assert.equal(staticPad.style.display, 'flex');
  console.log('WebViewer pad tests passed (mock DOM)');
}
testMenuTransitions().catch(error => { console.error(error); process.exitCode = 1; });
