// Clock and overload rules shared by the Win32 playout loop and replay tests.
// All times in milliseconds. Media timestamps and monotonic wall time are
// separate clocks: a USB callback arriving late must not reset optical phase.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace cap::detail {
inline bool usableFlowPair(double mediaDelta,double wallDelta,int target,double priorPeriod=0) {
    return target>0 && mediaDelta>1000./target*1.13 && mediaDelta<=100. &&
           wallDelta>=0. && wallDelta<150. &&
           (!priorPeriod || mediaDelta<=priorPeriod*1.72);
}
class FlowClock {
    double offset=0,lo=0,hi=0,lastShown=0,nominal=0;
    bool running=false;
    double desired(double wall) const { return wall+offset; }
public:
    void reset(){running=false;nominal=0;}
    double period() const {return nominal;}
    // A third real frame can arrive early. Keep the GPU's A/B pair until
    // the next output tick actually reaches B; don't skip the tail of A→B.
    bool mayAdvance(double wall) const {return !running || desired(wall)>=hi;}
    void pair(double a,double b,double arrival) {
        if(!running) {
            offset=a-arrival;lastShown=a;nominal=b-a;running=true;
        } else {
            // Follow slow clock drift but reject per-packet delivery jitter.
            offset+=std::clamp((a-desired(arrival))*.025,-.25,.25);
            nominal+=.08*((b-a)-nominal);
        }
        lo=a;hi=b;
    }
    double phase(double wall) {
        lastShown=std::clamp(std::max(lastShown,desired(wall)),lo,hi);
        return (lastShown-lo)/(hi-lo);
    }
};
// If even a single intermediate repeatedly takes an entire real-frame
// period to submit, building more pairs is strictly worse than passthrough.
// Ignore isolated stalls (shader warm-up, compositor) rather than flapping.
class FlowBudget {
    unsigned misses=0;
public:
    bool slow(double work,double sourcePeriod) {
        if(work>=sourcePeriod)++misses;
        else if(misses)--misses;
        return misses>=5;
    }
};
// MFVideoFormat_RGB32 is BGRX, not necessarily BGRA: the fourth byte is
// reserved. Some converters change it on every copy of a repeated HDMI frame.
inline bool sameBgrx(const uint8_t* a,const uint8_t* b,size_t bytes){
    if(!a||!b||bytes%4!=0)return false;
    const size_t step=std::max<size_t>(4,(bytes/512)&~size_t(3));
    for(size_t i=0;i<bytes;i+=step)
        if(std::memcmp(a+i,b+i,3)!=0)return false;
    if(!std::memcmp(a,b,bytes))return true;
    for(size_t i=0;i<bytes;i+=4)
        if(std::memcmp(a+i,b+i,3)!=0)return false;
    return true;
}
}
