const path = require('node:path');
const assert = require('node:assert/strict');
// End-to-end check against a running published IFS game with a model loaded.
// Usage: node Tools/check_ifs_ai_browser.cjs MODULES_DIR URL
const modules = path.resolve(process.argv[2] || 'build/wasm-browser');
const url = process.argv[3] || 'http://127.0.0.1:8893/';
const load = require('node:module').createRequire(path.join(modules, 'package.json'));
const {chromium: playwright} = load('playwright-core');
const chromium = load('@sparticuz/chromium').default;
(async()=> {
  await load('@sparticuz/chromium').inflate(path.join(modules, 'node_modules/@sparticuz/chromium/bin/al2023.tar.br'));
  process.env.LD_LIBRARY_PATH='/tmp/al2023/lib';
  const browser = await playwright.launch({executablePath: await chromium.executablePath(), args:chromium.args.filter(x=>x!=='--disable-web-security'&&x!=='--allow-running-insecure-content'), headless:true});
  try {
    const page = await browser.newPage(); const errors=[]; page.on('pageerror',e=>errors.push(e.message));
    await page.goto(url, {waitUntil:'domcontentloaded'});
    await page.waitForSelector('#ai-control:not([hidden])');
    const mode=page.locator('#ai-mode');
    assert.equal(await mode.locator('option[value=neural]').isDisabled(), false);
    await mode.selectOption('code');
    await page.waitForFunction(()=>!document.querySelector('#ai-mode').disabled);
    assert.equal((await page.evaluate(async()=>await (await fetch('/api/game/ai')).json())).mode,'code');
    await mode.selectOption('neural');
    await page.waitForFunction(()=>!document.querySelector('#ai-mode').disabled);
    assert.equal((await page.evaluate(async()=>await (await fetch('/api/game/ai')).json())).mode,'neural');
    assert.equal(await page.evaluate(async()=> (await fetch('/api/game/ai/set?mode=code')).status),405);
    assert.equal((await page.evaluate(async()=>await (await fetch('/api/ai')).json())).error,'published game');
    // Hold a poll response that was sent before the selection changes, then
    // deliver its old state after the POST succeeds. It must not undo the UI.
    let releasePoll, pollArrived;
    const arrived = new Promise(resolve => { pollArrived = resolve; });
    const release = new Promise(resolve => { releasePoll = resolve; });
    await page.route('**/api/game/ai', async route => {
      pollArrived(); await release;
      await route.fulfill({status:200, contentType:'application/json',
        body:JSON.stringify({ok:true, mode:'neural', modelLoaded:true, network:false})});
    });
    await Promise.race([arrived, new Promise((_, reject) => setTimeout(() => reject(new Error('poll timeout')), 12000))]);
    await mode.selectOption('code');
    await page.waitForFunction(()=>!document.querySelector('#ai-mode').disabled);
    releasePoll();
    await page.waitForTimeout(300);
    assert.equal(await mode.inputValue(), 'code', 'stale poll must not override a newer choice');
    await page.unrouteAll({behavior:'wait'});
    assert.deepEqual(errors,[]); console.log('browser real IFS: code/neural, stale poll, 405 GET, editor API blocked, no page errors');
  } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exit(1)});
