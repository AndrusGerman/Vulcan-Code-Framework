#pragma once
#include "executor.hpp"
namespace slot28 {
inline vkcf::scheduler::ReadyQueue ready;
using Ticket=vkcf::scheduler::Ticket;
inline auto& draining=ready.state->draining;
inline auto& offered=ready.state->offered;
inline auto& ran=ready.state->ran;
inline auto& expired=ready.state->expired;
inline auto& bypassed=ready.state->bypassed;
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
inline std::shared_ptr<Ticket> offer(std::function<void()> work){return ready.offer(std::move(work),limit29.load());}
inline void afterSource(){ready.runOne();}
inline void reset(){ready.reset();}
}
