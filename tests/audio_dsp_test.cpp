#include "../src/audio_dsp.h"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace capplayer::dsp;
namespace {
void expect(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
bool near(double a,double b,double e=.0001){return std::abs(a-b)<=e;}

void matrix(){
    Matrix m(6,0x60f); // FL FR FC LFE SL SR
    float x[6]{};
    x[2]=.8f;auto y=m.downmix(x);
    expect(near(y.l,.8*.7071)&&near(y.r,y.l),"5.1 dialogue lost or unbalanced");
    x[2]=0;x[3]=1;expect(peak(m.downmix(x))==0,"unexpected LFE");
    x[3]=0;x[5]=.5f;y=m.downmix(x);expect(near(y.l,0)&&near(y.r,.5*.7071),"surround channel map");
    float quad[]={0,0,1,0};y=Matrix(4,0x33).downmix(quad);
    expect(near(y.l,.7071)&&y.r==0,"quad rear-left treated as center");
    float mono[]={-.75f};y=Matrix(1,4).downmix(mono);
    expect(y.l==-.75f&&y.r==-.75f,"mono routing");
    std::fill_n(x,6,.96f);y=m.downmix(x);expect(peak(y)<=1.000001f,"downmix overflow");
}

void encoding(){
    for (auto e:{Encoding{1,8,false},Encoding{2,16,false},Encoding{3,24,false},
                 Encoding{4,24,false},Encoding{4,32,false},Encoding{4,32,true}}){
        uint8_t bytes[8];
        for(float v:{-1.f,-.751f,0.f,.034f,.999f,1.f}) {
            std::fill_n(bytes,8,0xcc);e.put(bytes+1,v);
            float r=e.get(bytes+1);
            expect(near(r,v,2./double(1u<<(std::min(24u,e.validBits)-1))),"PCM encoding roundtrip");
            expect(bytes[0]==0xcc&&bytes[e.bytes+1]==0xcc,"PCM overwrite");
            if(e.bytes==4 && e.validBits==24)expect(bytes[1]==0,"24-valid-in-32 alignment");
        }
    }
    expect(pcm16(-1.f)==-32768 && pcm16(1.f)==32767,"recording PCM16 endpoints");
}
void hold(){
    MonitorQueue q(48000,48000,48);
    Stereo block[48];int tail=0;
    auto period=[&](int ms){
        for(int i=0;i<48;++i){++tail;q.push({float(tail),float(-tail)});}
        return q.render(block,48,ms);
    };
    for(int i=0;i<120;++i)period(0);
    float direct=tail-block[47].l;expect(near(direct,48,.08),"unexpected base delay");
    for(int i=0;i<120;++i)expect(period(50),"underrun during delay change");
    expect(near(tail-block[47].l,direct+2400,.1),"50ms hold not applied");
    expect(period(0),"underrun after bypass");expect(near(tail-block[47].l,direct,.1),"delay did not immediately fall on bypass");
    q.clear();period(0);expect(peak(block[0])==0,"old device playback after discontinuity");
}
void independentClocks(){
    // 44.1kHz USB chip skewed +150ppm against 48kHz speakers, one simulated hour.
    MonitorQueue q(44100,48000,441);
    Stereo b[480];uint64_t tail=0;double pos=0;
    for(int j=0;j<360000;++j){
        pos+=441*1.00015;
        while(tail<uint64_t(pos)){q.push({.25f,-.70f});++tail;}
        expect(q.render(b,480,0),"underflow with dissimilar endpoint clocks");
        if(j>10) expect(near(b[479].l,.25)&&near(b[1].r,-.70),"periodic silence during rendering");
    }
}
void dynamics(){
    Dynamics d(48000);Stereo out{};
    for(int i=0;i<48000;++i)out=d.process({1.f,-.5f},.5f,false,false,false);
    expect(near(out.l,.5,.004)&&near(out.r,-.25,.004),"monitor volume gain");
    out=d.process({1,-.5f},.5f,false,false,true);
    expect(out.l<.221 && near(out.r/out.l,-.5f),"night compressor peak protection / stereo linking");
    expect(peak(d.process({1,1},1,true,false,false))==0,"mute not immediate");
    Dynamics agc(48000);
    for(int i=0;i<5*48000;++i)out=agc.process({.8f,.8f},1.f,false,true,false);
    expect(out.l<.20&&out.l>.14,"loudness normalization");
}
}
int main(){
    try{matrix();encoding();hold();independentClocks();dynamics();
        std::cout<<"PASS: channel matrix, PCM types, monitor delay/bypass, 1h synthetic clocks, dynamics\n";}
    catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
