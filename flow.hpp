#pragma once
#include "coop.hpp"
#include <condition_variable>
#include <functional>
#include <thread>
namespace filters {
struct Item {
    std::vector<int16_t> input;
    std::vector<int> output;
    unsigned w,h,index;
};
struct Packet {
    Kind kind;
    uint64_t region=coop::local.region;
    explicit Packet(Kind k):kind(k){}
    std::vector<Item> items;
    std::vector<std::vector<int>> oracle;
    std::function<void()> wake;
    std::atomic<bool> done{false};
    std::mutex lock;
    std::condition_variable cv;
    bool ok=false;
    bool consume();
};
using Ticket=std::shared_ptr<Packet>;
inline thread_local Packet* capture=nullptr;
struct Capture {
    Packet* prior=capture;
    explicit Capture(Packet* p){capture=p;}
    ~Capture(){capture=prior;}
};
inline bool flow=false;
struct FlowStats {
    std::atomic<uint64_t> yielded{0},resumed{0},host{0},readyDmvr{0};
    unsigned peak=0,merged=0,dmvr=0,dmvrPeak=0,transformPeak=0;
};
inline FlowStats perf;
void send(Ticket);
struct FlowSession {
    std::thread worker;
    explicit FlowSession(bool enable);
    void finish();
    ~FlowSession(){finish();}
};
}
