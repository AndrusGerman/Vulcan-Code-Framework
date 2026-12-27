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
