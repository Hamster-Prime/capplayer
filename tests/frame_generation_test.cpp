#include "frame_generation.h"
#include <cstdio>

#define CHECK(c) do { if(!(c)){std::fprintf(stderr,"frame generation check failed at %d\n",__LINE__);return 1;} } while(0)

int main(){
    using namespace veyra::engine;
    using B=FrameGenerationBackend;
    using namespace capplayer;
    // A legacy profile may still be syntactically valid for the vendored
    // engine. Loading it must close FG without discarding independent effects.
    for(auto backend:{B::Anr,B::Fsr,B::Fsr4,B::Rife}){
        EnhancementSettings s;s.frameGenerationBackend=backend;s.multiplier=2;
        s.sr=true;s.videoSrQuality=kVideoSrFsr;s.nr=true;
        CHECK(s.validate().empty());
        CHECK(normalizeFrameGeneration(s));
        CHECK(s.frameGenerationBackend==B::Dlss&&s.multiplier==1);
        CHECK(s.sr&&s.videoSrQuality==kVideoSrFsr&&s.nr);
        CHECK(!normalizeFrameGeneration(s));
    }
    for(auto backend:{B::Dlss,B::XeSS,B::AmdFrc,B::Vfg}){
        EnhancementSettings s;s.frameGenerationBackend=backend;s.multiplier=2;
        CHECK(!normalizeFrameGeneration(s));
        CHECK(s.frameGenerationBackend==backend&&s.multiplier==2);
    }
    // Even a runtime manifest advertising all historical providers cannot
    // restore a removed backend or select it as an unavailable-provider fallback.
    FrameGenerationAvailability all{true,true,true,true,true,true,true,true};
    for(auto backend:{B::Anr,B::Fsr,B::Fsr4,B::Rife})
        CHECK(supportedFrameGeneration(restoredFrameGeneration(backend,all)));
    FrameGenerationAvailability removedOnly{false,false,true,true,false,true,false,true};
    CHECK(restoredFrameGeneration(B::Fsr4,removedOnly)==B::Dlss);
    FrameGenerationAvailability amd;amd.amdFrc=true;amd.fsr=true;amd.fsr4=true;
    CHECK(restoredFrameGeneration(B::Dlss,amd)==B::AmdFrc);
    FrameGenerationAvailability intel;intel.xess=true;intel.fsr=true;
    CHECK(restoredFrameGeneration(B::Dlss,intel)==B::XeSS);
    CHECK(restoredFrameGeneration(B::Vfg,all)==B::Vfg);
    CHECK(restoredFrameGeneration(B::AmdFrc,{})==B::AmdFrc);
    puts("PASS: removed frame-generation profiles close safely, fallback stays supported, FSR SR remains independent");
}
