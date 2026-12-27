#pragma once
#include <atomic>
#include <cstdint>
#include <vector>
namespace bounds {
struct Grid {
    const int16_t* ref;
    int stride,w,h,cols,rows,spacing,step,shift;
    int sums[4]{};
    int width()const{return w+(cols-1)*spacing;}
    int height()const{return h+(rows-1)*spacing;}
    void source(const int16_t* p,int pitch){
        for(int y=0;y<h;y+=step)for(int x=0;x<w;x++)
            sums[2*(y>=h/2)+(x>=w/2)]+=p[y*pitch+x];
    }
};
inline bool enabled=false,gpu=false,verify=false;
inline std::atomic<uint64_t> grids{0},tested{0},skip{0},skippedLanes{0},sent{0},evaluated{0},busy{0},errors{0},checked{0},local{0},elapsed{0},fail{0},upload{0};
inline void reset(bool on,bool device,bool audit){
    enabled=on;gpu=device;verify=audit;
    grids=tested=skip=skippedLanes=sent=evaluated=busy=errors=checked=local=elapsed=fail=upload=0;
}
using Values=std::vector<uint32_t>;
inline void cpu(const Grid& g,Values& result){
    // Each residue modulo step has its own vertical prefix sequence.
    thread_local std::vector<int> prefix;
    const int W=g.width(),H=g.height();
    prefix.resize(W*H);
    for(int y=0;y<H;y++){
        int s=0;
        for(int x=0;x<W;x++){
            s+=g.ref[y*g.stride+x];
            prefix[y*W+x]=s+(y>=g.step?prefix[(y-g.step)*W+x]:0);
        }
    }
    auto at=[&](int x,int y){return x<0||y<0?0:prefix[y*W+x];};
    result.resize(g.cols*g.rows);
    for(int i=0;i<g.cols*g.rows;i++){
        unsigned cost=0;
        for(int q=0;q<4;q++){
            int x=i%g.cols*g.spacing+(q%2)*g.w/2-1;
            int y=i/g.cols*g.spacing+(q/2)*g.h/2-g.step;
            int a=x+g.w/2,b=y+g.h/2;
            int sum=at(a,b)-at(x,b)-at(a,y)+at(x,y);
            int diff=sum-g.sums[q];
            cost+=unsigned(diff<0?-diff:diff);
        }
        result[i]=(cost*g.step)>>g.shift;
    }
}
bool compute(const Grid&,Values&);
}
