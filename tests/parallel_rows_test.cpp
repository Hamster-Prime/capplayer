// RIFE CPU staging splits row loops across threads: every row exactly once,
// and a failure in any band (e.g. cancellation) must surface to the caller.
#include "parallel_rows.h"
#include "rife_input.h"
#include <atomic>
#include <cassert>
#include <memory>
#include <stdexcept>
#include <vector>

struct Frame {int width=0,height=0;std::vector<unsigned char> pixels;};

int main(){
    for(int rows:{0,1,31,32,33,1088,4096}){
        std::vector<std::atomic<int>> seen(size_t(rows>0?rows:1));
        cap::detail::parallelRows(rows,[&](int lo,int hi){
            assert(0<=lo&&lo<=hi&&hi<=rows);
            for(int y=lo;y<hi;++y)++seen[size_t(y)];
        });
        for(int y=0;y<rows;++y)assert(seen[size_t(y)]==1);
    }
    bool thrown=false;
    try{
        // The last band always exists, even with a single hardware thread.
        cap::detail::parallelRows(1000,[&](int,int hi){if(hi==1000)throw std::runtime_error("cancelled");});
    }catch(const std::runtime_error&){thrown=true;}
    assert(thrown);

    // Packed planes equal the straightforward single-threaded layout,
    // including the replicated padding to a multiple of 64.
    auto make=[](int w,int h,int seed){
        auto f=std::make_shared<Frame>();f->width=w;f->height=h;f->pixels.resize(size_t(w)*h*4);
        for(size_t i=0;i<f->pixels.size();++i)f->pixels[i]=(unsigned char)((i*7+seed)&255);
        return std::shared_ptr<const Frame>(f);
    };
    const int w=130,h=70;auto a=make(w,h,1),b=make(w,h,9);
    cap::detail::RifeInput<Frame> input;
    assert(input.prepare(a,b,.25,[]{}));
    const int pw=input.width(),ph=input.height();assert(pw==192&&ph==128);
    const size_t plane=size_t(pw)*ph;const float* v=input.data();
    for(int y=0;y<ph;++y)for(int x=0;x<pw;++x){
        const size_t i=size_t(y)*pw+x,s=4*(size_t(std::min(y,h-1))*w+std::min(x,w-1));
        for(int c=0;c<3;++c){
            assert(v[plane*c+i]==a->pixels[s+2-c]*(1.f/255.f));
            assert(v[plane*(3+c)+i]==b->pixels[s+2-c]*(1.f/255.f));
        }
        assert(v[plane*6+i]==.25f);
    }
    assert(!input.prepare(a,b,.5,[]{})&&input.data()[plane*6]==.5f); // same pair: phase plane only
    bool cancelled=false;
    try{input.prepare(b,a,.5,[]{throw std::runtime_error("cancelled");});}catch(const std::runtime_error&){cancelled=true;}
    assert(cancelled);
    assert(input.prepare(b,a,.5,[]{})); // an interrupted repack never leaves a stale key
    return 0;
}
