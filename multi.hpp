#pragma once
#include "resident.hpp"
#include <memory>
namespace motionvk {struct Engine;}
#include <algorithm>
#include <array>
namespace multi13 {
inline bool bank20=false;
using resident12::Plane;
struct Ref {int poc;Plane image;};
struct Stats {
 uint64_t mapBytes=0,trials=0,batches=0,refs=0,peak=0,grids=0,uploads=0,reuse=0,evicted=0,bytes=0,checked=0,errors=0;
 uint64_t heap=0,budget=0,allocated=0,usage=0,occupied=0,reloads=0,full=0,duplicates=0;
 uint64_t transfers=0,checks=0,grows=0,shrinks=0,denied=0,peakBytes=0,reusedSads=0,original=0,packed=0,minBudget=0;
 unsigned slots=0,live=0,initial=0,high=0;
 bool local=false,failed=false;
};
inline bool active=false,audit=false,autonomous=false;
inline bool shared15=false,rapid=false,sprint=false;
inline int balance=0;
inline unsigned policy26=0;
inline std::atomic<uint64_t> skip26{0},integer26{0},merge26{0},search26{0},leaf26{0};
inline uint64_t alternatives26=0,confident26=0,directions26[9]{},complex27=0,queued27=0;
inline bool audit17=false;
inline unsigned quant17=0;
inline std::atomic<uint64_t> directPixels{0},averagePixels{0};
inline std::atomic<uint64_t> protectedBlocks{0},protectedSearch{0},protectedRD{0};
unsigned quietShare(int poc);
void bind30(int poc);
inline std::atomic<uint64_t> alfFrames{0},saoFrames{0},observedFrames{0};
inline std::atomic<uint64_t> singleRD{0},skipPass{0},reducedME{0};
inline std::atomic<uint64_t> shortcut{0},reuseMerge{0},prunedSplits{0},peakWork{0};
void ahead(int poc,Plane org);
unsigned action(int poc,int x,int y,int width,int height,int* vx=nullptr,int* vy=nullptr);
inline std::atomic<uint64_t> seeds{0},intraSkips{0};
inline unsigned queueCount=0;
inline bool warm=false;
inline std::atomic<bool> laneReady{false};
inline std::atomic<unsigned> mapInterval{1},bypassedMaps{0};
inline unsigned mapChanges=0;
std::shared_ptr<motionvk::Engine> acquire();
inline unsigned profile=0;
inline std::atomic<unsigned> quota{2},adjustments{0};
inline Stats stats;
inline std::atomic<uint64_t> demand[65]{},hits[3]{},late{0},missing{0},drops{0},saved{0},exact{0},queries{0};
inline int bucket(int d){return std::clamp(d,-32,32)+32;}
struct Session {
 Session(bool on,bool verify,unsigned policy,int w,int h);
 ~Session(){finish();}
 void finish();
 Session(const Session&)=delete;
};
void mergeTelemetry();
bool claim(int poc);
void schedule(int poc,Plane org,Ref* refs,int n);
bool predict(int poc,int ref,int x,int y,int w,int h,int& dx,int& dy,uint32_t& sad);
}
