// Split a row loop over a few short-lived threads. Used for RIFE CPU staging,
// where a single-threaded 1080p pack/unpack alone could eat most of a 60 fps
// frame period. The first exception from any band is rethrown after join.
#pragma once
#include <algorithm>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace cap::detail {
template<class Body>
void parallelRows(int rows,Body body,int minRowsPerBand=32) {
    if(rows<=0)return;
    const unsigned hw=std::max(1u,std::thread::hardware_concurrency());
    const int bands=std::clamp(int(std::min(hw,8u)),1,std::max(1,rows/std::max(1,minRowsPerBand)));
    if(bands<=1){body(0,rows);return;}
    std::exception_ptr failure;std::mutex m;
    auto run=[&](int lo,int hi){
        try{body(lo,hi);}
        catch(...){std::lock_guard<std::mutex> l(m);if(!failure)failure=std::current_exception();}
    };
    std::vector<std::thread> pool;pool.reserve(size_t(bands-1));
    for(int b=1;b<bands;++b){
        const int lo=int(int64_t(rows)*b/bands),hi=int(int64_t(rows)*(b+1)/bands);
        try{pool.emplace_back(run,lo,hi);}
        catch(...){run(lo,hi);} // thread creation failed: do this band inline
    }
    run(0,int(int64_t(rows)/bands));
    for(auto& t:pool)t.join();
    if(failure)std::rethrow_exception(failure);
}
}
