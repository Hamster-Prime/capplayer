#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cap::detail {
struct Crop {
    int l=0,t=0,r=0,b=0;
};
inline bool similar(Crop a, Crop b) {
    return std::abs(a.l-b.l)<=2 && std::abs(a.r-b.r)<=2 &&
           std::abs(a.t-b.t)<=2 && std::abs(a.b-b.b)<=2;
}
// Refuse to learn borders from fades/blank frames. Require the active
// interior to contain multiple bright samples, and the margin to be nearly
// solid black across its entire width/height. Never remove >25% per edge.
inline bool detectCrop(const uint8_t* p,int w,int h,Crop& out) {
    if(!p || w<32 || h<32) return false;
    auto light=[&](int x,int y,int threshold){
        const auto a=p+4ull*(y*w+x);
        return std::max({a[0],a[1],a[2]})>threshold;
    };
    int count=0;
    for(int y=h/4;y<3*h/4;y+=std::max(1,h/32))
        for(int x=w/4;x<3*w/4;x+=std::max(1,w/32)) count+=light(x,y,35);
    if(count<18) return false;
    auto dark=[&](int line,bool col){
        int bright=0,n=0,extent=col?h:w;
        for(int i=0;i<extent;i+=std::max(1,extent/128)) {
            bright+=col?light(line,i,18):light(i,line,18); ++n;
        }
        return bright<=n/100;
    };
    auto margin=[&](bool col,bool reverse){
        int extent=col?w:h, d=0;
        while(d<=extent/4 && dark(reverse?extent-d-1:d,col)) ++d;
        return d<=extent/4 && d>=2 ? d:0;
    };
    out={margin(true,false),margin(false,false),margin(true,true),margin(false,true)};
    return true;
}
inline Crop clampCrop(Crop c,int w,int h) {
    c.l=std::clamp(c.l,0,w-1); c.t=std::clamp(c.t,0,h-1);
    c.r=std::clamp(c.r,0,w-c.l-1); c.b=std::clamp(c.b,0,h-c.t-1);
    return c;
}
struct View { double x,y,w,h; };
inline View layout(int vw,int vh,int iw,int ih,bool cover,bool integer,double pixelAspect=1.) {
    const double sx=double(vw)/(iw*pixelAspect), sy=double(vh)/ih;
    double s=cover?std::max(sx,sy):std::min(sx,sy);
    if(integer && s>=1) s=cover?std::ceil(s):std::floor(s);
    const double w=iw*pixelAspect*s,h=ih*s;
    return {(vw-w)*.5,(vh-h)*.5,w,h};
}
}
