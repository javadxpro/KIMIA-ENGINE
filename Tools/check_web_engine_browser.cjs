// Real browser smoke test for the actual KIMIA WebGL target, not the tiny probe.
// Usage: node Tools/check_web_engine_browser.cjs MODULES_DIR PAGE_URL [SCREENSHOT]
const path = require('node:path');
const assert = require('node:assert/strict');
const modules = path.resolve(process.argv[2] || 'build/wasm-browser');
const load = require('node:module').createRequire(path.join(modules, 'package.json'));
const {chromium: playwright} = load('playwright-core');
const chromium = load('@sparticuz/chromium').default;
const url = process.argv[3] || 'http://127.0.0.1:18086/kimia_webgl.html';
(async () => {
  await load('@sparticuz/chromium').inflate(path.join(modules, 'node_modules/@sparticuz/chromium/bin/al2023.tar.br'));
  process.env.LD_LIBRARY_PATH = '/tmp/al2023/lib';
  const browser = await playwright.launch({executablePath: await chromium.executablePath(),
    args: chromium.args.filter(x => x !== '--disable-web-security' && x !== '--allow-running-insecure-content'),
    headless: true});
  try {
    const page = await browser.newPage({viewport: {width: 640, height: 480}});
    const errors = [], messages = [], requests = [];
    page.on('pageerror', e => { errors.push(e.message); console.error('PAGE:', e.message); });
    page.on('console', m => { messages.push(m.text()); console.error('BROWSER:', m.text()); });
    page.on('request', r => requests.push(r.url()));
    await page.goto(url);
    await page.waitForFunction(() => typeof Module !== 'undefined' && Module._kimiaWebPlayerX &&
      document.querySelector('#overlay')?.classList.contains('hidden'), null, {timeout: 90000});
    await page.waitForFunction(() => document.querySelector('#game-status').textContent.includes('MA'), null, {timeout: 90000});
    const before = await page.evaluate(() => ({x: Module._kimiaWebPlayerX(), z: Module._kimiaWebPlayerZ()}));
    await page.evaluate(() => Module._kimiaWebMove(0.8, 0));
    await page.waitForFunction(x => Math.abs(Module._kimiaWebPlayerX() - x) > 0.05, before.x, {timeout: 30000});
    await page.evaluate(() => Module._kimiaWebMove(0, 0));
    const afterInput = await page.evaluate(() => ({x: Module._kimiaWebPlayerX(), z: Module._kimiaWebPlayerZ()}));
    // Cut all network, then require actual World player movement to continue.
    await page.context().setOffline(true);
    await page.evaluate(() => Module._kimiaWebMove(0, -0.8));
    await page.waitForFunction(z => Math.abs(Module._kimiaWebPlayerZ() - z) > 0.05, afterInput.z, {timeout: 30000});
    await page.evaluate(() => Module._kimiaWebMove(0, 0));
    const afterOffline = await page.evaluate(() => ({x: Module._kimiaWebPlayerX(), z: Module._kimiaWebPlayerZ(),
      status: document.querySelector('#game-status').textContent,
      webgl2: document.querySelector('canvas').getContext('webgl2') instanceof WebGL2RenderingContext}));
    await page.screenshot({path: process.argv[4] || 'build/web-engine-browser-proof.png'});
    assert.equal(afterOffline.webgl2, true);
    assert.deepEqual(errors, []);
    assert.ok(messages.some(m => m.includes('world loaded; WebGL2 renderer ready')));
    const origin = new URL(url).origin;
    assert.ok(requests.every(r => r.startsWith(origin + '/') || r.startsWith('data:') || r.startsWith('blob:')), 'unexpected remote dependency');
    assert.ok(!requests.some(r => /\/frame\.(jpg|png)|\/stats(?:\?|$)/.test(r)), 'streaming is not a client-side engine test');
    console.log(JSON.stringify({before, afterInput, afterOffline, requests, errors,
      ready: messages.filter(m => m.includes('[kimia]'))}, null, 2));
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exit(1); });
