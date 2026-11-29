#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cap::detail {
struct Crop {
    int l=0,t=0,r=0,b=0;
};
inline bool hasCrop(Crop c) { return c.l||c.t||c.r||c.b; }
inline bool similar(Crop a, Crop b) {
    return bool(a.l)==bool(b.l) && bool(a.t)==bool(b.t) &&
           std::abs(a.l-b.l)<=2 && std::abs(a.r-b.r)<=2 &&
           std::abs(a.t-b.t)<=2 && std::abs(a.b-b.b)<=2;
}
inline const uint8_t* pixel(const uint8_t* p,int w,int x,int y) {
    return p+4ull*(y*w+x);
}
inline bool light(const uint8_t* p,int threshold) {
    return std::max({p[0],p[1],p[2]})>threshold;
}
// Refuse to learn borders from fades/blank frames. Require the active
// interior to contain multiple bright samples, and the margin to be nearly
// solid black across its entire width/height. Never remove >25% per edge.
inline bool detectCrop(const uint8_t* p,int w,int h,Crop& out) {
    if(!p || w<32 || h<32) return false;
    int count=0;
    for(int y=h/4;y<3*h/4;y+=std::max(1,h/32))
        for(int x=w/4;x<3*w/4;x+=std::max(1,w/32)) count+=light(pixel(p,w,x,y),35);
    if(count<18) return false;
    auto dark=[&](int line,bool col){
        int bright=0,n=0,extent=col?h:w;
        for(int i=0;i<extent;i+=std::max(1,extent/128)) {
            bright+=light(col?pixel(p,w,line,i):pixel(p,w,i,line),18); ++n;
        }
        return bright<=n/100;
    };
    auto margin=[&](bool col,bool reverse){
        int extent=col?w:h, d=0;
        while(d<=extent/4 && dark(reverse?extent-d-1:d,col)) ++d;
        return d<=extent/4 && d>=2 ? d:0;
    };
    // A real letterbox/pillarbox is present on both opposing edges.  A
    // single dark side is commonly valid picture content (for example a
    // dark game scene with a bright HUD on the other side), so never treat
    // one-sided darkness as a capture border.  This prevents the viewport
    // from jumping whenever the scene changes.
    const int l=margin(true,false), r=margin(true,true);
    const int t=margin(false,false), b=margin(false,true);
    auto paired=[&](bool col,int lo,int hi) {
        if(!lo||!hi||std::abs(lo-hi)>std::max(2,std::min(lo,hi)/12))return false;
        // Reject empty scenes with just a floating object or a few specks:
        // look for a substantial transition to active video at BOTH borders.
        int extent=col?h:w,depth=col?w:h;
        for(int side:{0,1}) {
            int line=side?depth-hi-1:lo,bright=0,n=0;
            for(int i=extent/8;i<extent*7/8;i+=std::max(1,extent/96)){
                bright+=light(col?pixel(p,w,line,i):pixel(p,w,i,line),32);++n;
            }
            if(bright*3<n)return false;
        }
        return true;
    };
    const bool horizontal=paired(true,l,r), vertical=paired(false,t,b);
    out={horizontal?l:0,vertical?t:0,horizontal?r:0,vertical?b:0};
    // True = informative frame (including full frame with zero borders).
    return true;
}

// One calibration per signal/enable, NOT a continuously tracking zoom.
// Learn a single fixed aperture from consistent samples over time. Once
// locked, each axis can only open up; it never tightens on darker scenes.
class AutoCrop {
    int width_=0,height_=0,samples_=0;
    int64_t first_=-1,next_=0;
    bool locked_=false,variation_=false;
    Crop active_{},candidate_{};
    std::array<int,48> reference_{};

    bool litMargin(const uint8_t* p,bool col,int lo,int hi) const {
        int extent=col?height_:width_, depth=col?width_:height_;
        for(int side:{0,1}){
            int d=side?hi:lo;
            // Probe both boundaries and multiple depths, including the
            // innermost hidden scanline. No whole-frame scan on the hot path.
            for(int k=0;k<5;++k){
                int line=k*(d-1)/4;
                if(side)line=depth-1-line;
                for(int i=0;i<extent;i+=std::max(1,extent/96))
                    if(light(col?pixel(p,width_,line,i):pixel(p,width_,i,line),24))return true;
            }
        }
        return false;
    }
public:
    Crop value() const { return active_; }
    void configure(bool enabled,int w,int h) {
        if(!enabled){if(width_)*this=AutoCrop{};return;}
        if(w==width_&&h==height_)return;
        *this=AutoCrop{}; width_=w;height_=h;
    }
    void observe(const uint8_t* p,int64_t nowMs) {
        if(!p||width_<32||height_<32)return;
        if(locked_){
            if(active_.l && litMargin(p,true,active_.l,active_.r))active_.l=active_.r=0;
            if(active_.t && litMargin(p,false,active_.t,active_.b))active_.t=active_.b=0;
            return;
        }
        if(nowMs<next_)return;
        next_=nowMs+200;
        Crop current;
        if(!detectCrop(p,width_,height_,current)){samples_=0;return;}
        if(first_<0)first_=nowMs;
        // Any observed full frame is strong evidence to preserve the whole
        // image. Don't start zooming during later cutscenes; let the user
        // explicitly re-enable calibration if the source really changed.
        if(!hasCrop(current) || nowMs-first_>5000){locked_=true;return;}
        std::array<int,48> grid{};
        int changed=0;
        for(int y=0;y<6;++y)for(int x=0;x<8;++x){
            auto q=pixel(p,width_,(2*x+1)*width_/16,(2*y+1)*height_/12);
            int n=y*8+x;grid[n]=(q[0]+2*q[1]+q[2])/4;
            if(std::abs(grid[n]-reference_[n])>12)++changed;
        }
        if(!samples_ || !similar(current,candidate_)){
            candidate_=current;samples_=1;reference_=grid;variation_=false;return;
        }
        // If an edge drifts by a pixel or two, keep only the minimum
        // confirmed width. Do not crop a static black menu/splash screen.
        candidate_.l=std::min(candidate_.l,current.l);candidate_.r=std::min(candidate_.r,current.r);
        candidate_.t=std::min(candidate_.t,current.t);candidate_.b=std::min(candidate_.b,current.b);
        variation_|=changed>=2;
        if(++samples_>=9 && variation_){active_=candidate_;locked_=true;}
    }
};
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
