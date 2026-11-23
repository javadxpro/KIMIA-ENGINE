// Run after Tools/build_wasm_probe.py; only Node is needed, no native game server.
const assert=require('node:assert/strict');
const fs=require('node:fs');
(async()=>{
 const bytes=fs.readFileSync(process.argv[2]||'build/wasm-portability-probe/probe.wasm');
 const module=await WebAssembly.compile(bytes);
 assert.deepEqual(WebAssembly.Module.imports(module),[],'probe must not require host/runtime imports');
 const {exports:api}=await WebAssembly.instantiate(module,{});
 api.reset();assert.equal(api.tick_count(),0);assert.equal(api.position_x(),0);
 for(let i=0;i<60;i++)api.step(1,0);
 assert.ok(Math.abs(api.position_x()-.5)<1e-12);assert.equal(api.position_y(),0);
 const first=api.position_x();api.reset();for(let i=0;i<60;i++)api.step(1,0);
 assert.equal(api.position_x(),first,'same input sequence must reproduce exact result');
 for(let i=0;i<600;i++)api.step(900,-900);
 assert.equal(api.position_x(),.9);assert.equal(api.position_y(),-.9);
 api.reset();assert.equal(api.position_x(),0);assert.equal(api.position_y(),0);
 console.log('PASS: real wasm32 module, no imports, fixed-step motion, exact replay, input clamp, bounds and reset');
})().catch(e=>{console.error(e);process.exit(1)});
