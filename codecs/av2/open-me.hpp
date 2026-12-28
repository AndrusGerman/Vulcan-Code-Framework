#pragma once
#include "hooks.h"
#include "../../compute/motion/search.hpp"
#include <array>
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>
#include <cstdint>

namespace vkcf::av2 {
struct MotionTable {
    unsigned nx,ny,refs;
    std::vector<uint32_t> words;
    MotionTable(unsigned w,unsigned h,unsigned n):nx(w/64),ny(h/64),refs(n),words(nx*ny*n*170){}
    const uint32_t* block(unsigned bx,unsigned by)const{
        return bx<nx&&by<ny?words.data()+(by*nx+bx)*refs*170:nullptr;
    }
};

struct OpenMe {
    static constexpr unsigned cacheSize=8, maxRefs=7;
    static unsigned inBytes(unsigned w,unsigned h){return (cacheSize+1)*w*h;}
    static unsigned outBytes(unsigned w,unsigned h){return (w/64)*(h/64)*170*maxRefs*4;}
    struct Resident {
        uint64_t id=0,stamp=0;
        const uint8_t* address=nullptr;
        // Compare the exact luma plane on reuse. A pooled PA object can
        // be repopulated in place or changed by filtering.
        std::vector<uint8_t> mirror;
    };
    vk::UniquePipeline pipe;
    std::array<Resident,cacheSize> cache;
    uint64_t clock=0,uploads=0,hits=0,verified=0,differences=0;
    explicit OpenMe(compute::Search& g){
        static const uint32_t shader[]=
#include "av2_open_me.inc"
        ;
        pipe=compute::kernel(*g.device,*g.layout,shader,sizeof(shader));
    }
    static unsigned mortonX(unsigned i){return (i&1)|((i>>1)&2)|((i>>2)&4);}
    void audit(const MotionTable& table,const VkcfMePlane* planes,int w,int h){
        auto load=[&](unsigned f,int x,int y){
            return int(planes[f].data[std::clamp(y,0,h-1)*planes[f].stride+std::clamp(x,0,w-1)]);
        };
        for(unsigned by=0;by<table.ny;by++)for(unsigned bx=0;bx<table.nx;bx++){
            unsigned index=by*table.nx+bx;
            if(w*h>512*512 && index%113 && !(bx%13==0 && (by==0||by+1==table.ny))
                && !(by%11==0 && (bx==0||bx+1==table.nx)))continue;
            for(unsigned r=0;r<table.refs;r++){
                const auto* result=table.block(bx,by)+r*170;
                auto sad=[&](int x,int y,int size,int step,int dx,int dy){
                    uint32_t v=0;
                    for(int j=y;j<y+size;j+=step)for(int i=x;i<x+size;i+=step)
                        v+=std::abs(load(0,i,j)-load(r+1,i+dx,j+dy));
                    return v;
                };
                int cx=0,cy=0;
                for(int stage=0;stage<2;stage++){
                    int n=stage?5:8,scale=stage?1:4;
                    unsigned best=UINT32_MAX;
                    int px=cx,py=cy;
                    for(int k=0;k<n*n;k++){
                        int dx=px+scale*(k%n-n/2),dy=py+scale*(k/n-n/2);
                        auto err=sad(bx*64,by*64,64,stage?4:8,dx,dy)+2*(std::abs(dx)+std::abs(dy));
                        unsigned score=err*64+(k^(stage?12:36));
                        if(score<best){best=score;cx=dx;cy=dy;}
                    }
                }
                for(unsigned i=0;i<85;i++){
                    int size=i==0?64:i<5?32:i<21?16:8;
                    unsigned id=i==0?0:i<5?i-1:i<21?i-5:i-21;
                    int x=bx*64+size*mortonX(id),y=by*64+size*mortonX(id>>1);
                    uint32_t cost=UINT32_MAX,mv=0;
                    for(int k=0;k<10;k++){
                        int dx=k?cx+(k-1)%3-1:0,dy=k?cy+(k-1)/3-1:0;
                        auto err=sad(x,y,size,1,dx,dy);
                        if(err<cost){cost=err;mv=uint16_t(dx)|(uint32_t(dy)<<16);}
                    }
                    ++verified;
                    differences+=cost!=result[i]||mv!=result[i+85];
                }
            }
        }
    }
    void run(compute::Search& g,unsigned offset,MotionTable& table,const VkcfMePlane* planes,
             unsigned w,unsigned h,bool check){
        const unsigned size=w*h;
        auto dst=static_cast<uint8_t*>(g.input.ptr)+offset;
        auto copy=[&](uint8_t* out,const VkcfMePlane& in){
            for(unsigned j=0;j<h;j++)std::memcpy(out+j*w,in.data+j*in.stride,w);
        };
        copy(dst,planes[0]);
        uint32_t slots=0,used=0;
        for(unsigned r=0;r<table.refs;r++){
            auto& ref=planes[r+1];
            unsigned choice=cacheSize,victim=cacheSize;
            for(unsigned i=0;i<cacheSize;i++){
                auto& c=cache[i];
                if(c.stamp && c.id==ref.id && c.address==ref.data){
                    unsigned y=0;
                    while(y<h&&!std::memcmp(c.mirror.data()+y*w,ref.data+y*ref.stride,w))++y;
                    if(y==h){choice=i;++hits;break;}
                }
                if(!(used&(1u<<i))&&(victim==cacheSize||c.stamp<cache[victim].stamp))victim=i;
            }
            if(choice==cacheSize){
                if(victim>=cacheSize)throw std::logic_error("AV2 ME cache index");
                choice=victim;
                auto& slot=cache[choice];
                slot.mirror.resize(size);
                copy(slot.mirror.data(),ref);
                std::memcpy(dst+(choice+1)*size,slot.mirror.data(),size);
                slot.id=ref.id;slot.address=ref.data;++uploads;
            }
            cache[choice].stamp=++clock;
            used|=1u<<choice;
            slots|=(choice+1)<<(4*r);
        }
        struct {uint32_t base,w,h,plane,slots;} pc{offset/4,w,h,size/4,slots};
        g.device->resetCommandPool(*g.commands);
        g.cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        auto stage=vk::PipelineBindPoint::eCompute;
        g.cb.bindPipeline(stage,*pipe);
        g.cb.bindDescriptorSets(stage,*g.layout,0,1,&g.ds,0,nullptr);
        g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        g.cb.dispatch(table.nx,table.ny,table.refs);
        g.finish();
        std::memcpy(table.words.data(),g.output.ptr,table.words.size()*4);
        if(check)audit(table,planes,int(w),int(h));
    }
};
}
