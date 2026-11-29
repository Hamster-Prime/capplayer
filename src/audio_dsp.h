#pragma once
// Portable, allocation-free per-frame operations. No dependence on Windows audio headers.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace capplayer::dsp {
struct Stereo { float l = 0, r = 0; };
inline float peak(Stereo s) { return std::max(std::abs(s.l), std::abs(s.r)); }
inline Stereo gain(Stereo s, float g) { return {s.l * g, s.r * g}; }
inline Stereo limit(Stereo s) { return gain(s, 1.f/std::max(1.f, peak(s))); }
inline int16_t pcm16(float v) {
    return static_cast<int16_t>(std::lrint(std::clamp(v, -1.f, 32767.f/32768.f)*32768.f));
}

// WAVEFORMATEXTENSIBLE order = ascending speaker bits. Center sent in-phase to
// both ears at -3 dB, LFE omitted. Never divide a lone center by channel count.
struct Matrix {
    std::array<Stereo,32> m{};
    unsigned n;
    Matrix(unsigned channels, uint32_t mask): n(std::min(channels,32u)) {
        constexpr float c=.70710678f;
        if(n == 1) { m[0]={1,1}; return; }
        if (!mask) {
            const uint32_t defaults[] = {0,4,3,7,0x33,0x37,0x3f,0x70f,0x63f};
            mask = n<9 ? defaults[n] : 0;
        }
        unsigned i=0;
        for(unsigned bit=0; bit<32 && i<n; ++bit) {
            if (!(mask&(1u<<bit))) continue;
            switch(bit) {
                case 0: m[i]={1,0};break;
                case 1: m[i]={0,1};break;
                case 2: m[i]={c,c};break;
                case 3: m[i]={0,0};break;
                case 4: case 6: case 9: case 12: case 15: m[i]={c,0};break;
                case 5: case 7: case 10: case 14: case 17: m[i]={0,c};break;
                default: m[i]={.5f,.5f};break;
            }
            ++i;
        }
        for(;i<n;++i) m[i]=i==0?Stereo{1,0}:i==1?Stereo{0,1}:Stereo{.5f,.5f};
    }
    Stereo downmix(const float* f) const {
        Stereo s;
        for(unsigned i=0;i<n;++i) { s.l+=m[i].l*f[i]; s.r+=m[i].r*f[i]; }
        return limit(s);
    }
};

struct Encoding {
    unsigned bytes = 0, validBits = 0;
    bool fp = false;
    float get(const uint8_t* p) const {
        if(fp) { float f; std::memcpy(&f,p,4); return std::isfinite(f)?std::clamp(f,-1.f,1.f):0.f; }
        if(bytes==1) return (int(*p)-128)/128.f;
        uint32_t v=0; for(unsigned i=0;i<bytes;++i) v |= uint32_t(p[i])<<(i*8);
        const int n=int(bytes*8);
        const int64_t signedV = (v & (1u<<(n-1))) ? int64_t(v)-(1LL<<n) : v;
        return float(double(signedV) / double(1LL<<(n-1)));
    }
    void put(uint8_t* p, float f) const {
        f=std::clamp(f,-1.f,1.f);
        if(fp) {std::memcpy(p,&f,4);return;}
        if(bytes==1){ *p=static_cast<uint8_t>(std::clamp(std::lround(128.f+128.f*f),0L,255L));return;}
        int64_t size=1LL<<(validBits-1);
        int64_t q=std::clamp<int64_t>(std::llround(double(f)*size),-size,size-1);
        uint32_t bits=uint32_t(q)<<(bytes*8-validBits);
        for(unsigned i=0;i<bytes;++i) p[i]=static_cast<uint8_t>(bits>>(i*8));
    }
};

// Monotonic source-frame positions; adaptive linear interpolation counters
// independent endpoint clocks. The only history retained is a bounded FIFO.
class MonitorQueue {
    std::vector<Stereo> samples;
    uint64_t tail=0, floor=0;
    double play=0, ratio, rate, cushion, previousHold=0;
    bool primed=false;
    Stereo at(double t) const {
        if(t<double(floor))return {};
        uint64_t base=uint64_t(t);
        auto a=samples[base%samples.size()],b=samples[(base+1)%samples.size()];
        float f=float(t-base);
        return {a.l+f*(b.l-a.l),a.r+f*(b.r-a.r)};
    }
public:
    MonitorQueue(unsigned inputRate,unsigned outputRate,double safetyFrames)
        : samples(inputRate*2u), ratio(double(inputRate)/outputRate), rate(inputRate),
          cushion(std::max(2.,safetyFrames)) {}
    void clear() { floor=tail; play=double(tail); primed=false; }
    void push(Stereo s) {
        samples[tail%samples.size()]=s; ++tail;
        if(tail-floor>samples.size())floor=tail-samples.size();
        if (play<double(floor)) { play=double(floor); primed=false; }
    }
    bool render(Stereo* dst, unsigned frames, int delayMs) {
        double hold=rate*std::clamp(delayMs,0,800)/1000.;
        double chunk=double(frames)*ratio;
        double have=double(tail)-play;
        double wanted=cushion+chunk;
        if(!primed) {
            if(have < wanted) {std::fill_n(dst,frames,Stereo{});return true;}
            play=double(tail)-wanted; have=wanted; primed=true;
        }
        // Hard recover after scheduling stalls instead of accumulating latency.
        if(have>wanted+std::max(rate*.040,2*cushion)) { play=double(tail)-wanted;have=wanted; }
        double step=ratio*(1+std::clamp((have-wanted)/(rate*2),-.003,.003));
        for(unsigned i=0;i<frames;++i) {
            uint64_t base=uint64_t(play);
            if(base+1>=tail) { std::fill_n(dst+i,frames-i,Stereo{});primed=false;return false; }
            // The clock servo follows live audio, not the user delay. Move
            // between taps in one endpoint period without re-priming the FIFO.
            dst[i]=at(play-hold);
            if(hold!=previousHold && i+1<frames){
                Stereo old=at(play-previousHold);float blend=(i+1.f)/frames;
                dst[i]={old.l+blend*(dst[i].l-old.l),old.r+blend*(dst[i].r-old.r)};
            }
            play+=step;
        }
        previousHold=hold;
        return true;
    }
};

class Dynamics {
    float power=.0324f, agc=1, comp=1, volume=0;
    float rmsC,up,down,release,ramp;
public:
    explicit Dynamics(unsigned rate) {
        auto coeff=[rate](double ms){return float(-std::expm1(-1000./(rate*ms)));};
        rmsC=coeff(120);up=coeff(1500);down=coeff(25);release=coeff(180);ramp=coeff(8);
    }
    Stereo process(Stereo s,float v,bool mute,bool leveling,bool night) {
        float p=(s.l*s.l+s.r*s.r)*.5f;
        power+=rmsC*(p-power);
        float wanted=1.f;
        if(leveling && power>.0001f) wanted=std::clamp(.16f/std::sqrt(power),.22f,1.8f);
        agc+=(wanted<agc?down:up)*(wanted-agc);
        s=gain(s,leveling?agc:1.f);
        // Linked peak compressor at -12 dBFS with 4:1 slope, fast attack;
        // sustained loud spots cannot pump left and right independently.
        float a=peak(s),w=night&&a>.25f ? (.25f + (a-.25f)*.25f)/a : 1.f;
        comp=w<comp?w:comp+release*(w-comp);
        volume+=ramp*((mute?0.f:v)-volume);
        return mute?Stereo{}:limit(gain(s,volume*(night?comp:1.f)));
    }
};
} // namespace capplayer::dsp
