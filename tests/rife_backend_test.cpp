// Build for Windows x64. The default negative test needs a clean program folder;
// --model is an explicitly opted-in real ONNX Runtime/DirectML integration test.
#include "rife_backend.h"
#include "rife_model.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using cap::Frame;
using cap::detail::RifeBackend;
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
template<class Fn>
void rejects(Fn fn, const char* expected) {
    try { fn(); }
    catch (const std::exception& e) {
        if (std::string(e.what()).find(expected) == std::string::npos) throw;
        std::cout << "expected diagnostic: " << e.what() << '\n';
        return;
    }
    throw std::runtime_error(std::string("expected rejection: ") + expected);
}
Frame chart(bool moving, int shift) {
    // Nonaligned dimensions exercise edge extension and cropping. Distinct B/R
    // values and an ignored transparent alpha exercise BGRA <-> RGB conversion.
    Frame f;
    f.width = 97; f.height = 67; f.pixelAspect = 4.0/3.0;
    f.pixels.resize(size_t(f.width)*f.height*4);
    for(int y=0;y<f.height;++y) for(int x=0;x<f.width;++x) {
        const bool box = moving && x >= 21+shift && x < 53+shift && y>=17 && y<51;
        const auto i = size_t(y*f.width+x)*4;
        f.pixels[i] = box ? 238 : 31;
        f.pixels[i+1] = box ? 65+((x-shift+y)%6)*12 : 115;
        f.pixels[i+2] = box ? 52 : 203;
        f.pixels[i+3] = 0;
    }
    return f;
}
void corruptModel() {
    wchar_t dir[MAX_PATH]{}, path[MAX_PATH]{};
    auto n=GetTempPathW(MAX_PATH,dir);
    require(n && n<MAX_PATH && GetTempFileNameW(dir,L"cpf",0,path),"could not reserve temporary file");
    struct Cleanup { const wchar_t* path; ~Cleanup(){DeleteFileW(path);} } cleanup{path};
    std::ofstream bad(std::filesystem::path(path),std::ios::binary|std::ios::trunc);
    bad.seekp(22748049-1);bad.put('X');bad.close();
    require(bad.good(),"could not write same-sized incompatible model");
    rejects([&]{cap::detail::readRifeModel(path);},"model SHA-256 mismatch");
}
void model() {
    using clock = std::chrono::steady_clock;
    const auto t0=clock::now();
    RifeBackend backend;
    require(backend.available(),"backend not ready");
    auto a=std::make_shared<Frame>(chart(false,0)),b=std::make_shared<Frame>(*a);
    a->timestamp=1000; b->timestamp=5000;
    rejects([&]{backend.interpolate(a,b,std::numeric_limits<double>::quiet_NaN());},"invalid frame pair");
    b->pixels.pop_back();
    rejects([&]{backend.interpolate(a,b,.5);},"invalid BGRA data");
    b->pixels.push_back(0);
    const auto t1=clock::now();
    auto solid=backend.interpolate(a,b,.5);
    require(solid && solid->width==a->width && solid->height==a->height &&
        solid->pixelAspect==a->pixelAspect && solid->pixels.size()==a->pixels.size() &&
        solid->timestamp==3000, "bad cropped frame/metadata");
    for(size_t i=0;i<solid->pixels.size();i+=4) {
        for(int c=0;c<3;++c)
            require(std::abs(int(solid->pixels[i+c])-int(a->pixels[i+c]))<=4,
                    "constant-color RGB not preserved including border");
        require(solid->pixels[i+3]==255,"bad alpha");
    }
    a=std::make_shared<Frame>(chart(true,0)); b=std::make_shared<Frame>(chart(true,8));
    a->timestamp=1000;b->timestamp=5000;
    const auto t2=clock::now();
    auto first=backend.interpolate(a,b,.25),second=backend.interpolate(a,b,.75);
    require(first && second && first->timestamp==2000 && second->timestamp==4000 &&
        first->pixels.size()==a->pixels.size() && second->pixels.size()==a->pixels.size(),
        "bad two-phase result");
    size_t changed=0;
    for(size_t i=0;i<first->pixels.size();i+=4)
        if(std::abs(int(first->pixels[i])-int(second->pixels[i]))>1) ++changed;
    require(changed>20,"different phases of moving chart produced indistinguishable images");
    const auto t3=clock::now();
    backend.cancel(); backend.cancel();
    require(!backend.available(),"cancel flag not sticky");
    rejects([&]{backend.interpolate(a,b,.5);},"cancelled");
    auto ms=[](clock::duration d){return std::chrono::duration<double,std::milli>(d).count();};
    std::cout<<"DirectML test passed: 97x67, padded 128x128; setup "<<ms(t1-t0)
             <<" ms, first run "<<ms(t2-t1)<<" ms, two motion phases "<<ms(t3-t2)
             <<" ms, changed "<<changed<<" pixels. Not an end-to-end benchmark.\n";
}
}
int main(int argc,char** argv) {
    try {
        if(argc==1 || (argc==2 && std::string(argv[1])=="--missing")) {
            // Do not silently skip if --missing is accidentally executed in a
            // real installed model directory, or mask unrelated load failures.
            rejects([]{RifeBackend backend;},"place rife_v2/rife_v4.26.onnx");
            return 0;
        }
        if(argc==2 && std::string(argv[1])=="--corrupt") {corruptModel();return 0;}
        if(argc==3 && std::string(argv[1])=="--check-weights") {
            cap::detail::readRifeModel(std::filesystem::u8path(argv[2]));
            std::cout<<"Pinned RIFE weights verified; no inference run.\n";return 0;
        }
        if(argc==2 && std::string(argv[1])=="--model") {model();return 0;}
        std::cerr << "Usage: rife_backend_test [--missing|--corrupt|--check-weights path|--model]\n";
        return 2;
    } catch(const std::exception& e) {
        std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;
    }
}
