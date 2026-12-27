#pragma once
#include <array>
#include <mutex>
#include <condition_variable>
namespace vkcf::scheduler {
// First caller drains work that accumulated while the previous submission ran.
// No spin, artificial batching delay or worker thread. Callers own their job
// and source buffers until run() returns. The runner must not throw.
template<typename T,size_t N> class Batch {
    struct Entry { T* item; bool done=false; };
    std::mutex lock;
    std::condition_variable changed;
    std::array<Entry*,N> queue{};
    size_t size=0;
    bool busy=false;
public:
    template<typename F> void run(T& job,F execute){
        Entry mine{&job};
        std::unique_lock<std::mutex> guard(lock);
        changed.wait(guard,[&]{return size<N;});
        queue[size++]=&mine;
        changed.wait(guard,[&]{return !busy||mine.done;});
        if(mine.done)return;
        busy=true;
        auto entries=queue;
        auto n=size;
        size=0;
        guard.unlock();
        changed.notify_all();
        std::array<T*,N> items{};
        for(size_t i=0;i<n;i++)items[i]=entries[i]->item;
        execute(items.data(),n);
        guard.lock();
        for(size_t i=0;i<n;i++)entries[i]->done=true;
        busy=false;
        guard.unlock();
        changed.notify_all();
    }
};
}
