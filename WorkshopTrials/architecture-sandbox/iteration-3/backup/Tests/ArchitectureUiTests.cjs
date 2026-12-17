'use strict';
// Integration smoke test against a disposable KIMIA project. Requires jsdom
// supplied separately (e.g. NODE_PATH=/tmp/ui-test/node_modules); never point
// ARCHITECTURE_TEST_URL at a project whose edits must be preserved.
const assert = require('node:assert/strict');
const {JSDOM, VirtualConsole} = require('jsdom');
const base = process.env.ARCHITECTURE_TEST_URL;
if (!base) throw Error('Set ARCHITECTURE_TEST_URL to a disposable test server');
(async () => {
  const response = await fetch(base+'/architecture'); assert.equal(response.status,200);
  const html = await response.text();
  const errors=[]; const consoleCapture=new VirtualConsole();
  consoleCapture.on('jsdomError', e=>errors.push(e.message));
  const dom = new JSDOM(html, {url:base+'/',runScripts:'dangerously',virtualConsole:consoleCapture,beforeParse(w){
    w.fetch=(url,options)=>fetch(new URL(url,base),options);
    w.structuredClone=structuredClone;
    w.confirm=()=>true; w.prompt=()=>null;
    w.setInterval=()=>0; // Real frames/timers are not required for the UI flow.
  }});
  const w=dom.window, document=w.document, view=document.getElementById('view');
  Object.defineProperty(view,'naturalWidth',{value:960});Object.defineProperty(view,'naturalHeight',{value:720});
  view.getBoundingClientRect=()=>({left:0,top:0,width:960,height:720});
  document.getElementById('viewport').getBoundingClientRect=()=>({left:0,top:0,width:960,height:720});
  const api=async (path,params={})=>{const r=await fetch(base+'/api/'+path+'?'+new URLSearchParams(params));const d=await r.json();assert.equal(d.ok,true,JSON.stringify(d));return d};
  await new Promise(r=>setTimeout(r,150));
  const initial=(await api('rack')).items.length;
  const click=async (x,y)=>w.onTap({clientX:x,clientY:y});
  w.shiftLevel(1); assert.equal(Number(document.getElementById('base').value),3.4); w.shiftLevel(-1);
  w.setTool('measure');await click(400,400);assert.equal(document.querySelectorAll('.point-marker').length,1);
  w.previewPointer({clientX:600,clientY:400});assert.match(document.getElementById('previewPath').getAttribute('d'),/^M .* L /);
  await click(600,400);
  assert.equal(document.getElementById('previewPath').getAttribute('d'),'');
  assert.match(document.getElementById('measureResult').textContent,/فاصله:/);assert.equal((await api('rack')).items.length,initial);
  w.setTool('opening');assert.equal(document.getElementById('openingSettings').hidden,false);
  await click(350,400);await click(650,400);let count=(await api('rack')).items.length;assert.equal(count,initial+3);
  w.setTool('curve');document.getElementById('segments').value='4';await click(350,400);await click(650,400);assert.equal(document.querySelectorAll('.point-marker').length,2);await click(500,300);
  count=(await api('rack')).items.length;assert.equal(count,initial+7);
  w.setTool('stairs');document.getElementById('steps').value='4';await click(350,400);await click(650,400);
  count=(await api('rack')).items.length;assert.equal(count,initial+11);
  const object=document.getElementById('objectName').textContent;
  assert.equal(document.getElementById('groupPanel').hidden,false);
  const before=(await api('dossier',{name:object})).dossier.position;
  document.getElementById('groupX').value='2'; await w.moveGroup();
  assert.equal((await api('dossier',{name:object})).dossier.position[0],before[0]+2);
  const extra=await api('object/duplicate',{name:object});
  await w.historyEdit(-1);assert.equal((await api('dossier',{name:object})).dossier.position[0],before[0]+2);
  assert.match(document.getElementById('notice').textContent,/اعضای گروه تغییر کرده/);
  await api('scrap',{name:extra.name});
  await w.historyEdit(-1);assert.equal((await api('dossier',{name:object})).dossier.position[0],before[0]);
  await w.historyEdit(1);assert.equal((await api('dossier',{name:object})).dossier.position[0],before[0]+2);
  // Inspector applies real PBR values and the existing per-edit undo/redo includes them.
  document.getElementById('roughness').value='0.25';document.getElementById('metallic').value='0.8';
  await w.applyEdit();let dossier=(await api('dossier',{name:object})).dossier;assert.equal(dossier.roughness,.25);assert.equal(dossier.metallic,.8);
  await w.historyEdit(-1);dossier=(await api('dossier',{name:object})).dossier;assert.equal(dossier.metallic,0);
  await w.historyEdit(1);dossier=(await api('dossier',{name:object})).dossier;assert.equal(dossier.metallic,.8);
  await w.deleteGroup();assert.equal((await api('rack')).items.length,initial+7);
  document.getElementById('search').value='definitely-no-such-object';w.renderTree();assert.match(document.getElementById('tree').textContent,/پیدا نشد/);
  w.setTool('curve');await click(400,400);document.dispatchEvent(new w.KeyboardEvent('keydown',{key:'Escape'}));assert.equal(document.querySelectorAll('.point-marker').length,0);
  assert.deepEqual(errors,[]);dom.window.close();console.log('Architecture UI integration passed: measure, opening, curve, stairs, material undo/redo, search, cancel.');
})().catch(e=>{console.error(e);process.exitCode=1});
