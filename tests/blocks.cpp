#include <vkcf/blocks.h>
#include <cstdint>
#include <cstdio>
#include <random>
#include <memory>
#include <vector>
#include <cstring>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"blocks line %d\n",__LINE__);return 1;}}while(0)

// Independent dense 64x64 matrix, signed 64-bit products for the reference.
static vkcf_result8 oracle(const int16_t* src,const vkcf_quant8& p){
    vkcf_result8 r{};
    constexpr int order[]={0,6,4,2,3,7,5,1};
    for(int k=0;k<64;k++){
        r.sad+=std::abs(src[k]);
        int mask=8*order[k/8]+order[k%8];
        int c=0;
        for(int i=0;i<64;i++){
            int parity=0;
            for(int t=i&mask;t;t&=t-1)parity^=1;
            c+=parity?-src[i]:src[i];
        }
        r.coeff[k]=c;
        int64_t mag=std::abs(c);
        r.satd+=uint32_t(mag);
        int j=k!=0;
        if(mag*16*(p.boost?9:1)>=int64_t(p.dequant[j])*(p.boost?10:1)){
            auto q=(mag+p.round[j])*p.quant[j]/1048576;
            auto dq=(q*p.dequant[j]+4)/8;
            r.q[k]=int(c<0?-q:q);r.dq[k]=int(c<0?-dq:dq);
        }
    }
    return r;
}
int main(){
    vkcf_blocks* raw=nullptr;
    CHECK(vkcf_blocks_open(&raw)==VKCF_OK);
    std::unique_ptr<vkcf_blocks,decltype(&vkcf_blocks_close)> p(raw,vkcf_blocks_close);
    std::mt19937 random(42);
    std::vector<int16_t> src(64*1024);
    for(unsigned i=0;i<src.size();i++)
        src[i]=i<64?0:i<128?1023:i<192?-1023:int(random()%2047)-1023;
    std::vector<vkcf_result8> result(1024);
    for(auto q:{vkcf_quant8{{7,12},{105300,71951},{120,265},0},
                vkcf_quant8{{2,5},{92124,54783},{142,302},1},
                vkcf_quant8{{65535,65535},{1048576,1048576},{65535,65535},0}}){
        CHECK(vkcf_blocks_run(raw,src.data(),1025,&q,result.data())==VKCF_INVALID);
        CHECK(vkcf_blocks_run(raw,src.data(),1024,&q,result.data())==VKCF_OK);
        for(int i=0;i<1024;i++){
            auto expected=oracle(src.data()+64*i,q);
            CHECK(!std::memcmp(&result[i],&expected,sizeof(expected)));
        }
        src[0]=1024;
        CHECK(vkcf_blocks_run(raw,src.data(),1,&q,result.data())==VKCF_INVALID);
        src[0]=0;
    }
    std::puts("3072 blocks, SAD, SATD, Hadamard, quant, dequant OK");
}
