#pragma once
#include "hooks.h"
#include "../../compute/motion/search.hpp"
#include <cstring>
#include <algorithm>

namespace vkcf::av2 {
struct Temporal {
    static constexpr unsigned limit=4;
    static unsigned samples(unsigned w,unsigned h){return w*h*3/2;}
    static unsigned inputBytes(unsigned w,unsigned h){return (limit+1)*(samples(w,h)/16*20);}
    static unsigned outputBytes(unsigned w,unsigned h){
        return samples(w,h)*2+((w+15)/16)*((h+15)/16)*limit*4;
    }
    vk::UniquePipeline pipeline;
    explicit Temporal(compute::Search& g){
        static const uint32_t shader[]=
#include "av2_temporal.inc"
        ;
        pipeline=compute::kernel(*g.device,*g.layout,shader,sizeof(shader));
    }
    uint64_t verified=0,differences=0,fractional=0;
    // Scalar oracle directly on SVT's split planes, independent of our packing.
    void verify(const void* buffer,const VkcfTfPic* pic,unsigned refs,int w,int h,bool chroma,bool fine,unsigned profile){
        auto data=static_cast<const uint16_t*>(buffer);
        auto vectors=static_cast<const uint32_t*>(buffer)+samples(w,h)/2;
        auto read=[&](unsigned f,int c,int x,int y){
            int sub=c!=0;
            x=std::clamp(x,0,(w>>sub)-1);y=std::clamp(y,0,(h>>sub)-1);
            unsigned i=y*pic[f].stride[c]+x;
            return 4*pic[f].hi[c][i]+((pic[f].lo[c][i/4]>>(6-2*(x%4)))&3);
        };
        auto interp=[&](unsigned f,int c,int x,int y,int dx,int dy){
            const int step=c?4:2;
            int rx=(dx%step+step)%step,ry=(dy%step+step)%step;
            x+=(dx-rx)/step;y+=(dy-ry)/step;
            int sum=read(f,c,x,y)*(step-rx)*(step-ry)+read(f,c,x+1,y)*rx*(step-ry)
                   +read(f,c,x,y+1)*(step-rx)*ry+read(f,c,x+1,y+1)*rx*ry;
            return (sum+step*step/2)/(step*step);
        };
        for(int y=0;y<h;y+=16)for(int x=0;x<w;x+=16){
            const int tile=(y/16)*((w+15)/16)+x/16;
            if(w*h>512*512 && x && y && x+16<w && y+16<h && tile%61)continue;
            int dx[limit],dy[limit],wt[limit];
            for(unsigned r=0;r<refs;r++){
                unsigned best=UINT32_MAX;
                for(int k=0;k<64;k++){
                    int a=2*(k%8-4),b=2*(k/8-4);
                    int sad=std::abs(a)+std::abs(b);
                    for(int j=0;j<16;j+=2)for(int i=0;i<16;i+=2)
                        sad+=std::abs((read(0,0,x+i,y+j)>>2)-(read(r+1,0,x+i+a,y+j+b)>>2));
                    unsigned score=sad*64+(k^36);
                    if(score<best){best=score;dx[r]=a;dy[r]=b;wt[r]=std::max(0,48-sad/8);}
                }
                if(fine){
                    int cx=2*dx[r],cy=2*dy[r];
                    unsigned score=UINT32_MAX;
                    for(int k=0;k<25;k++){
                        int vx=cx+k%5-2,vy=cy+k/5-2;
                        unsigned d=2*(std::abs(vx)+std::abs(vy));
                        for(int j=0;j<16;j+=2)for(int i=0;i<16;i+=2)
                            d+=std::abs(read(0,0,x+i,y+j)-interp(r+1,0,x+i,y+j,vx,vy));
                        if((d*32+(k^12))<score){score=d*32+(k^12);dx[r]=vx;dy[r]=vy;}
                    }
                    wt[r]=std::max(0,40-int(score>>5)/32);
                    best=((score>>5)<<12)|((dy[r]&63)<<6)|(dx[r]&63);
                }
                ++verified;differences+=best!=vectors[tile*refs+r];
            }
            for(int c=0;c<(chroma?3:1);c++){
                int sub=c!=0;
                int base=c?w*h+(c-1)*w*h/4:0;
                for(int j=y>>sub;j<(std::min(y+16,h)>>sub);j++)
                    for(int i=x>>sub;i<(std::min(x+16,w)>>sub);i++){
                        int v=read(0,c,i,j),sum=64*v,den=64;
                        int range=fine?24:32,scale=32;
                        switch(profile){
                        case 1:range=14;scale=16;break;
                        case 4:range=10;scale=8;break;
                        case 2:range=40;scale=64;break;
                        case 3:{
                            const int horizontal=read(0,c,i+1,j)-read(0,c,i-1,j);
                            const int vertical=read(0,c,i,j+1)-read(0,c,i,j-1);
                            int gradient=std::min(std::abs(horizontal)+std::abs(vertical),32);
                            range=40-gradient;
                            scale=64-gradient*3/2;
                            break;
                        }
                        }
                        for(unsigned r=0;r<refs;r++){
                            int a=fine?interp(r+1,c,i,j,dx[r],dy[r]):read(r+1,c,i+(dx[r]>>sub),j+(dy[r]>>sub));
                            int weight=std::max(0,range-std::abs(v-a))*scale*wt[r]/(32*range);
                            sum+=a*weight;den+=weight;
                        }
                        ++verified;differences+=(sum+den/2)/den!=data[base+j*(w>>sub)+i];
                    }
            }
        }
    }
    void run(compute::Search& g,unsigned offset,const VkcfTfPic* pic,unsigned refs,unsigned width,unsigned height,
             bool chroma,unsigned* horz,unsigned* vert,bool audit,bool fine,unsigned profile=0,bool verifyLive=false){
        const unsigned size=samples(width,height),nx=(width+15)/16,ny=(height+15)/16;
        struct {uint32_t base,w,h,size,refs,chroma,stage,fine,policy;} pc{offset/4,width,height,size,refs,chroma,0,fine,profile};
        for(unsigned i=0;i<=refs;i++){
            auto base=static_cast<uint8_t*>(g.input.ptr)+offset+i*(size/16*20);
            unsigned start=0;
            for(unsigned c=0;c<(chroma?3u:1u);c++){
                auto& in=pic[i];
                unsigned w=width>>unsigned(c!=0),h=height>>unsigned(c!=0);
                for(unsigned r=0;r<h;r++){
                    std::memcpy(base+start+r*w,in.hi[c]+r*in.stride[c],w);
                    std::memcpy(base+size+(start+r*w)/4,in.lo[c]+r*(in.stride[c]/4),w/4);
                }
                start+=w*h;
            }
        }
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::Filter);
        auto cp=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(cp,*pipeline);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(nx,ny,refs);
        auto stage=vk::PipelineStageFlagBits::eComputeShader;
        vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
        cmd.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
        pc.stage=1;
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(nx,ny,1);
        g.finish();
        if(audit||verifyLive){
            verify(g.output.ptr,pic,refs,width,height,chroma,fine,profile);
            if(audit||differences)return;
        }
        auto data=static_cast<const uint16_t*>(g.output.ptr);
        for(unsigned c=0;c<(chroma?3u:1u);c++){
            unsigned w=width>>unsigned(c!=0),h=height>>unsigned(c!=0);
            for(unsigned r=0;r<h;r++)std::memcpy(pic->dst[c]+r*pic->stride[c],data+r*w,w*2);
            data+=w*h;
        }
        auto scores=static_cast<const uint32_t*>(g.output.ptr)+size/2;
        for(unsigned i=0;i<nx*ny*refs;i++){
            unsigned code=(scores[i]&63)^36;
            int x=std::abs(int(code%8)-4),y=std::abs(int(code/8)-4);
            if(fine){
                x=std::abs(int((scores[i]&63)^32)-32);
                y=std::abs(int(((scores[i]>>6)&63)^32)-32);
                fractional+=(x|y)&1u;
            }
            *horz+=x>y;*vert+=x<y;
        }
    }
};
}
