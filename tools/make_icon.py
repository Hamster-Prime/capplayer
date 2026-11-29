"""Original code-native CapPlayer mark: an open display and input triangle.
Writes classic 32-bit DIB icon entries; no fonts or image dependencies.
"""
import math, struct
from pathlib import Path

def rounded(x,y,x1,y1,x2,y2,r):
    a=abs(x-(x2+x1)/2)-(x2-x1)/2+r;b=abs(y-(y2+y1)/2)-(y2-y1)/2+r
    return math.hypot(max(a,0),max(b,0))+min(max(a,b),0)<=r
def pixel(x,y):
    if not rounded(x,y,1,1,63,63,14):return (0,0,0,0)
    inside=rounded(x,y,10,16,54,46,5) and not rounded(x,y,13,19,51,43,3)
    triangle=(27<x<41 and abs(y-31)<(41-x)*.61)
    base=rounded(x,y,24,49,40,52,1.5)
    return (108,235,195,255) if inside or triangle or base else (20,31,43,255)
def dib(n):
    data=bytearray()
    for iy in reversed(range(n)):
        for ix in range(n):
            ss=[pixel(64*(ix+(i+.5)/3)/n,64*(iy+(j+.5)/3)/n) for i in range(3) for j in range(3)]
            a=sum(s[3]for s in ss)
            col=[round(sum(s[i]*s[3]for s in ss)/a) if a else 0 for i in (2,1,0)]
            data.extend(col+[round(a/9)])
    return struct.pack('<IiiHHIIiiII',40,n,n*2,1,32,0,len(data),0,0,0,0)+data+bytes(((n+31)//32)*4*n)
sizes=[16,24,32,48,64];out=bytearray(struct.pack('<HHH',0,1,len(sizes)));images=bytearray()
for n in sizes:
    b=dib(n);out.extend(struct.pack('<BBBBHHII',n,n,0,0,1,32,len(b),6+16*len(sizes)+len(images)));images.extend(b)
(Path(__file__).resolve().parents[1]/'packaging/capplayer.ico').write_bytes(out+images)
