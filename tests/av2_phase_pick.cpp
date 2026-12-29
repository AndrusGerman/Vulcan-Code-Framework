#include "../codecs/av2/phase-pick.h"
#include "../codecs/av2/spatial-margin.h"
#include "../codecs/av2/scout.h"
#include "../codecs/av2/hooks.h"
#include "../codecs/av2/origin.h"
#include <array>
#include <cstdio>
#define REQUIRE(x) do { if(!(x)) {std::fprintf(stderr,"phase-pick failure at line %d\n",__LINE__);return 1;} } while(0)
int main(){
    std::array<uint32_t,128> m;
    m.fill(UINT32_MAX);
    auto packed=[](int x,int y,unsigned sad=768){
        return uint32_t(256+x)|(uint32_t(256+y)<<9)|(sad<<18);
    };
    int dx=0,dy=0;
    auto vote=[&](unsigned mode,int sx=0,int sy=0,unsigned w=64,unsigned h=64,unsigned ref=0){
        return vkcf_phase_pick(m.data(),128,8,8,0,0,w,h,ref,mode,sx,sy,&dx,&dy);
    };
    REQUIRE(!vote(1));
    for(int i=-4;i<=4;i+=4)for(int j=-4;j<=4;j+=4){
        m[4]=packed(i,j);
        REQUIRE(vote(1)&&dx==i&&dy==j);
    }
    m[4]=packed(-8,4);
    REQUIRE(!vote(1));
    REQUIRE(vote(3)&&dx==-4&&dy==4);
    REQUIRE(vote(3,-7,2)&&dx==0&&dy==0);
    REQUIRE(!vote(3,1));
    REQUIRE(!vote(3,0,0,128));
    m[11]=packed(0,4);
    REQUIRE(!vote(3,0,0,128));
    REQUIRE(vote(5,0,0,128)&&dx==-4&&dy==4);
    m[4]=packed(0,0,3073);
    REQUIRE(!vote(5));
    m[4]=packed(1,0);
    REQUIRE(!vote(6));
    m[4]=packed(0,0);
    REQUIRE(!vote(2,0,0,32,32));
    REQUIRE(!vote(2,0,0,64,64,7));
    REQUIRE(!vote(7));
    REQUIRE(!vkcf_phase_pick(m.data(),127,8,8,0,0,64,64,0,2,0,0,&dx,&dy));
    REQUIRE(!vkcf_phase_pick(m.data(),128,8,8,65,0,64,64,0,2,0,0,&dx,&dy));
    REQUIRE(!vkcf_phase_pick(m.data(),128,8,8,0,65,64,64,0,2,0,0,&dx,&dy));
    m[31]=packed(4,-4);
    REQUIRE(vkcf_phase_pick(m.data(),128,8,8,64,64,64,64,6,2,0,0,&dx,&dy)&&dx==4&&dy==-4);
    m[44]=3u; m[45]=2u;
    REQUIRE(vkcf_response_steps(m.data(),128,8,8,0,0,64,64,0,0)==2);
    REQUIRE(vkcf_response_steps(m.data(),128,8,8,0,0,128,64,0,0)==0);
    REQUIRE(vkcf_response_steps(m.data(),128,8,8,0,0,128,64,0,1)==1);
    m[45]=1u;
    REQUIRE(vkcf_response_steps(m.data(),128,8,8,0,0,128,64,0,1)==2);
    REQUIRE(!vkcf_response_steps(m.data(),128,8,8,0,0,128,64,1,1));
    REQUIRE(!vkcf_response_steps(m.data(),127,8,8,0,0,64,64,0,1));
    REQUIRE(!vkcf_response_steps(m.data(),128,8,8,0,0,64,64,7,1));
    m[44]=0x4003u;
    REQUIRE(!vkcf_response_steps(m.data(),128,8,8,0,0,64,64,0,1));
    auto grade=[&](uint32_t cost,unsigned w=32,unsigned cap=128){
        return vkcf_spatial_margin(m.data(),cap,8,8,32,32,w,32,cost);
    };
    m[44]=0x10000000u;
    m[45]=0x00080000u;
    REQUIRE(grade(768)==3&&grade(769)==2);
    REQUIRE(grade(1792)==2&&grade(1793)==1);
    REQUIRE(grade(3840)==1&&grade(3841)==0);
    REQUIRE(grade(1536,64)==1&&grade(1537,64)==0);
    REQUIRE(!grade(UINT32_MAX)&&!grade(0,32,127)&&!grade(0,128));
    m[45]=0;
    REQUIRE(!grade(0,64));
    REQUIRE(!vkcf_spatial_margin(nullptr,128,8,8,32,32,32,32,0));
    auto reverse=[&](uint32_t cost,uint64_t dist,unsigned w=32){
        return vkcf_motion_margin(m.data(),128,8,8,32,32,w,32,cost,dist);
    };
    m[44]=0x0f000000u;
    REQUIRE(reverse(4096,0)==6&&reverse(4095,0)==5);
    REQUIRE(reverse(2048,0)==5&&reverse(2047,0)==4);
    REQUIRE(reverse(1536,0)==4&&reverse(1535,0)==0);
    REQUIRE(reverse(4096,4000)==0&&reverse(UINT32_MAX,0)==0);
    REQUIRE(reverse(4000,UINT64_MAX)==0);
    m[45]=0x00ff0000u;
    REQUIRE(!reverse(4096,0,64));
    m.fill(0);m[56]=6;m[57]=5;m[4]=m[11]=packed(0,0);
    auto scout=[&](int dx,unsigned ref=0,unsigned cap=128){
        return vkcf_scout_grade(m.data(),cap,8,8,0,0,128,64,ref,dx,0);
    };
    REQUIRE(scout(8)==5 && !scout(9) && !scout(0,7) && !scout(0,0,127));
    m[57]=3;REQUIRE(!scout(0));m[56]=2;REQUIRE(scout(64)==2);
    m[11]=UINT32_MAX;REQUIRE(!scout(0));
    REQUIRE(!vkcf_scout_select(1,3,1,0)&&vkcf_scout_select(2,3,1,2));
    REQUIRE(!vkcf_scout_select(3,4,3,2)&&vkcf_scout_select(4,5,2,2));
    REQUIRE(!vkcf_scout_select(5,5,0,0)&&vkcf_scout_select(6,4,1,0));
    // Check identity, exact capacity, both references and one rounding
    // over a rectangular query that starts in the second row of tiles.
    std::array<uint32_t,1+VKCF_MOMENT_WORDS+19*4> data{};
    uint16_t planes[3]{};
    VkcfMomentSource id{};
    for(int k=0;k<3;k++){id.plane[k]=uintptr_t(planes+k);id.stride[k]=32+8*k;}
    data[8]=VKCF_RECON_TAG|VKCF_MOMENTS_PRESENT;
    memcpy(data.data()+13,&id,sizeof(id));
    auto stats=data.data()+13+VKCF_MOMENT_WORDS;
    for(unsigned i=0;i<16;i++){
        stats[4*i]=uint32_t(-int(i+1));stats[4*i+1]=4000+i;
        stats[4*i+2]=65;stats[4*i+3]=129;
    }
    VkcfCenterQuery query{};
    auto use=[&](int k,unsigned x,unsigned w,unsigned cap,unsigned mode=1){
        return vkcf_origin_query(data.data(),cap,32,32,x,8,w,16,planes,32,planes+k,32+8*k,mode,&query);
    };
    unsigned sse=0;
    REQUIRE(use(1,8,24,data.size()) && !query.audit && query.taps==0);
    REQUIRE(vkcf_origin_cost(&query,&sse)==1503 && sse==1503);
    REQUIRE(use(2,0,32,data.size(),2) && query.audit);
    REQUIRE(vkcf_origin_cost(&query,&sse)==32 && sse==65);
    REQUIRE(!use(2,0,32,data.size()-1) && !use(0,0,32,data.size()) && !use(1,7,16,data.size()));
    REQUIRE(!use(1,8,32,data.size()) && !use(2,0,32,data.size(),0));
    id.stride[2]++;memcpy(data.data()+13,&id,sizeof(id));
    REQUIRE(!use(2,0,32,data.size()));
    data[8]=VKCF_RECON_TAG;REQUIRE(!use(1,0,32,data.size()));
    return 0;
}
