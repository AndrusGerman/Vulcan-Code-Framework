#define NOMINMAX
#include "../codecs/av2/hooks.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <vector>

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
// Use distinct non-contiguous strides, nonuniform boundary rows and a
// 2-pixel tail on both axes. The old tile packer is the independent oracle.
template<int W=130,int H=122>
static bool frameTest(void* session,bool distinct,unsigned mode,bool reverse=false){
    constexpr int R=W+11,G=W+19,B=W+7,S=W+5,cols=(W+63)/64,rows=(H+8+63)/64,N=cols*rows;
    std::vector<uint16_t> initial(R*H),guide(G*H),source(S*H),above(B*2*rows),below(B*2*rows);
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        guide[y*G+x]=uint16_t((37*x+53*y+x*y*13)&1023);
        initial[y*R+x]=guide[y*G+x];
        source[y*S+x]=uint16_t((31*x+73*y)&1023);
    }
    if(distinct)initial[(H-1)*R+W-1]^=255;
    for(int i=0;i<B*2*rows;i++){
        above[i]=uint16_t((19*i+79)&1023);
        below[i]=uint16_t((17*i+31)&1023);
    }
    int16_t alpha[88],weights[264];
    int32_t bias[12]{};
    int coords[18][2]{};
    for(int k=0;k<18;k++){
        coords[k][0]=k<6?k+1:k>=12?1:0;
        coords[k][1]=k>=6&&k<12?k-5:k>=12?1:0;
    }
    for(int k=0;k<88;k++)alpha[k]=200;
    for(int k=0;k<264;k++)weights[k]=int16_t((k*7)%31-15);
    std::array<int8_t,4096> table;
    for(int k=0;k<4096;k++)table[k]=int8_t(k%61-30);
    std::vector<int64_t> cost[2][5];
    for(auto& run:cost)for(auto& sums:run)sums.resize(N);
    std::vector<int> flags(N);
    for(int n=0;n<N;n++)flags[n]=n%3!=1;
    std::vector<std::array<uint16_t,76*76>> tiles(N);
    for(int n=0;n<N;n++){
        int stripe=n/cols,x0=n%cols*64,y0=std::max(0,stripe*64-8);
        int w=std::min(64,W-x0),h=std::min(H,stripe*64+56)-y0;
        auto& tile=tiles[n];
        auto centre=tile.data()+6*76+6;
        for(int y=-6;y<h+6;y++)for(int x=-6;x<w+6;x++){
            int col=std::clamp(x0+x,0,W-1);
            centre[y*76+x]=y<0?above[(2*stripe+std::max(0,y+2))*B+col]:
                y>=h?below[(2*stripe+std::min(1,y-h))*B+col]:guide[(y0+y)*G+col];
        }
    }
    auto reference=initial;
    using Clock=std::chrono::steady_clock;
    for(int pass=0;pass<2;pass++){
        int frame=pass^int(reverse);
        auto rec=initial;
        const auto start=Clock::now();
        void* batch=vkcf_gdf_begin(session,1,alpha,weights,bias,table.data(),coords);
        if(!batch)return false;
        bool ok=true;
        if(frame){
            for(int stripes:{rows-1,rows})
                ok&=vkcf_gdf_frame(batch,W,H,guide.data(),G,rec.data(),R,source.data(),S,
                    above.data(),below.data(),B,stripes)==(stripes==rows);
        }
        for(int n=0;n<N;n++){
            int stripe=n/cols,x0=n%cols*64,y0=std::max(0,stripe*64-8);
            int w=std::min(64,W-x0),h=std::min(H,stripe*64+56)-y0;
            auto centre=tiles[n].data()+6*76+6;
            auto& sums=cost[frame];
            ok&=vkcf_gdf_unit(batch,w,h,centre,76,rec.data()+y0*R+x0,R,source.data()+y0*S+x0,S,
                nullptr,64,nullptr,32,&sums[0][n],&sums[1][n],&sums[2][n],&sums[3][n],&sums[4][n])==1;
        }
        const auto packed=Clock::now();
        vkcf_gdf_flush(batch);
        const auto scored=Clock::now();
        int result=vkcf_gdf_apply(batch,mode,3,N,flags.data(),cost[frame][0].data());
        if(result==1)vkcf_gdf_publish(batch);
        vkcf_gdf_end(batch);
        const auto end=Clock::now();
        if(W==3840){
            auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
            std::printf("%d,%d,%d,%.4f,%.4f,%.4f,%.4f\n",distinct,frame,pass,ms(start,packed),
                        ms(packed,scored),ms(scored,end),ms(start,end));
        }
        if(!ok||result!=1||rec==initial)return false;
        if(!pass)reference=rec;
        else if(reference!=rec)return false;
    }
    for(int i=0;i<5;i++)for(int n=0;n<N;n++)if(cost[0][i][n]!=cost[1][i][n])return false;
    return true;
}
int main(int argc,char** argv){
    if(argc>2||(argc==2&&std::strcmp(argv[1],"--4k")))return 2;
    SetEnvironmentVariableA("VKCF_AV2_GDF_PLANES","1");
    SetEnvironmentVariableA("VKCF_AV2_GDF_REUSE","1");
    void* s=vkcf_me_open(69,nullptr);
    if(!s)return 1;
    std::array<uint8_t,256*256> pixels{};
    std::array<uint32_t,512> field{};
    bool ok=vkcf_av2_field(s,pixels.data(),256,256,256,0,field.data(),512)==26;
    for(int e:{-128,-7,-2,2,5,127})for(unsigned k=1;k<=4;k++)
        for(unsigned m=1;m<=2;m++)ok=ok&&test(s,e,k,m,false);
    ok=ok&&test(s,67,4,2,true);
    for(unsigned m=1;m<=2;m++)for(bool distinct:{false,true})ok=ok&&frameTest(s,distinct,m);
    if(argc==2){
        std::puts("distinct,planes,order,pack_ms,score_ms,apply_ms,total_ms");
        for(int run=0;run<5;run++)for(bool distinct:{false,true})
            ok=ok&&frameTest<3840,2160>(s,distinct,1,run%2!=0);
    }
    if(vkcf_me_close(s)||!ok){std::fprintf(stderr,"GDF reuse failed\n");return 1;}
    return 0;
}
