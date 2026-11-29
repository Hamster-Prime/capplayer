// Synchronous render-stage benchmark. NOT glass-to-glass or capture latency.
// stdout: CSV of raw sample durations (ms); stderr: nearest-rank percentiles.
#include "../src/video_gpu.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
constexpr int inW=640,inH=360,outW=1280,outH=720,warm=24,n=120;
cap::Frame input(int offset) {
    cap::Frame f; f.width=inW; f.height=inH; f.pixels.resize(inW*inH*4);
    for(int y=0;y<inH;++y)for(int x=0;x<inW;++x){
        int u=x-offset;
        auto c=static_cast<uint8_t>(127+49*std::sin(.23*u+.137*y)+53*std::sin(.101*u-.211*y));
        size_t i=4*(x+inW*y);f.pixels[i]=f.pixels[i+1]=f.pixels[i+2]=c;f.pixels[i+3]=255;
    }
    return f;
}
}
int main(){
    HWND window=CreateWindowExW(0,L"STATIC",L"capplayer synchronous render test",WS_POPUP,
                                0,0,outW,outH,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)return 2;
    ShowWindow(window,SW_SHOWNA);int result=0;
    try {
        LARGE_INTEGER freq{};if(!QueryPerformanceFrequency(&freq))throw std::runtime_error("QPC unavailable");
        std::array<cap::Frame,16> inputs;
        for(int i=0;i<16;++i)inputs[i]=input(2*i);
        cap::detail::Gpu gpu(window);
        std::puts("mode,sample,ms");std::fflush(stdout);
        const char* names[]={"direct","edgenet","flowfuse","fsr1","native_direct","native_aa"};
        for(int mode=0;mode<6;++mode) {
            // Compare native AA to native 1:1, not to a scaled-up baseline.
            int width=mode<4?outW:inW,height=mode<4?outH:inH;
            SetWindowPos(window,nullptr,0,0,width,height,SWP_NOMOVE|SWP_NOZORDER);
            cap::VideoOptions opt;opt.sr=mode==1?2:mode==3?3:0;opt.targetFps=mode==2?120:0;
            opt.edgeAA=mode==5;
            auto name=names[mode];
            gpu.clearHistory();gpu.upload(inputs[0]);
            std::vector<double> samples;samples.reserve(n);
            for(int i=0;i<warm+n;++i){
                // Triangle wave of integer-pixel horizontal shifts; adjacent
                // real frames always differ by exactly two pixels.
                int k=(i+1)%30;if(k>15)k=30-k;
                cap::FramePtr copy;LARGE_INTEGER start{},end{};
                QueryPerformanceCounter(&start);
                gpu.upload(inputs[k]); // new pair invalidates the motion cache
                auto active=gpu.present(opt,{},mode==2?.5:1.,&copy);
                QueryPerformanceCounter(&end);
                if(!copy||copy->width!=width||copy->height!=height)throw std::runtime_error("readback missing");
                if(active.srActive!=bool(opt.sr)||active.edgeAAActive!=opt.edgeAA)
                    throw std::runtime_error("benchmark processing path mismatch");
                if(i>=warm){
                    auto ms=(end.QuadPart-start.QuadPart)*1000./freq.QuadPart;
                    samples.push_back(ms);std::printf("%s,%d,%.6f\n",name,i-warm+1,ms);
                }
            }
            std::fflush(stdout);std::sort(samples.begin(),samples.end());
            auto pct=[&](double p){return samples[static_cast<size_t>(std::ceil(p*n))-1];};
            std::fprintf(stderr,"%s: n=%d, warmup=%d, p50 %.3f ms, p95 %.3f ms\n",name,n,warm,pct(.5),pct(.95));
        }
    }catch(const std::exception& e){std::fprintf(stderr,"error: %s\n",e.what());result=1;}
    DestroyWindow(window);return result;
}
