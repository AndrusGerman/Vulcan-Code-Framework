#pragma once
#include <atomic>
#include <chrono>
#include <future>
#include <vector>
namespace lotes173 {
using Clock=std::chrono::steady_clock;
inline uint64_t ns(Clock::time_point t){
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count();
}
inline unsigned capacity=0;
inline std::atomic<unsigned> remaining{0};
inline std::atomic<uint64_t> readyRows{0},lateRows{0},waitNs{0},producerNs{0},consumed{0};
inline void reset(unsigned batch,unsigned quota){
    capacity=batch;remaining=quota?quota/3:0xffffffffu;
    readyRows=lateRows=waitNs=producerNs=consumed=0;
}
struct Cell { int cx,cy,x,y,error; };
struct Plan {
    unsigned cols=0,first=0,count=0;
    std::vector<Cell> cells;
    std::shared_future<bool> done;
    // Claim disjoint work even when several MCTF pictures overlap.
    void claim(unsigned nx,unsigned ny){
        if(!capacity || !nx || !ny)return;
        unsigned left=remaining.load();
        do{
            count=std::min(std::min(nx*ny,capacity),left);
            if(!count)return;
        }while(!remaining.compare_exchange_weak(left,left-count));
        cols=nx;first=nx*ny-count;
        cells.resize(count);
    }
    bool acquire()const{
        if(done.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            ++readyRows;
            return done.get();
        }
        ++lateRows;
        auto t=Clock::now();
        bool ok=done.get();
        waitNs+=ns(t);
        return ok;
    }
};
}
