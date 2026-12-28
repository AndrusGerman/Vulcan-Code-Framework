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
    static constexpr uint32_t cost(uint32_t word){return word&0xfffffu;}
    static constexpr uint32_t vectorBits(uint32_t word){
        const unsigned x=((word>>20)&63u)^32u,y=(word>>26)^32u;
        return ((x-32u)&65535u)|((y-32u)<<16);
    }
    unsigned nx,ny,refs;
    std::vector<uint32_t> words;
    MotionTable(unsigned w,unsigned h,unsigned n):nx(w/64),ny(h/64),refs(n),words(nx*ny*n*85){}
    const uint32_t* block(unsigned bx,unsigned by)const{
        return bx<nx&&by<ny?words.data()+(by*nx+bx)*refs*85:nullptr;
    }
};

struct OpenMe {
    static constexpr unsigned cacheSize=8, maxRefs=7;
    static unsigned inBytes(unsigned w,unsigned h){return (cacheSize+1)*w*h;}
    static unsigned outBytes(unsigned w,unsigned h){return ((w/64)*(h/64)*85*maxRefs+((w+15)/16)*((h+15)/16))*4;}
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
                const auto* result=table.block(bx,by)+r*85;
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
                    differences+=cost!=MotionTable::cost(result[i])||mv!=MotionTable::vectorBits(result[i]);
                }
            }
        }
    }
    uint64_t treeChecks=0,treeErrors=0,tableBytes=0;
    static unsigned spatialCost(const VkcfMePlane& pic,unsigned x,unsigned y){
        auto get=[&](int u,int v){return int(pic.data[std::max(0,v)*pic.stride+std::max(0,u)]);};
        unsigned cost=0;
        for(int sy=y;sy<int(y)+64;sy+=16)for(int sx=x;sx<int(x)+64;sx+=16){
            int dc=4;
            for(int k=0;k<16;k+=4)dc+=get(sx+k,sy-1)+get(sx-1,sy+k);
            int flat=0,horiz=0,vert=0;
            for(int j=0;j<16;j+=4)for(int i=0;i<16;i+=4){
                int v=get(sx+i,sy+j);
                flat+=std::abs(v-dc/8);
                horiz+=std::abs(v-get(sx-1,sy+j));
                vert+=std::abs(v-get(sx+i,sy-1));
            }
            cost+=16*std::min({flat,horiz,vert});
        }
        return cost;
    }
    void auditTree(const MotionTable& table,const uint32_t* out,unsigned w,unsigned h,
                   unsigned tree,const VkcfMePlane& pic){
        unsigned pitch=(w+15)/16,rows=(h+15)/16;
        for(unsigned y=0;y<rows;y+=8)for(unsigned x=0;x<pitch;x+=8){
            uint32_t expected[64];
            bool merge=true;
            uint32_t mv=0;
            std::fill_n(expected,64,16u);
            for(unsigned q=0;q<4;q++){
                auto block=table.block(x/4+q%2,y/4+q/2);
                if(!block){merge=false;continue;}
                uint32_t err[16],best=UINT32_MAX,bestMv=0,sum=0,peak=0;
                for(unsigned r=0;r<table.refs;r++)if(MotionTable::cost(block[r*85])<best){
                    best=MotionTable::cost(block[r*85]);bestMv=MotionTable::vectorBits(block[r*85]);
                }
                if(!q)mv=bestMv;
                for(unsigned k=0;k<16;k++){
                    err[k]=UINT32_MAX;
                    for(unsigned r=0;r<table.refs;r++)err[k]=std::min(err[k],MotionTable::cost(block[r*85+5+k]));
                    sum+=err[k];peak=std::max(peak,err[k]);
                }
                uint32_t guide=0;
                if(tree==3){
                    merge&=best<=14336&&best<=sum+3584&&peak<=1920;
                    if(best<=16384&&best<=sum+4096&&peak<=2048){
                        unsigned spatial=spatialCost(pic,x*16+(q%2)*64,y*16+(q/2)*64);
                        unsigned mask=3,flags=best<=6144||best*4<=spatial*3?1:0;
                        if(best<=4096&&peak<=640&&!bestMv)flags=3;
                        for(unsigned r=2;r<table.refs;r++)
                            if(MotionTable::cost(block[r*85])<=best+best/5+512)mask|=1u<<r;
                        guide=mask<<16|flags<<8;
                    }
                }else merge&=best<=11264&&best<=sum+1536&&peak<=1536&&bestMv==mv;
                for(unsigned k=0;k<16;k++){
                    unsigned idx=(q/2*4+mortonX(k>>1))*8+q%2*4+mortonX(k);
                    expected[idx]=tree==3?(guide|(peak>2560||best>sum+6144?32u:64u)):
                        err[k]>2048?16:best>sum+2800||peak>2048?32:64;
                }
            }
            for(unsigned j=0;j<8&&y+j<rows;j++)for(unsigned i=0;i<8&&x+i<pitch;i++){
                ++treeChecks;
                uint32_t value=expected[j*8+i];
                if(merge)value=(value&~255u)|128u;
                treeErrors+=out[(y+j)*pitch+x+i]!=value;
            }
        }
    }
    void run(compute::Search& g,unsigned offset,MotionTable& table,const VkcfMePlane* planes,
             unsigned w,unsigned h,bool check,unsigned tree,uint32_t* decisions){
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
        struct {uint32_t base,w,h,plane,slots,refs,tree;} pc{offset/4,w,h,size/4,slots,table.refs,0};
        g.device->resetCommandPool(*g.commands);
        g.cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        auto stage=vk::PipelineBindPoint::eCompute;
        g.cb.bindPipeline(stage,*pipe);
        g.cb.bindDescriptorSets(stage,*g.layout,0,1,&g.ds,0,nullptr);
        g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        g.cb.dispatch(table.nx,table.ny,table.refs);
        if(tree){
            auto cs=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            g.cb.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
            pc.tree=tree;
            g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
            g.cb.dispatch((w+127)/128,(h+127)/128,1);
        }
        g.finish();
        if(tree){
            auto map=static_cast<const uint32_t*>(g.output.ptr)+table.words.size();
            std::memcpy(decisions,map,((w+15)/16)*((h+15)/16)*4);
        }
        tableBytes+=table.words.size()*4;
        std::memcpy(table.words.data(),g.output.ptr,table.words.size()*4);
        if(check){
            audit(table,planes,int(w),int(h));
            if(tree)auditTree(table,decisions,w,h,tree,planes[0]);
        }
    }
};
}
