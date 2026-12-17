'use strict';
// Local/temporary preview helper; the proxy itself is NOT an authentication boundary.
const http = require('http');
const {spawn} = require('child_process');
const {randomBytes} = require('crypto');
const path = require('path');
const fs = require('fs');
const root = path.resolve(__dirname, '../..');
const binary = path.resolve(root, process.env.KIMIA_BINARY || 'build/bin/kimia_world');
const project = path.resolve(root, process.env.KIMIA_PROJECT || 'WorkshopTrials/architecture-sandbox/projects/my-design.kimia');
const port = Number(process.env.PORT || 3000), enginePort = Number(process.env.KIMIA_ENGINE_PORT || 8091);
if (!fs.existsSync(binary) || !fs.existsSync(project)) {
  console.error('Missing KIMIA_BINARY or KIMIA_PROJECT:', binary, project);
  process.exit(1);
}
const token = randomBytes(24).toString('hex');
const engine = spawn(binary, ['--bind','127.0.0.1','--port',String(enginePort),'--auth',token,'--world',project,'--width','960','--height','720','--fps','20'], {cwd:root, stdio:'inherit'});
let shuttingDown = false;
engine.on('error', err => { console.error('Could not start KIMIA:',err.message); process.exit(1); });
engine.on('exit', code => { if (!shuttingDown) { console.error('KIMIA stopped:',code); process.exit(1); } });
const server = http.createServer((req,res) => {
  const upstream = http.request({host:'127.0.0.1',port:enginePort,path:req.url==='/'?'/architecture':req.url,method:req.method,headers:{...req.headers,authorization:'Bearer '+token}}, response => {res.writeHead(response.statusCode,response.headers);response.pipe(res);});
  upstream.on('error',()=>{if(!res.headersSent)res.writeHead(503,{'content-type':'text/plain'});res.end('KIMIA is starting. Please retry shortly.');});
  req.pipe(upstream);
});
server.on('error', err => {console.error('Preview failed:', err.message); engine.kill('SIGTERM'); process.exitCode=1;});
server.listen(port,'0.0.0.0',()=>console.log(`Architecture preview on port ${port}; access to this preview grants project editing rights.`));
// Give only this preview an overview; do not alter the engine's general camera defaults.
let attempts = 0;
function initialCamera() {
  if (shuttingDown || attempts++ >= 100) return;
  const req = http.get({host:'127.0.0.1',port:enginePort,path:'/api/rack',headers:{authorization:'Bearer '+token,host:'127.0.0.1'}}, res => {
    res.resume();
    if (res.statusCode !== 200) { setTimeout(initialCamera,200); return; }
    const input = http.request({host:'127.0.0.1',port:enginePort,path:'/input?zoom=-4&lookX=3000&lookY=1000',method:'POST',headers:{authorization:'Bearer '+token,host:'127.0.0.1'}}, r=>r.resume());
    input.on('error', err=>console.error('Initial camera:',err.message)); input.end();
  });
  req.on('error',()=>setTimeout(initialCamera,200));
}
initialCamera();
function stop(){if(shuttingDown)return;shuttingDown=true;engine.kill('SIGTERM');server.close(()=>process.exit(0));}
process.on('SIGTERM',stop); process.on('SIGINT',stop);
