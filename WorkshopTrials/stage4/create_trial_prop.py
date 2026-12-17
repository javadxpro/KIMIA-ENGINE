#!/usr/bin/env python3
"""Create a NON-FINAL textured rigid prop and a custom transform-motion spec."""
import json, math, struct, zlib
from pathlib import Path
base=Path(__file__).resolve().parent/'pipeline'
source=base/'original'
source.mkdir(parents=True,exist_ok=False)
w=h=256
raw=b''.join(b'\0'+b''.join(bytes((158+(x//8+y//8)%2*24,95+(x//8+y//8)%2*12,42)) for x in range(w)) for y in range(h))
def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
(source/'crate.png').write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
(source/'crate.mtl').write_text('newmtl trial_crate\nKd 1.0 1.0 1.0\nmap_Kd crate.png\n')
verts=[(-.4,0,-.4),(.4,0,-.4),(.4,.8,-.4),(-.4,.8,-.4),(-.4,0,.4),(.4,0,.4),(.4,.8,.4),(-.4,.8,.4)]
faces=[(1,4,3,2),(5,6,7,8),(1,5,8,4),(2,3,7,6),(1,2,6,5),(4,8,7,3)]
obj=['# NON-FINAL Y-up, .8m cube','mtllib crate.mtl','o crate']
obj += ['v %.3f %.3f %.3f'%v for v in verts]
obj+=['vt 0 0','vt 1 0','vt 1 1','vt 0 1','usemtl trial_crate']
obj+=['f '+' '.join(f'{v}/{i+1}' for i,v in enumerate(face)) for face in faces]
(source/'crate.obj').write_text('\n'.join(obj)+'\n')
(source/'move.json').write_text(json.dumps({'type':'experimental_custom_object_translation','duration':1.0,'axis':'X','keys':[[0,0],[0.5,0.5],[1,0]]},indent=2)+'\n')
print('created',source)
