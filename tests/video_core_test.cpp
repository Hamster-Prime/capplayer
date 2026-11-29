#include "../src/video_core.h"
#include "../src/capture_mode.h"
#include <cmath>
#include <cstdio>
#include <vector>

using namespace cap::detail;
#define CHECK(expr) do{if(!(expr)){std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#expr);return 1;}}while(0)
int main(){
    // Same advertised HDMI geometry/cadence can be offered in several
    // native transports. Prefer progressive and finer chroma, not USB
    // enumeration order. An explicit native mode index still wins.
    using cap::Scan;
    const std::vector<cap::Mode> modes{
        {17,1920,1080,60.,L"NV12",Scan::Interlaced},
        {12,1920,1080,60.,L"NV12",Scan::Unknown},
        {11,1920,1080,60.,L"MJPG",Scan::Progressive},
        {9,1920,1080,59.94,L"NV12",Scan::Progressive},
        {8,1920,1080,59.94,L"YUY2",Scan::Progressive},
        {7,1920,1080,59.94,L"RGB32",Scan::Progressive},
        {6,1280,720,60.,L"RGB32",Scan::Progressive},
        {5,1920,1080,30.,L"RGB32",Scan::Progressive},
    };
    CHECK(selectMode(modes,-1)->index==7);
    CHECK(selectMode(modes,17)->index==17);
    CHECK(selectMode(modes,999)->index==7);
    CHECK(modeRank(modes[4])>modeRank(modes[3]));
    CHECK(modeRank(modes[3])>modeRank(modes[2]));
    CHECK(modeRank(modes[2])>modeRank(modes[1]));
    CHECK(modeRank(modes[2])>modeRank(modes[0]));
    std::vector<cap::Mode> empty;CHECK(selectMode(empty,-1)==empty.end());
    int w=160,h=96;
    std::vector<uint8_t> image(w*h*4);
    auto fill=[&](int l,int t,int r,int b,uint8_t video,uint8_t black=0){
        std::fill(image.begin(),image.end(),black);
        for(int y=t;y<h-b;++y)for(int x=l;x<w-r;++x){
            auto q=&image[(y*w+x)*4];q[0]=q[1]=q[2]=video;
        }
    };
    Crop c;
    CHECK(!detectCrop(image.data(),w,h,c)); // blank / uninformative
    fill(6,8,4,9,180,14);
    CHECK(detectCrop(image.data(),w,h,c));
    CHECK(c.l==6 && c.r==4 && c.t==8 && c.b==9); // modest offsets + codec noise
    for(int darkWidth:{20,40,80}) {
        fill(darkWidth,0,0,0,200);
        CHECK(detectCrop(image.data(),w,h,c) && !hasCrop(c));
        fill(0,0,darkWidth,0,200);
        CHECK(detectCrop(image.data(),w,h,c) && !hasCrop(c));
    }
    fill(22,0,2,0,120); // tiny opposite margin must not "validate" a dark scene
    CHECK(detectCrop(image.data(),w,h,c) && !hasCrop(c));

    AutoCrop crop;
    int64_t ms=0;
    auto feed=[&](int l,int t,int r,int b,int brightness,int step=200){
        fill(l,t,r,b,static_cast<uint8_t>(brightness),12);
        crop.observe(image.data(),ms);ms+=step;
    };
    auto calibrate=[&]{
        for(int i=0;i<8;++i){feed(6,8,6,8,100+(i%2)*70);if(hasCrop(crop.value()))return false;}
        feed(6,8,6,8,100);
        auto q=crop.value();return q.l==6 && q.r==6 && q.t==8 && q.b==8;
    };
    crop.configure(true,w,h);
    for(int i=0;i<16;++i)feed(24,0,0,0,130+(i%2)*80);
    CHECK(!hasCrop(crop.value())); // stable one-sided darkness
    for(int i=0;i<16;++i)feed(6,8,6,8,130+(i%2)*80);
    CHECK(!hasCrop(crop.value())); // already saw full frame: never follow scene cuts
    crop.configure(false,w,h);
    crop.configure(true,w,h);
    CHECK(calibrate());
    feed(0,0,0,0,0); // fade cannot move the locked aperture
    CHECK(crop.value().l==6 && crop.value().t==8);
    feed(0,8,0,8,180,1); // content inside pillarbox, real letterbox remains
    CHECK(!crop.value().l && !crop.value().r && crop.value().t==8 && crop.value().b==8);
    feed(0,0,0,0,140,1); // no debounce/dwell before returning content
    CHECK(!hasCrop(crop.value()));
    for(int i=0;i<16;++i)feed(6,8,6,8,130+(i%2)*80);
    CHECK(!hasCrop(crop.value())); // discarded axes cannot creep back
    crop.configure(false,w,h);
    crop.configure(true,w,h);
    for(int i=0;i<32;++i)feed(6,8,6,8,140);
    CHECK(!hasCrop(crop.value())); // static splash looks like a box but isn't evidence
    crop.configure(false,w,h);
    crop.configure(true,w,h);
    CHECK(calibrate());
    feed(6,0,6,0,140,1);
    CHECK(crop.value().l==6 && crop.value().r==6 && !crop.value().t && !crop.value().b);
    crop.configure(true,2*w,2*h);
    CHECK(!hasCrop(crop.value())); // a new native input mode can't inherit old margins
    c=clampCrop({900,900,900,900},160,96);
    CHECK(c.l+c.r<160&&c.t+c.b<96);
    auto a=layout(1600,900,1280,720,true,false);
    CHECK(a.x==0&&a.y==0&&a.w==1600&&a.h==900);
    auto b=layout(1024,768,1920,1080,true,false);
    CHECK(b.x<0&&b.y==0&&std::abs(b.w/b.h-16./9)<1e-10);
    auto d=layout(1920,1080,720,400,false,true);
    CHECK(d.w==1440&&d.h==800&&d.x==240&&d.y==140);
    auto e=layout(960,720,720,480,false,false,8./9);
    CHECK(e.x==0&&e.y==0&&e.w==960&&e.h==720);
    std::puts("video_core: pass");
}
