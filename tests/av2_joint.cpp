#include "../codecs/av2/hooks.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <windows.h>

// Independent greedy reference, including lexicographic tie breaking, cyclic
// replacement, non-contiguous strengths and sums beyond the 32-bit range.
static bool exercise(void* s,unsigned rows,unsigned ny,unsigned nu,bool equal){
    constexpr unsigned width=16;
    const int y[]={0,2,3,5,6,7,9,10,11,13},uv[]={1,3,4,5,6,7,8,9,10,14};
    const int sizes[]={int(ny),int(nu)};
    std::vector<uint64_t> a(rows*width),b(rows*width);
    for(unsigned i=0;i<a.size();++i){
        a[i]=1500000000u+(equal?0u:(i*13099u^(i>>5))%997u);
        b[i]=1400000000u+(equal?0u:(i*7993u^(i>>3))%541u);
    }
    VkcfJoint out{};
    if(vkcf_joint(s,rows,width,a.data(),b.data(),y,uv,sizes,&out)!=1)return false;
    for(unsigned n=1;n<=8;++n){
        std::vector<unsigned> opts;
        uint64_t best=0;
        for(unsigned step=0;step<5*n;++step){
            if(opts.size()==n)opts.erase(opts.begin());
            std::vector<uint64_t> mins(rows,UINT64_MAX);
            auto cost=[&](unsigned row,unsigned option){
                return a[row*width+y[option/nu]]+b[row*width+uv[option%nu]];
            };
            for(auto id:opts)for(unsigned r=0;r<rows;r++)mins[r]=(std::min)(mins[r],cost(r,id));
            best=UINT64_MAX;
            unsigned winner=0;
            for(unsigned id=0;id<ny*nu;id++){
                uint64_t sum=0;
                for(unsigned r=0;r<rows;r++)sum+=(std::min)(mins[r],cost(r,id));
                if(sum<best){best=sum;winner=id;}
            }
            opts.push_back(winner);
        }
        if(best!=out.costs[n-1])return false;
        for(unsigned j=0;j<n;j++)
            if(out.y[n-1][j]!=y[opts[j]/nu]||out.uv[n-1][j]!=uv[opts[j]%nu])return false;
    }
    a[0]=UINT32_MAX;
    return vkcf_joint(s,rows,width,a.data(),b.data(),y,uv,sizes,&out)==0;
}
int main(){
    SetEnvironmentVariableA("VKCF_AV2_JOINT","1");
    void* s=vkcf_me_open(69,nullptr);
    if(!s)return 1;
    std::array<uint8_t,256*256> pixels{};
    std::array<uint32_t,512> data{};
    bool ok=vkcf_av2_field(s,pixels.data(),256,256,256,0,data.data(),512)==26 &&
        exercise(s,1,1,1,true)&&exercise(s,129,4,7,true)&&exercise(s,259,10,10,false)&&
        exercise(s,4096,2,3,false);
    if(vkcf_me_close(s)||!ok){std::fprintf(stderr,"CDEF joint search failed\n");return 1;}
    return 0;
}
