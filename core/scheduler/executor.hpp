#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace vkcf::scheduler {
// FIFO lane for commands with device-thread affinity. Accepted jobs drain on close.
struct SerialExecutor {
    std::mutex lock;
    std::condition_variable cv;
    std::deque<std::packaged_task<void()>> jobs;
    bool closed=false;
    std::thread worker;
    SerialExecutor():worker([this]{
        for(;;){
            std::unique_lock<std::mutex> l(lock);
            cv.wait(l,[&]{return closed||!jobs.empty();});
            if(jobs.empty())return;
            auto job=std::move(jobs.front());
            jobs.pop_front();
            l.unlock();
            job();
        }
    }){}
    std::shared_future<void> submit(std::packaged_task<void()> job){
        auto result=job.get_future().share();
        {std::lock_guard<std::mutex> l(lock);if(closed)throw std::logic_error("executor closed");jobs.emplace_back(std::move(job));}
        cv.notify_one();
        return result;
    }
    ~SerialExecutor(){
        {std::lock_guard<std::mutex> l(lock);closed=true;}
        cv.notify_one();worker.join();
    }
};

struct State {
    std::atomic<bool> draining{true};
    std::atomic<uint64_t> offered{0},ran{0},expired{0},bypassed{0};
};
class Ticket {
    std::mutex gate;
    std::shared_ptr<State> state;
    std::function<void()> work;
public:
    Ticket(std::shared_ptr<State> s,std::function<void()> job):state(std::move(s)),work(std::move(job)){}
    // Completion and cancellation synchronize through this gate. The caller
    // may retire referenced pixels only once cancel() has returned.
    void cancel(){
        std::lock_guard<std::mutex> guard(gate);
        if(work){work={};++state->expired;}
    }
    bool claim(){
        std::lock_guard<std::mutex> guard(gate);
        if(!work||state->draining.load())return false;
        ++state->ran;
        auto job=std::move(work);work={};
        job();return true;
    }
};
class ReadyQueue {
    std::mutex lock;
    std::deque<std::weak_ptr<Ticket>> pending;
public:
    const std::shared_ptr<State> state=std::make_shared<State>();
    ~ReadyQueue(){state->draining=true;}
    void reset(){
        std::lock_guard<std::mutex> guard(lock);
        pending.clear();
        state->offered=state->ran=state->expired=state->bypassed=0;
        state->draining=false;
    }
    std::shared_ptr<Ticket> offer(std::function<void()> work,unsigned capacity){
        std::lock_guard<std::mutex> guard(lock);
        while(!pending.empty()&&pending.front().expired())pending.pop_front();
        if(state->draining||pending.size()>=capacity){++state->bypassed;return {};}
        auto ticket=std::make_shared<Ticket>(state,std::move(work));
        pending.emplace_back(ticket);++state->offered;return ticket;
    }
    bool runOne(){
        while(!state->draining.load()){
            std::shared_ptr<Ticket> ticket;
            {
                std::lock_guard<std::mutex> guard(lock);
                if(pending.empty())return false;
                ticket=pending.front().lock();pending.pop_front();
            }
            if(ticket&&ticket->claim())return true;
        }
        return false;
    }
};
}
