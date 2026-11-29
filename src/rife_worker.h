// Single-slot async inference mailbox. Renderer owns the timeline: submitting a
// newer tick replaces unstarted work, and a completed result is usable only by
// the exact stream generation and real pair for which it was requested.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

namespace cap::detail {
template<class Backend,class FramePtr>
class RifeWorker {
    struct Request { FramePtr a,b; double phase=0; uint64_t pair=0; };
    std::mutex m;
    std::condition_variable cv;
    std::thread thread;
    bool enabled=false, done=false, ready=false;
    uint64_t epoch=0, pair=0;
    Request pending;
    FramePtr result; double resultPhase=0;
    std::string failure;
    std::shared_ptr<Backend> running,retired;
    void loop() {
        std::unique_lock<std::mutex> lock(m);
        while(!done) {
            cv.wait(lock,[&]{return done || retired ||
                (enabled && failure.empty() && (!running || pending.b));});
            if(done)break;
            if(retired){auto old=std::move(retired);lock.unlock();old.reset();lock.lock();continue;}
            const auto gen=epoch;
            try {
                if(!running){
                    lock.unlock();auto session=std::make_shared<Backend>();lock.lock();
                    if(done||epoch!=gen){lock.unlock();session.reset();lock.lock();continue;}
                    running=std::move(session);ready=true;
                }else{
                    Request job=std::move(pending);pending={};
                    auto session=running;
                    lock.unlock();
                    FramePtr frame=session->interpolate(job.a,job.b,job.phase);
                    if(!frame || frame->width!=job.b->width || frame->height!=job.b->height ||
                       frame->pixels.size()!=job.b->pixels.size())throw std::runtime_error("invalid RIFE output frame");
                    lock.lock();
                    if(epoch==gen && pair==job.pair && job.phase>resultPhase){
                        result=std::move(frame);resultPhase=job.phase;
                    }
                }
            }catch(const std::exception& e){
                if(!lock.owns_lock())lock.lock();
                if(epoch==gen){failure=e.what();if(failure.empty())failure="RIFE runtime failure";ready=false;pending={};result={};retired=std::move(running);}
            }catch(...){
                if(!lock.owns_lock())lock.lock();
                if(epoch==gen){failure="RIFE runtime exception";ready=false;pending={};result={};retired=std::move(running);}
            }
        }
        auto old=std::move(running);auto other=std::move(retired);lock.unlock();old.reset();other.reset();
    }
public:
    ~RifeWorker(){
        {std::lock_guard<std::mutex> lock(m);done=true;++epoch;if(running)running->cancel();}
        cv.notify_one();if(thread.joinable())thread.join();
    }
    // Sticky backend cancellation means a rapid off/on transition must never
    // reuse the session from the preceding generation.
    void enable(bool value) {
        {std::lock_guard<std::mutex> lock(m);if(value==enabled)return;
         if(value&&!thread.joinable()) {
             try { thread=std::thread(&RifeWorker::loop,this); }
             catch(const std::system_error& e){enabled=true;failure=e.what();return;}
         }
         ++epoch;enabled=value;ready=false;pending={};result={};resultPhase=0;failure.clear();
         if(running){running->cancel();retired=std::move(running);}}
        cv.notify_one();
    }
    struct State { bool ready=false; std::string error; };
    State state(){std::lock_guard<std::mutex> l(m);return {ready,failure};}
    void newPair(){
        std::lock_guard<std::mutex> l(m);++pair;resultPhase=0;pending={};result={};
    }
    void request(FramePtr a,FramePtr b,double phase){
        std::lock_guard<std::mutex> l(m);if(!ready||!a||!b||phase<=.001||phase>=.999)return;
        pending={std::move(a),std::move(b),phase,pair};cv.notify_one();
    }
    FramePtr latest(double at,double& actual){
        std::lock_guard<std::mutex> l(m);
        if(result && resultPhase<=at+.001){actual=resultPhase;return result;}
        return {};
    }
};
}
