#define NOMINMAX
#include "../codecs/av2/hooks.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstdio>

static bool test(void* session,int error,unsigned scale,unsigned mode,bool split){
    int16_t alpha[88]{},weights[264]{};
    int32_t bias[12]{};
    int coords[18][2]{};
    std::array<int8_t,4096> lut;
    lut.fill(int8_t(error));
    std::array<uint16_t,76*76> guide{};
    using Image=std::array<uint16_t,70*66>;
    std::array<Image,3> recon{};
    for(unsigned u=0;u<recon.size();u++)for(unsigned k=0;k<recon[u].size();k++)
        recon[u][k]=uint16_t((k*37+u*337)%1024);
    auto expected=recon;
    int64_t cost[5][2]{};
    // The first unit is disabled for mode 2. The next two share a block flag.
    const int flags[2]={0,1};
    const unsigned width[3]={64,62,2},height[3]={64,10,2};
    void* batch=vkcf_gdf_begin(session,1,alpha,weights,bias,lut.data(),coords);
    if(!batch)return false;
    bool ok=vkcf_gdf_resident(batch)!=0;
    const int delta=(error<0?-1:1)*((std::abs(error)*int(scale)+2)/4);
    for(unsigned u=0;u<3;u++){
        unsigned b=u!=0;
        ok&=vkcf_gdf_unit(batch,width[u],height[u],guide.data()+6*76+6,76,recon[u].data(),70,guide.data(),76,
            nullptr,64,nullptr,32,&cost[0][b],&cost[1][b],&cost[2][b],&cost[3][b],&cost[4][b])!=0;
        if(split&&u==0)vkcf_gdf_flush(batch);
        if(!split&&(mode==1||flags[b]))
            for(unsigned y=0;y<height[u];y++)for(unsigned x=0;x<width[u];x++){
                auto& v=expected[u][70*y+x];
                v=uint16_t(std::clamp(int(v)+delta,0,1023));
            }
    }
    vkcf_gdf_flush(batch);
    int result=vkcf_gdf_apply(batch,mode,scale,2,flags,cost[0]);
    ok&=result==(split?0:1);
    if(result==1)vkcf_gdf_publish(batch);
    vkcf_gdf_end(batch);
    return ok&&recon==expected;
}
int main(){
    SetEnvironmentVariableA("VKCF_AV2_GDF_REUSE","1");
    void* s=vkcf_me_open(69,nullptr);
    if(!s)return 1;
    std::array<uint8_t,256*256> pixels{};
    std::array<uint32_t,512> field{};
    bool ok=vkcf_av2_field(s,pixels.data(),256,256,256,0,field.data(),512)==26;
    for(int e:{-128,-7,-2,2,5,127})for(unsigned k=1;k<=4;k++)
        for(unsigned m=1;m<=2;m++)ok=ok&&test(s,e,k,m,false);
    ok=ok&&test(s,67,4,2,true);
    if(vkcf_me_close(s)||!ok){std::fprintf(stderr,"GDF reuse failed\n");return 1;}
    return 0;
}
