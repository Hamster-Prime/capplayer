"""Reference images using bundled weights on an original synthetic edge chart.
These are model diagnostics, NOT screenshots of Windows, a Switch or a GPU.
"""
import json
import argparse
import math
from pathlib import Path
import re
import struct
import zlib

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'docs/synthetic'
W,H=432,160
GLYPHS=[
 ['1111','1000','1110','1000','1000','1111'],
 ['1110','1001','1001','1001','1001','1110'],
 ['0111','1000','1000','1011','1001','0111'],
 ['1111','1000','1110','1000','1000','1111'],
]
ink=(.91,.94,.95)
def truth(x,y):
    bg=(.10+y/H*.045,.14+y/H*.035,.19+y/H*.024)
    xx,yy=x-37,y-40
    if 0<=xx<4*44 and 0<=yy<48:
        gx=int(xx%44/8);gy=int(yy/8)
        if gx<4 and GLYPHS[int(xx/44)][gy][gx]=='1':return ink
    # fine companion rules, a diagonal and circular gauge
    if 37<x<193 and 111<y<114:return (.44,.81,.76)
    rr=math.hypot(x-283,y-80)
    if 37<rr<41 or 14<rr<16:return ink
    if 319<x<396 and abs(y-(.68*x-159))<1.3:return (.44,.81,.76)
    if 352<x<396 and int(x/4)%2==0 and 90<y<115:return ink
    return bg
def rgbavg(samples):
    return tuple(sum(p[k] for p in samples)/len(samples) for k in range(3))
def lum(c):
    return .2126*c[0]+.7152*c[1]+.0722*c[2]
def index(w,h,x,y):
    return max(0,min(w-1,x))+w*max(0,min(h-1,y))
def png(path,img,w,h):
    def chunk(t,data):
        return struct.pack('!I',len(data))+t+data+struct.pack('!I',zlib.crc32(t+data)&0xffffffff)
    body=b''.join(b'\0'+bytes(int(max(0,min(1,v))*255+.5) for c in img[i:i+w] for v in c)
                  for i in range(0,len(img),w))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',w,h,8,2,0,0,0))
                     +chunk(b'IDAT',zlib.compress(body,9))+chunk(b'IEND',b''))
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--ppm',type=Path,help='also export the same quantized RGB8 input for the D3D11 test')
    ppm_path=parser.parse_args().ppm
    hi=[rgbavg([truth(x+dx,y+dy) for dx in (.125,.375,.625,.875) for dy in (.125,.375,.625,.875)])
        for y in range(H) for x in range(W)]
    w,h=W//2,H//2
    lo=[rgbavg([hi[(2*y+dy)*W+2*x+dx] for dy in range(2) for dx in range(2)]) for y in range(h) for x in range(w)]
    weights=[list(map(float,m.split(','))) for m in re.findall(r'o\+=.*?\*float4\((.*?)\);',
              (ROOT/'shaders/weights.inl').read_text())]
    assert len(weights)==32
    residuals=[]
    for y in range(h):
        for x in range(w):
            v=[lum(lo[index(w,h,x+dx,y+dy)]) for dy in (-1,0,1) for dx in (-1,0,1)]
            hidden=[max(0,s*(v[i]-v[4])-b) for i in (0,1,2,3,5,6,7,8) for s in (-1,1) for b in (0,.12)]
            residuals.append([max(-.35,min(.35,sum(x*ww[j] for x,ww in zip(hidden,weights)))) for j in range(4)])
    off=[];on=[]
    for y in range(H):
        for x in range(W):
            px=(x+.5)/2-.5;py=(y+.5)/2-.5
            u,v=math.floor(px),math.floor(py);fx,fy=px-u,py-v
            samples=[lo[index(w,h,u+dx,v+dy)] for dy in range(2) for dx in range(2)]
            base=tuple(sum(cc[j]*p for cc,p in zip(samples,((1-fx)*(1-fy),fx*(1-fy),(1-fx)*fy,fx*fy))) for j in range(3))
            residual=residuals[x//2+w*(y//2)][(x&1)+2*(y&1)]
            off.append(base);on.append(tuple(max(0,min(1,c+residual)) for c in base))
    OUT.mkdir(parents=True,exist_ok=True)
    png(OUT/'chart-native.png',lo,w,h)
    if ppm_path:
        ppm_path.write_bytes(f'P6\n{w} {h}\n255\n'.encode()+
                             bytes(int(max(0,min(1,c))*255+.5) for pixel in lo for c in pixel))
    png(OUT/'chart-off.png',off,W,H)
    png(OUT/'chart-edgenet.png',on,W,H)
    png(OUT/'chart-target.png',hi,W,H)
    def psnr(v):
        return -10*math.log10(sum((lum(a)-lum(b))**2 for a,b in zip(hi,v))/len(hi))
    values={'type':'synthetic reference only','reference_size':[W,H],
            'bilinear_luma_psnr_db':round(psnr(off),3),'edgenet_luma_psnr_db':round(psnr(on),3)}
    (OUT/'chart-errors.json').write_text(json.dumps(values,indent=2)+'\n')
    print(values)
if __name__=='__main__':main()
