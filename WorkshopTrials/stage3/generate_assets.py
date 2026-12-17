#!/usr/bin/env python3
"""Generate NON-FINAL procedural test fixtures; no Blender required."""
import json, math, random, struct, wave, zlib
from pathlib import Path

D = Path(__file__).resolve().parent / 'source'
D.mkdir(exist_ok=False)

def png(name, pixels, w=128, h=128):
    def chunk(tag, data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data)&0xffffffff)
    rows=b''.join(b'\0'+bytes(pixels(x,y)) for y in range(h) for x in []) if False else b''.join(
        b'\0'+b''.join(bytes(pixels(x,y)) for x in range(w)) for y in range(h))
    (D/name).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(rows,9))+chunk(b'IEND',b''))

random.seed(41)
noise=[[random.randrange(-13,14) for x in range(128)] for y in range(128)]
def street(x,y):
    stripe=(x in range(59,68) or y in range(59,68))
    n=noise[y][x]
    return tuple(max(0,min(255,v+n)) for v in ((180,175,155) if stripe else (74,75,73)))
def wall(x,y):
    n=noise[y][x]
    joint = y % 42 < 2 or (x+(21 if y//42%2 else 0))%64<2
    v=(75 if joint else 145)+n
    return (v,v, max(0,v-3))
png('street.png',street); png('concrete.png',wall)
(D/'materials.mtl').write_text('''newmtl white\nKd 0.88 0.88 0.84\nnewmtl dark\nKd 0.05 0.05 0.05\nnewmtl shirt\nKd 0.1 0.34 0.75\nnewmtl skin\nKd 0.65 0.38 0.25\nnewmtl street\nKd 1 1 1\nmap_Kd street.png\nnewmtl concrete\nKd 1 1 1\nmap_Kd concrete.png\n''')

class Mesh:
    def __init__(self,name): self.name=name; self.v=[]; self.faces=[]
    def point(self,p): self.v.append(p); return len(self.v)
    def box(self,c,s,mat):
        x,y,z=c; a,b,d=(v/2 for v in s)
        ids=[self.point((x+u*a,y+v*b,z+w*d)) for u,v,w in [(-1,-1,-1),(1,-1,-1),(1,1,-1),(-1,1,-1),(-1,-1,1),(1,-1,1),(1,1,1),(-1,1,1)]]
        for face in [(0,3,2,1),(4,5,6,7),(0,4,7,3),(1,2,6,5),(0,1,5,4),(3,7,6,2)]:
            self.faces.append((mat,[ids[i] for i in face]))
    def write(self):
        s=['# NON-FINAL KIMIA test fixture, Y-up meters','mtllib materials.mtl','o '+self.name]
        s += ['v %.6f %.6f %.6f'%p for p in self.v]
        # 4 UVs per quad; triangulator handles quads.
        s += ['vt 0 0','vt 1 0','vt 1 1','vt 0 1']
        prev=None
        for mat,ids in self.faces:
            if mat!=prev: s.append('usemtl '+mat); prev=mat
            s.append('f '+' '.join(str(i)+'/'+str(j%4+1) for j,i in enumerate(ids)))
        (D/(self.name+'.obj')).write_text('\n'.join(s)+'\n')

g=Mesh('goal'); g.box((-1.5,1,0),(.10,2,.10),'white'); g.box((1.5,1,0),(.10,2,.10),'white'); g.box((0,2,0),(3.1,.10,.10),'white'); g.write()
b=Mesh('ball'); N=20; M=10; ids=[]
for j in range(M+1):
    theta=math.pi*j/M; row=[]
    for i in range(N):
        phi=2*math.pi*i/N
        row.append(b.point((.11*math.sin(theta)*math.cos(phi),.11*math.cos(theta),.11*math.sin(theta)*math.sin(phi))))
    ids.append(row)
for j in range(M):
    for i in range(N):
        k=(i+1)%N
        if j==0: face=[ids[j][i],ids[j+1][k],ids[j+1][i]]
        elif j==M-1: face=[ids[j][i],ids[j][k],ids[j+1][i]]
        else: face=[ids[j][i],ids[j][k],ids[j+1][k],ids[j+1][i]]
        b.faces.append(('dark' if ((i//3+j//2)%4==0) else 'white', face))
b.write()
for frame,offset in [(0,0.0),(1,.18),(2,-.18)]:
    c=Mesh('character_frame'+str(frame)); c.box((0,1.17,0),(.42,.58,.22),'shirt'); c.box((0,1.65,0),(.27,.28,.25),'skin')
    c.box((-.16,.47,offset),(.16,.82,.18),'dark'); c.box((.16,.47,-offset),(.16,.82,.18),'dark')
    c.box((-.32,1.16,-offset/2),(.16,.60,.16),'skin'); c.box((.32,1.16,offset/2),(.16,.60,.16),'skin'); c.write()
f=Mesh('ground'); f.box((0,-.025,0),(4,.05,4),'street'); f.write()
w=Mesh('wall'); w.box((0,1,0),(3,2,.12),'concrete'); w.write()
with wave.open(str(D/'kick.wav'),'wb') as out:
    out.setparams((1,2,22050,0,'NONE','not compressed'))
    random.seed(1); samples=[]
    for i in range(int(22050*.22)):
        t=i/22050; v=(math.sin(2*math.pi*(90*t-120*t*t))*.65+random.uniform(-1,1)*.35)*math.exp(-t*24)
        samples.append(struct.pack('<h',int(max(-1,min(1,v))*26000)))
    out.writeframes(b''.join(samples))
(D/'character_frames.json').write_text(json.dumps({'kind':'frame-sequence-only-not-rig','fps':6,'files':['character_frame0.obj','character_frame1.obj','character_frame2.obj']},indent=2)+'\n')
print('Wrote procedural trial inputs to',D)
