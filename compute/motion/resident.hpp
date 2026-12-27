#pragma once
#include <cstdint>
#include <atomic>
namespace resident12 {
struct Plane {const int16_t* buf;int pitch,w,h;};
struct Stats {
    uint64_t submissions=0,grids=0,peak=0,pruned=0,builds=0,reuse=0,bytes=0,checked=0,errors=0;
    bool local=false,failed=false;
    double drain=0;
};
inline bool active=false,audit=false;
inline Stats stats;
inline std::atomic<uint64_t> hits{0},pending{0},other{0},drops{0},lookup{0};
struct Session {
    Session(bool on,bool verify);
    void finish();
    ~Session(){finish();}
    Session(const Session&)=delete;
};
bool predict(int poc,int ref,int x,int y,Plane org,Plane reco,int& dx,int& dy);
}
