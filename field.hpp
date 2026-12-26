#pragma once
#include "coop.hpp"
#include "regional.hpp"
namespace motionvk {struct Engine;}
#include <cstdint>
#include <cstddef>
#include <atomic>
#include <vector>
namespace field {
struct Plane {const int16_t* p;ptrdiff_t pitch;int poc;const int16_t* cb=nullptr;const int16_t* cr=nullptr;ptrdiff_t chromaStride=0;};
struct MV {
    int x,y,sad,still,texture,price;
    int action=-1;
    bool flat=false;
    unsigned category() const {
        if(still<=768&&texture<=16)return 0; // quiet
        if(sad<=1152&&sad*4<still*3&&texture<=40)return 1; // motion
        if(texture>40)return 2; // textured
        return 3; // ambiguous
    }
};
struct Stats {
    uint64_t actions[7]{},modes[4]{},shapes[6]{},filters[3]{},paired=0,validated=0,quick=0;
    uint64_t guarded=0,nodes=0,branches=0,ahead=0,maxLead=0;
    uint64_t classes[4]{};
    uint64_t scenes[3]{};
    uint64_t fanout[4]{};
    uint64_t sends=0,blocks=0;
    double shaderMs=0,startup[8]{},firstSend=0;
    bool reusedEngine=false;
    uint64_t temporal=0,direct=0,accepted=0,dropped=0,maps=0,uploads=0,hits=0,bytes=0,checked=0,wrong=0;
    bool blackwell=false,local=false,failed=false;
    double copyMs=0;
    int sample=-1,reference=-1;
    unsigned moving=0,cols=0,rows=0;
    std::vector<MV> preview;
};
inline std::atomic<unsigned> budget{4};
inline bool adaptive=false,planner=false;
inline unsigned planQP=30;
inline std::atomic<uint64_t> decisions{0};
inline bool enabled=false,turbo=false;
inline std::atomic<uint64_t> rd{0},leaves{0},directional{0};
inline std::atomic<uint64_t> seeds{0},tightened{0},reduced{0},splits{0},fallback{0};
struct Session {
    Session(bool on,bool fast,bool audit);
    ~Session();
    void finish();
    Session(const Session&)=delete;
};
Stats result();
motionvk::Engine* sharedDevice();
struct ReadPlanes {
    bool locked=false;
    unsigned acquire(int poc,unsigned w,unsigned h,const int16_t* ptr);
    ~ReadPlanes();
    ReadPlanes()=default;
    ReadPlanes(const ReadPlanes&)=delete;
};
bool wanted(int poc);
void submit(unsigned w,unsigned h,Plane original,const Plane* refs,unsigned n);
void anticipate(int poc,unsigned w,unsigned h,const int16_t* p,ptrdiff_t stride);
void bind(int poc);
bool project(int poc,int ref,int x,int y,int& dx,int& dy,int& parentX,int& parentY,unsigned& age);
const MV* lookup(int poc,int ref,int x,int y);
int policy(int poc);
bool flat(int poc,int x,int y,unsigned w,unsigned h);
int structure(int poc,int x,int y,unsigned w,unsigned h);
bool quiet(int poc,int x,int y,unsigned w,unsigned h);
}
