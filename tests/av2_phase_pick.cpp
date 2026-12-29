#include "../codecs/av2/phase-pick.h"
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
    return 0;
}
