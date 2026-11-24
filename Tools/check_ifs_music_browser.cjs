// End-to-end test of the native WebViewer against an assembled full IFS pack.
// Usage: node Tools/check_ifs_music_browser.cjs MODULES_DIR URL
const path = require('node:path');
const assert = require('node:assert/strict');
const modules = path.resolve(process.argv[2] || 'build/wasm-browser');
const load = require('node:module').createRequire(path.join(modules, 'package.json'));
const {chromium: playwright} = load('playwright-core');
const chromium = load('@sparticuz/chromium').default;
const url = process.argv[3] || 'http://127.0.0.1:18110/';
(async () => {
  await load('@sparticuz/chromium').inflate(path.join(modules, 'node_modules/@sparticuz/chromium/bin/al2023.tar.br'));
  process.env.LD_LIBRARY_PATH = '/tmp/al2023/lib';
  const browser = await playwright.launch({executablePath: await chromium.executablePath(),
    args: chromium.args.filter(x => x !== '--disable-web-security' && x !== '--allow-running-insecure-content'),
    headless: true});
  try {
    const page = await browser.newPage();
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.goto(url, {waitUntil: 'domcontentloaded'});
    await page.waitForSelector('#music-control:not([hidden])', {timeout: 30000});
    const tracks = await page.locator('#music-track option').allTextContents();
    assert.equal(tracks.length, 11, 'the full IFS music catalogue is available');
    await page.waitForFunction(() => !!window.kimiaMusic.getAttribute('src'));
    await page.click('#music-toggle');
    await page.waitForFunction(() => !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.1,
      null, {timeout: 30000});
    const first = await page.evaluate(() => ({src: window.kimiaMusic.currentSrc, time: window.kimiaMusic.currentTime}));
    await page.selectOption('#music-track', '1');
    await page.waitForFunction(() => window.kimiaMusic.currentSrc.endsWith('/music/1') &&
      !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.1, null, {timeout: 30000});
    // Simulate reaching the end to check that the actual audio element starts
    // the next registered MP3; this does not wait through a full song.
    await page.evaluate(() => window.kimiaMusic.dispatchEvent(new Event('ended')));
    await page.waitForFunction(() => window.kimiaMusic.currentSrc.endsWith('/music/2') &&
      !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.1, null, {timeout: 30000});
    // Every real file must decode and advance, not merely appear in a list.
    for (let i = 0; i < tracks.length; ++i) {
      await page.selectOption('#music-track', String(i));
      await page.waitForFunction(index => window.kimiaMusic.currentSrc.endsWith('/music/' + index) &&
        !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.05, i, {timeout: 30000});
    }
    await page.evaluate(() => window.kimiaMusic.dispatchEvent(new Event('ended')));
    await page.waitForFunction(() => window.kimiaMusic.currentSrc.endsWith('/music/0') &&
      !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.05, null, {timeout: 30000});
    await page.click('#music-toggle');
    assert.equal(await page.evaluate(() => window.kimiaMusic.paused), true);
    // Drive the same endpoint consumed by the page with deterministic phase
    // transitions. The world-to-phase mapping is tested separately in C++.
    const actualState = await (await page.request.get(new URL('/music/state', url).href)).json();
    assert.equal(actualState.groups.length, tracks.length);
    const groups = actualState.groups;
    for (const name of ['menu', 'first', 'second', 'overtime']) assert(groups.includes(name));
    let phase = 'menu';
    const auto = await browser.newPage();
    auto.on('pageerror', error => errors.push(error.message));
    await auto.route('**/music/state', route => route.fulfill({status: 200,
      contentType: 'application/json', body: JSON.stringify({phase, groups})}));
    await auto.goto(url, {waitUntil: 'domcontentloaded'});
    const waitGroup = async name => auto.waitForFunction(({groups, name}) =>
      groups[Number(document.getElementById('music-track').value)] === name &&
      !!window.kimiaMusic.getAttribute('src'), {groups, name}, {timeout: 30000});
    await waitGroup('menu');
    assert.equal(await auto.evaluate(() => window.kimiaMusic.paused), true);
    await auto.click('#music-toggle');
    await auto.waitForFunction(() => !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.05);
    phase = 'first'; await waitGroup('first');
    await auto.waitForFunction(() => !window.kimiaMusic.paused && window.kimiaMusic.currentTime > 0.05);
    const beforeEnd = Number(await auto.locator('#music-track').inputValue());
    await auto.evaluate(() => window.kimiaMusic.dispatchEvent(new Event('ended')));
    await waitGroup('first');
    assert.notEqual(Number(await auto.locator('#music-track').inputValue()), beforeEnd);
    phase = 'second'; await waitGroup('second');
    await auto.click('#music-toggle');
    phase = 'overtime'; await waitGroup('overtime');
    assert.equal(await auto.evaluate(() => window.kimiaMusic.paused), true);
    await auto.selectOption('#music-track', '0');
    assert.equal(await auto.locator('#music-mode').inputValue(), 'manual');
    phase = 'menu'; await auto.waitForTimeout(1500);
    assert.equal(await auto.locator('#music-track').inputValue(), '0');
    assert.equal(await auto.evaluate(() => window.kimiaMusic.paused), true);
    await auto.selectOption('#music-mode', 'auto'); await waitGroup('menu');
    phase = 'unavailable'; await auto.waitForTimeout(1500);
    await auto.click('#music-toggle');
    await auto.evaluate(() => window.kimiaMusic.dispatchEvent(new Event('ended')));
    await auto.waitForFunction(() => Number(document.getElementById('music-track').value) === 10);
    await auto.close();
    assert.deepEqual(errors, []);
    console.log(JSON.stringify({tracks, first, switchedTo: 1, simulatedEndAdvancedTo: 2,
      allTracksStarted: tracks.length, wrappedTo: 0, paused: true, autoPhasesTested: true, errors}, null, 2));
  } finally { await browser.close(); }
})().catch(error => { console.error(error); process.exit(1); });
