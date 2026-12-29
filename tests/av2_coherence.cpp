#include "../codecs/av2/open-me.hpp"
#include <random>
#include <cstdio>

int main(){
    using namespace vkcf;
    using av2::OpenMe;
    constexpr unsigned w=392,h=140,pitch=404,cols=(w+15)/16,cells=cols*((h+15)/16);
    compute::Search gpu(true,OpenMe::inBytes(w,h),OpenMe::outBytes(w,h));
    OpenMe me(gpu);
    std::vector<uint8_t> cur(pitch*h),a(pitch*h),b(pitch*h);
    std::mt19937 rng(275);
    for(auto& p:a)p=uint8_t(16+rng()%176);
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        const unsigned i=y*pitch+x;
        // Left: incompatible translations. Middle: same vector but different
        // references. Right: only a 32x32 child wants the second reference.
        b[i]=uint8_t(a[i]+(x>=256?2:12));
        if(x<128)cur[i]=a[x<64?i+4:i-4];
        else if(x<256)cur[i]=x<192?a[i]:b[i];
        else cur[i]=(x%64>=32&&y%64>=32)?b[i]:a[i];
    }
    VkcfMePlane planes[]={{cur.data(),pitch,1},{a.data(),pitch,2},{b.data(),pitch,3}};
    for(unsigned policy=0;policy<=3;policy++){
        av2::MotionTable table(w,h,2);
        std::vector<uint32_t> map(cells);
        me.run(gpu,0,table,planes,w,h,true,3,map.data(),nullptr,false,false,false,0,0,0,false,0,false,policy);
        const unsigned expected[]={policy?64u:128u,policy>=2?64u:128u,policy==3?32u:128u};
        if(me.differences||me.treeErrors||me.treeChecks!=uint64_t(policy+1)*cells||
           me.verified!=uint64_t(policy+1)*table.words.size())return 1;
        for(unsigned y=0;y<(h+15)/16;y++)for(unsigned x=0;x<cols;x++){
            const auto side=(x>=24||y>=8)?16u:expected[x/8];
            if((map[y*cols+x]&255)!=side){
                std::fprintf(stderr,"policy %u at %u,%u expected %u got %u\n",policy,x,y,side,map[y*cols+x]&255);
                return 2;
            }
        }
    }
    // Force coarse, fine and final searches toward opposite extremes.
    // A single 64x64 plane touches every apron and has a padded CPU pitch.
    av2::OpenMe edge(gpu);
    constexpr int n=64,stride=76;
    uint8_t source[n*stride]{},target[n*stride]{};
    for(auto& px:target)px=uint8_t(rng());
    VkcfMePlane pair[]={{source,stride,10},{target,stride,11}};
    for(int dy:{-19,15})for(int dx:{-19,-18,-17,-16,12,13,14,15}){
        for(int y=0;y<n;++y)for(int x=0;x<n;++x){
            const bool coarse=!((x|y)&7),fine=!((x|y)&3);
            auto shift=[&](int d){return std::clamp(d,coarse?-16:fine?-18:-19,coarse?12:fine?14:15);};
            const int i=std::clamp(y+shift(dy),0,n-1)*stride+std::clamp(x+shift(dx),0,n-1);
            source[y*stride+x]=target[i];
        }
        av2::MotionTable table(n,n,1);
        edge.run(gpu,0,table,pair,n,n,true,0,nullptr,nullptr,false,false,false);
        const uint32_t want=uint16_t(dx)|(uint32_t(dy)<<16);
        if(edge.differences||av2::MotionTable::vectorBits(table.words[0])!=want){
            std::fprintf(stderr,"edge %d,%d got %08x\n",dx,dy,av2::MotionTable::vectorBits(table.words[0]));
            return 3;
        }
    }
    std::fill_n(target,n*stride,255);
    std::fill_n(source,n*stride,0);
    av2::MotionTable limit(n,n,1);
    edge.run(gpu,0,limit,pair,n,n,true,0,nullptr,nullptr,false,false,false);
    if(edge.differences||edge.verified!=17*85||limit.words[0]!=64*64*255)return 4;
    return 0;
}
