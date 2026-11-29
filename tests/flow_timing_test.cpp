#include "../src/flow_timing.h"
#include "../src/flow_scene.h"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace cap::detail;

static void replay(double sourceHz,int target){
    const double step=1000./target, period=1000./sourceHz;
    const double jitter[]={0,-3,3,0,2,-2,1,-3,0,2,-1};
    auto arrival=[&](int n){return n*period+jitter[(n-1)%11];};
    FlowClock c;
    int newest=1,uploaded=1,generated=0;
    double last=-1,maxError=0,maxStepError=0;
    c.pair(0,period,arrival(1));
    for(int tick=0;tick<10000;tick++){
        double wall=arrival(1)+step*tick;
        while(arrival(newest+1)<=wall)++newest;
        if(newest>uploaded&&c.mayAdvance(wall)){
            assert(newest==uploaded+1); // no burst, no replay of stale pair
            c.pair(uploaded*period,newest*period,arrival(newest));uploaded=newest;
        }
        double t=c.phase(wall);
        assert(t>=0 && t<=1);
        if(t>.001&&t<.999)++generated;
        double position=(uploaded-1+t)*period;
        assert(position>=last);
        if(tick)maxStepError=std::max(maxStepError,std::abs(position-last-step));
        maxError=std::max(maxError,std::abs(position-step*tick));
        last=position;
    }
    assert(generated>2000);
    // A 6 ms callback jitter span must not translate to a 6 ms position
    // jump. Source and output clocks have rational and non-rational ratios.
    assert(maxStepError<3.4 && maxError<3.4);
    std::printf("%.3f -> %d Hz, 10000 ticks, max tick error %.3f ms\n",sourceHz,target,maxStepError);
}
int main(){
    replay(30,120);replay(30000./1001,144);replay(60,240);
    {
        constexpr int w=319,h=181;
        std::vector<uint8_t> leftRight(w*h*4),swap(w*h*4),flash(w*h*4),pan(w*h*4);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            int i=4*(y*w+x);
            // Both colours have the same original scene detector luma (B+2G+R)/4.
            auto paint=[](uint8_t* p,bool left){
                p[0]=left?212:20;p[1]=68;p[2]=left?20:212;
            };
            paint(leftRight.data()+i,x<w/2);paint(swap.data()+i,x>=w/2);
            paint(flash.data()+i,x<w/2 && !(y<h/4 && x<w/4));
            paint(pan.data()+i,(x+12)%w<w/2);
            leftRight[i+3]=78; // ignore even a whole frame of changed padding
        }
        assert(sceneCutBgrx(leftRight.data(),swap.data(),w,h));
        assert(!sceneCutBgrx(leftRight.data(),flash.data(),w,h));
        assert(!sceneCutBgrx(leftRight.data(),pan.data(),w,h));
        std::fill(pan.begin(),pan.end(),0);std::fill(flash.begin(),flash.end(),255);
        assert(sceneCutBgrx(pan.data(),flash.data(),w,h));
        assert(!sceneCutBgrx(flash.data(),flash.data(),w,h));
        assert(sceneCutBgrx(pan.data(),flash.data(),1,1));
    }
    // Duplicate HDMI fields whose RGB32 X bytes fluctuate still represent
    // a single real image. A genuine one-pixel motion is not deduplicated.
    std::vector<uint8_t> a(4000),b(4000);
    for(size_t i=3;i<b.size();i+=4)b[i]=147;
    assert(sameBgrx(a.data(),b.data(),a.size()));
    b[1241]=1;assert(!sameBgrx(a.data(),b.data(),a.size()));
    assert(usableFlowPair(33.36,28,120,33.));
    assert(!usableFlowPair(-1,17,120,17.));  // PTS rewind
    assert(!usableFlowPair(0,17,120,17.));   // broken camera clock
    assert(!usableFlowPair(34,200,120,34.)); // previous signal stalled
    assert(!usableFlowPair(33,33,120,16.7)); // missing 60 Hz frame
    assert(!usableFlowPair(16.6,16.6,60));   // no intermediate fits
    FlowClock clock;
    clock.pair(100,133,1042);
    assert(!clock.mayAdvance(1050)); // early C: do not evict A yet
    double aPhase=clock.phase(1052),screenshot=clock.phase(1052);
    assert(aPhase==screenshot);
    assert(clock.phase(1051)==aPhase);  // draw callback cannot rewind time
    assert(clock.phase(1242)==1);      // deadline missed: clamp, never extrapolate
    clock.reset();assert(clock.mayAdvance(1242));
    clock.pair(4,20,1300);assert(clock.phase(1300)==0); // new epoch
    FlowBudget budget;
    GeneratedPhases phases;
    assert(!phases.submit(0) && phases.submit(.25));
    assert(!phases.submit(.25) && !phases.submit(.125));
    assert(phases.submit(.75) && !phases.submit(1.));
    phases.newPair();assert(phases.submit(.25));
    assert(!budget.slow(300,16));assert(!budget.slow(1,16)); // shader warm-up
    for(int i=0;i<4;i++)assert(!budget.slow(21,16));
    assert(budget.slow(21,16));
    // Real timeline A--B lasts one 30 fps period. Displaying the 1/4 result
    // at a 3/4 deadline is an extra 1/2 period, even with a fast Present.
    constexpr double period=1000./30;
    RifePhaseLag lag;
    lag.observe(100,.75,.25,period);
    assert(std::abs(lag.value()-period*.5)<1e-6);
    lag.observe(100,.75,.75,period); // no time elapsed: no extra smoothing step
    assert(std::abs(lag.value()-period*.5)<1e-6);
    lag.observe(250,1.,1.,period);
    assert(std::abs(lag.value()-period*.5*std::exp(-1.))<1e-6);
    lag.reset();assert(lag.value()==0); // bypass/cut/target switch
    lag.observe(300,.25,.2502,period); // sub-tick acceptance tolerance: no negative delay
    assert(lag.value()==0);
    std::puts("flow timing: pass");
}
