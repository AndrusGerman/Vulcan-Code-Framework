#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
namespace pool16 {
struct Context;
inline unsigned capacity=0;
inline bool stress=false;
inline std::atomic<uint64_t> groups{0},maxGroups{0};
inline std::atomic<uint64_t> parked{0},continued{0},migrated{0},leases{0},misses{0},peak{0},returned{0},live{0},outstanding{0},peakPending{0},wins{0},reused{0};
struct Session {
    Session(bool enabled,bool dense,unsigned threads);
    ~Session();
    Session(const Session&)=delete;
};
Context* take();
unsigned index(Context*);
bool ready(Context*);
bool run(Context*&,int worker,std::function<void()> action);
bool attached();
void suspend(std::atomic<bool>& flag);
}
