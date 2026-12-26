#pragma once
#include "profile.hpp"
namespace energy {
struct Monitor {
    bool enabled,govern,limited=false;
    unsigned threads,samples=0,changes=0;
    double cpu=0,lastCpu=0,base=0,joules=0,seconds=0,previous=-1;
    trace::Clock::time_point start,last;
    Monitor(bool active,bool adaptive,unsigned workers);
    void tick(bool final=false);
};
}
