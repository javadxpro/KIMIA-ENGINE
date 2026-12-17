'use strict';
// Temporary single-shared-session preview, not an authentication boundary.
const http=require('node:http');
const {spawn}=require('node:child_process');
const {randomBytes}=require('node:crypto');
const path=require('node:path');
const fs=require('node:fs');
const root=path.resolve(__dirname,'../..');
const binary=path.resolve(root,process.env.KIMIA_BINARY||'.local/architecture/build/bin/kimia_world');
const world=path.resolve(root,process.env.KIMIA_GAME||'Worlds/battleground_prototype.kimia');
const port=Number(process.env.PORT||3005),enginePort=Number(process.env.KIMIA_ENGINE_PORT||8096);
if(!fs.existsSync(binary)||!fs.existsSync(world)){console.error('Game binary or world is missing');process.exit(1)}
const token=randomBytes(24).toString('hex');
const engine=spawn(binary,['--bind','127.0.0.1','--port',String(enginePort),'--auth',token,'--play',world,'--no-intro','--width','960','--height','720','--fps','20'],{cwd:root,stdio:'inherit'});
let stopping=false;
engine.on('error',err=>{console.error('Engine failed:',err.message);process.exit(1)});
engine.on('exit',code=>{if(!stopping){console.error('Engine stopped:',code);process.exit(1)}});
const gets=new Set(['/','/frame.jpg','/menu','/stats','/intro.mp4','/logo.png','/music/controller.js','/music/list','/music/state']);
const server=http.createServer((req,res)=>{
  const pathname=new URL(req.url,'http://local').pathname;
  if(!((req.method==='GET'&&gets.has(pathname))||(req.method==='POST'&&pathname==='/input'))){res.writeHead(404);res.end();return}
  const upstream=http.request({host:'127.0.0.1',port:enginePort,path:req.url,method:req.method,headers:{...req.headers,authorization:'Bearer '+token}},response=>{res.writeHead(response.statusCode,response.headers);response.pipe(res)});
  upstream.on('error',()=>{if(!res.headersSent)res.writeHead(503,{'content-type':'text/plain'});res.end('KIMIA is starting')});req.pipe(upstream);
});
server.on('error',err=>{console.error(err.message);engine.kill('SIGTERM');process.exitCode=1});
server.listen(port,'0.0.0.0',()=>console.log(`Battleground preview on port ${port}: everyone shares control; do not expose publicly.`));
function stop(){if(stopping)return;stopping=true;engine.kill('SIGTERM');server.close(()=>process.exit(0))}
process.on('SIGINT',stop);process.on('SIGTERM',stop);
