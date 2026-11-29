#include "../src/video_core.h"
#include <cmath>
#include <cstdio>
#include <vector>

using namespace cap::detail;
#define CHECK(expr) do{if(!(expr)){std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#expr);return 1;}}while(0)
int main(){
    int w=160,h=96;
    std::vector<uint8_t> image(w*h*4);
    Crop c;
    CHECK(!detectCrop(image.data(),w,h,c));
    for(int y=8;y<h-13;y++)for(int x=6;x<w-4;x++){
        auto p=&image[(y*w+x)*4];p[0]=85;p[1]=143;p[2]=240;
    }
    CHECK(detectCrop(image.data(),w,h,c));
    CHECK(c.l==6&&c.t==8&&c.r==4&&c.b==13);
    // Mild near-black codec noise is not content.
    for(size_t i=0;i<image.size();i+=4)image[i]=std::max(image[i],uint8_t(14));
    CHECK(detectCrop(image.data(),w,h,c)&&c.l==6&&c.b==13);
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
