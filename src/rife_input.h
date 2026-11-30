// CPU staging for the single-input rife_v2 graph [RGB(A), RGB(B), phase].
// Only the inference worker accesses this object. Captured frames are immutable.
#pragma once
#include "parallel_rows.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>

namespace cap::detail {
template<class Frame>
class RifeInput {
    using Ptr=std::shared_ptr<const Frame>;
    // Weak ownership avoids retaining two full-resolution captures while idle.
    // A freed frame's address can be recycled, but an expired weak key cannot
    // match the replacement. Equal PTS are likewise not a pair identity.
    std::weak_ptr<const Frame> previousA,previousB;
    std::vector<float> values;
    int paddedWidth=0,paddedHeight=0;
public:
    int width() const {return paddedWidth;}
    int height() const {return paddedHeight;}
    size_t size() const {return values.size();}
    float* data() {return values.data();}

    // Returns true only if the six colour planes were repacked.
    template<class CheckCancel>
    bool prepare(const Ptr& a,const Ptr& b,double phase,CheckCancel checkCancel) {
        checkCancel();
        if(!a || !b || a->width!=b->width || a->height!=b->height ||
           a->width<=0 || a->height<=0 || a->width>4096 || a->height>4096 ||
           !std::isfinite(phase) || phase<=0 || phase>=1)
            throw std::runtime_error("RIFE: invalid frame pair or phase");
        const int w=a->width,h=a->height,pw=(w+63)&~63,ph=(h+63)&~63;
        const size_t plane=size_t(pw)*ph,bytes=size_t(w)*h*4;
        if(plane>size_t(2048)*1152 || a->pixels.size()!=bytes || b->pixels.size()!=bytes)
            throw std::runtime_error("RIFE: frame exceeds the padded 2.36 MP budget or has invalid BGRA data");

        const bool repack=previousA.lock()!=a || previousB.lock()!=b;
        if(repack) {
            // A failed or interrupted write must never leave the prior key valid.
            previousA.reset();previousB.reset();
            values.resize(7*plane);
            float* out=values.data();
            parallelRows(ph,[&](int y0,int y1){
                for(int y=y0;y<y1;++y) {
                    checkCancel();
                    const size_t row=size_t(std::min(y,h-1))*w;
                    for(int x=0;x<pw;++x) {
                        const size_t i=size_t(y)*pw+x,s=4*(row+std::min(x,w-1));
                        for(int c=0;c<3;++c) {
                            out[plane*c+i]=a->pixels[s+2-c]*(1.f/255.f);
                            out[plane*(3+c)+i]=b->pixels[s+2-c]*(1.f/255.f);
                        }
                    }
                }
            });
            previousA=a;previousB=b;
            paddedWidth=pw;paddedHeight=ph;
        }
        // For all later phases of this pair, touch only the seventh plane.
        for(int y=0;y<ph;++y) {
            checkCancel();
            std::fill_n(values.data()+6*plane+size_t(y)*pw,pw,float(phase));
        }
        return repack;
    }
};
}
