#include "../core/memory/vram.hpp"
#include "../core/scheduler/executor.hpp"
#include "../compute/kernel.hpp"
#include <stdexcept>
#define CHECK(expr) if(!(expr))throw std::runtime_error(#expr)
int main(){
    using namespace vkcf::scheduler;
    using B=vkcf::memory::Budget;
    CHECK(B::remaining(1,4,8)==0 && B::remaining(0,4,8)==4);
    CHECK(B::plan(2ull<<30,1<<30,1024,256,512).slots==8);
    CHECK(B::plan(1ull<<30,1<<30,1024,256,512).slots==6);
    CHECK(B::plan(1ull<<30,5500,1024,256,512,32).slots==4);
    CHECK(!B::plan(128,128,UINT64_MAX,0,0).slots);
    CHECK(B::adapt(256ull<<20,16,16,4,32)==8);
    CHECK(B::adapt(2ull<<30,16,16,4,32)==32);
    ReadyQueue a,b;
    a.reset();b.reset();
    int calls=0;
    auto t=a.offer([&]{++calls;},1);
    CHECK(t && !a.offer([]{},1) && !b.runOne());
    t->cancel();CHECK(!a.runOne() && calls==0);
    t=b.offer([&]{++calls;},1);
    CHECK(b.runOne() && !b.runOne() && calls==1);
    std::shared_future<void> end;
    {
        SerialExecutor e;
        auto first=e.submit(std::packaged_task<void()>([]{throw 1;}));
        end=e.submit(std::packaged_task<void()>([&]{++calls;}));
        try {first.get();return 1;}catch(int){}
    }
    end.get();CHECK(calls==2);
    try {vkcf::compute::kernel({}, {},nullptr,0);return 1;}catch(const std::invalid_argument&){}
    return 0;
}
