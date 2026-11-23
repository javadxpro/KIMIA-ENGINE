const path=require('path');
const load=require('module').createRequire(path.resolve(process.argv[2]||'build/wasm-browser','package.json'));
const {chromium:playwright}=load('playwright-core');
const chromium=load('@sparticuz/chromium').default;
(async()=>{
 await load('@sparticuz/chromium').inflate(path.resolve(process.argv[2]||'build/wasm-browser','node_modules/@sparticuz/chromium/bin/al2023.tar.br'));
 process.env.LD_LIBRARY_PATH='/tmp/al2023/lib';
 const browser=await playwright.launch({executablePath:await chromium.executablePath(),args:[...chromium.args.filter(x=>x!=='--disable-web-security'&&x!=='--allow-running-insecure-content'),'--enable-unsafe-swiftshader'],headless:true});
 const page=await browser.newPage();const errors=[];const requests=[];
 page.on('pageerror',e=>errors.push(e.message));page.on('request',r=>requests.push(r.url()));
 await page.goto((process.argv[3]||'http://127.0.0.1:18085/'));await page.waitForFunction(()=>window.kimiaProbe||window.kimiaProbeError);
 if(await page.evaluate(()=>window.kimiaProbeError))throw new Error(await page.evaluate(()=>window.kimiaProbeError));
 const before=await page.evaluate(()=>window.kimiaProbe.api.position_x());
 await page.keyboard.down('ArrowRight');
 await page.waitForFunction(x=>window.kimiaProbe.api.position_x()>x+.1,before);
 await page.keyboard.up('ArrowRight');
 const result=await page.evaluate(()=>({x:window.kimiaProbe.api.position_x(),ticks:window.kimiaProbe.api.tick_count(),renderer:window.kimiaProbe.gl.getParameter(window.kimiaProbe.gl.RENDERER),webgl2:window.kimiaProbe.gl instanceof WebGL2RenderingContext}));
 // Disable network entirely; C++ simulation and rendering must keep running.
 await page.context().setOffline(true);
 const at=result.ticks;await page.waitForFunction(x=>window.kimiaProbe.api.tick_count()>x+10,at);
 result.offlineTicks=await page.evaluate(()=>window.kimiaProbe.api.tick_count());
 await page.screenshot({path:(process.argv[4]||'build/wasm-portability-probe/browser-proof.png')});
 if(errors.length)throw new Error(errors.join('\n'));
 if(requests.some(u=>!u.startsWith((process.argv[3]||'http://127.0.0.1:18085/'))))throw new Error('external request');
 console.log(JSON.stringify({result,requests,errors},null,2));await browser.close();
})().catch(e=>{console.error(e);process.exit(1)});
