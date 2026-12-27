#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
// A ticket never extends the lifetime of VVenC pixel buffers. Once the
// picture is released the producer cancels it or joins an executing job.
namespace slot28 {
inline std::atomic<uint64_t> offered{0},ran{0},expired{0},bypassed{0};
inline std::atomic<bool> draining{true};
inline std::atomic<unsigned> limit29{4},window29{1},peak29{1},tunes29{0};
inline void adapt29(double ms){
    unsigned old=window29.load(),next=old;
    if(ms>32.)next=1;
    else if(ms>20.)next=2;
    else if(ms<19.&&old<4)next=old+1;
    if(next!=old)++tunes29;
    window29=next;
    limit29=ms>32.?1:ms>20.?2:4;
}
struct Ticket {
    std::mutex gate;
    std::function<void()> work;
    void cancel(){
        std::lock_guard<std::mutex> guard(gate);
        if(work){work={};++expired;}
    }
    bool claim(){
        std::lock_guard<std::mutex> guard(gate);
        if(!work||draining.load())return false;
        ++ran;
        auto job=std::move(work);work={};
        job();
        return true;
    }
};
std::shared_ptr<Ticket> offer(std::function<void()> work);
void afterSource();
void reset();
}
