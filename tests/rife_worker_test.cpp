// Tests for the scheduler mailbox, independent of ONNX Runtime, Windows or GPU.
#include "rife_worker.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <vector>
using namespace std::chrono_literals;
struct F {int width=1,height=1;std::vector<int> pixels{0};};
using P=std::shared_ptr<const F>;
struct Fake {
    static inline std::atomic<int> jobs{0},release{0},created{0};
    static inline std::atomic<bool> fail{false};
    std::atomic<bool> cancelled{false};
    Fake(){++created;}
    void cancel() noexcept{cancelled=true;}
    P interpolate(const P&,const P& b,double phase){
        int no=++jobs;
        while(release<no&&!cancelled)std::this_thread::sleep_for(1ms);
        if(fail)throw std::runtime_error("model mismatch");
        auto f=std::make_shared<F>(*b);f->pixels[0]+=int(100*phase+.5);return f;
    }
};
template<class Fn> void until(Fn fn) {
    auto end=std::chrono::steady_clock::now()+3s;
    while(!fn()){assert(std::chrono::steady_clock::now()<end);std::this_thread::sleep_for(1ms);}
}
int main(){
    cap::detail::RifeWorker<Fake,P> worker;
    assert(Fake::created==0); // no runtime is touched when FG is off
    auto a=std::make_shared<F>(),b=std::make_shared<F>();b->pixels[0]=100;
    worker.enable(true);until([&]{return worker.state().ready;});
    worker.newPair();
    worker.request(a,b,.25);until([]{return Fake::jobs==1;});
    worker.request(a,b,.50);worker.request(a,b,.75); // queued .50 replaced
    Fake::release=1;until([]{return Fake::jobs==2;});
    double phase=-1;
    assert(!worker.latest(.20,phase));
    auto early=worker.latest(.30,phase);assert(early&&early->pixels[0]==125&&phase==.25);
    Fake::release=2;until([&]{auto f=worker.latest(.8,phase);return f&&f->pixels[0]==175;});
    assert(Fake::jobs==2);

    worker.request(a,b,.85);until([]{return Fake::jobs==3;});
    worker.newPair();worker.request(b,a,.1);Fake::release=3;
    until([]{return Fake::jobs==4;});
    assert(!worker.latest(1.,phase)); // in-flight output was from the old pair
    Fake::release=4;until([&]{auto f=worker.latest(.2,phase);return f&&f->pixels[0]==10;});

    worker.request(b,a,.5);until([]{return Fake::jobs==5;});
    worker.enable(false);worker.enable(true);until([&]{return worker.state().ready;});
    assert(Fake::created==2&&!worker.latest(1.,phase)); // cancellation generation
    Fake::fail=true;Fake::release=20;worker.newPair();worker.request(a,b,.4);
    until([&]{return !worker.state().error.empty();});assert(!worker.state().ready);
    worker.enable(true);assert(!worker.state().error.empty()); // no retry loop
    worker.enable(false);assert(worker.state().error.empty());
}
