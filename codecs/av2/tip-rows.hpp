#pragma once
#include "hooks.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <stdexcept>

namespace vkcf::av2 {
// Each worker owns a private AVM prediction context. The calling SVT worker
// participates and cannot publish a reference before the other rows finish.
class TipRows {
    std::mutex submission,guard;
    std::condition_variable ready,done;
    std::vector<std::thread> threads;
    std::atomic<unsigned> next{0};
    unsigned count=0,pending=0;
    uint64_t generation=0;
    bool stop=false;
    void* context=nullptr;
    VkcfTipRow run=nullptr;
    void drain(unsigned id){
        for(;;){
            unsigned i=next.fetch_add(2,std::memory_order_relaxed);
            if(i>=count)return;
            run(context,id,i,std::min(i+2,count));
        }
    }
    void loop(unsigned id){
        uint64_t seen=0;
        std::unique_lock lock(guard);
        for(;;){
            ready.wait(lock,[&]{return stop||generation!=seen;});
            if(stop)return;
            seen=generation;
            lock.unlock();
            drain(id);
            lock.lock();
            if(!--pending)done.notify_one();
        }
    }
    void join(){
        {std::lock_guard lock(guard);stop=true;}
        ready.notify_all();
        for(auto& t:threads)if(t.joinable())t.join();
    }
public:
    explicit TipRows(unsigned workers){
        if(workers<2||workers>8)throw std::invalid_argument("TIP workers");
        threads.reserve(workers-1);
        try{
            for(unsigned i=1;i<workers;i++)threads.emplace_back([this,i]{loop(i);});
        }catch(...){join();throw;}
    }
    ~TipRows(){join();}
    unsigned size()const{return unsigned(threads.size())+1;}
    void dispatch(unsigned rows,VkcfTipRow fn,void* job){
        std::lock_guard serial(submission);
        std::unique_lock lock(guard);
        count=rows;
        next.store(0,std::memory_order_relaxed);
        context=job;run=fn;
        pending=unsigned(threads.size());++generation;
        lock.unlock();
        ready.notify_all();
        drain(0);
        lock.lock();
        done.wait(lock,[&]{return !pending;});
        context=nullptr;run=nullptr;
    }
};
}
