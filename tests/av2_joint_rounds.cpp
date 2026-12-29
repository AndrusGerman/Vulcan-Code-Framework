#include "../codecs/av2/joint.hpp"
#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>
#ifndef VKCF_SOFTWARE_TEST_ONLY
#error Joint test must use a CPU device
#endif
using namespace vkcf;
using av2::Joint;
static void check(bool ok){if(!ok)throw std::runtime_error("joint check");}
int main()try{
    constexpr unsigned offset=16;
    compute::Search g(true,(offset+72*4096)*4,Joint::outputBytes+64);
    vk::UniquePipeline pipe;
    std::mt19937 rng(297);
    std::vector<uint32_t> input(64*4096);
    unsigned rejects=0,tests=0,rounds=0,early=0;
    auto reject=[&](unsigned count,unsigned ny,unsigned nu,unsigned start=0){
        try{Joint::run(g,pipe,start,input.data(),count,ny,nu);}
        catch(const std::length_error&){++rejects;}
    };
    reject(0,1,1);reject(4097,1,1);reject(1,33,1);reject(1,1,0);reject(4096,32,32,offset+1);
    check(rejects==5);
    auto run=[&](unsigned blocks,unsigned ny,unsigned nu,unsigned pattern){
        for(unsigned i=0;i<(ny+nu)*blocks;++i){
            input[i]=pattern==0?0:pattern==1?rng()%5:pattern==2?0x7fffffffu-(rng()%200):
                     pattern==3?0x7fffffffu+(i>=ny*blocks):rng()%10000000;
        }
        auto out=static_cast<uint32_t*>(g.output.ptr);
        std::fill(out,out+g.outputCapacity/4,0xeaeaeaeau);
        unsigned actual=Joint::run(g,pipe,offset,input.data(),blocks,ny,nu);
        check(actual<=Joint::scheduled&&actual>=36);
        check(out[Joint::outputBytes/4]==0xeaeaeaeau);
        if(pattern==0||pattern==3)check(actual==43);
        // Exhaustive scalar reference. No early termination or prefix reuse.
        auto cost=[&](unsigned k,unsigned b){
            return input[(k/nu)*blocks+b]+input[(ny+k%nu)*blocks+b];
        };
        for(unsigned n=1;n<=8;++n){
            std::vector<unsigned> chosen;
            uint64_t best=0;
            for(unsigned step=0;step<5*n;++step){
                if(step>=n)chosen.erase(chosen.begin());
                std::vector<uint32_t> prev(blocks,UINT32_MAX);
                for(unsigned k:chosen)for(unsigned b=0;b<blocks;++b)
                    prev[b]=std::min(prev[b],cost(k,b));
                unsigned win=0;
                best=UINT64_MAX;
                for(unsigned k=0;k<ny*nu;++k){
                    uint64_t score=0;
                    for(unsigned b=0;b<blocks;++b)score+=std::min(prev[b],cost(k,b));
                    if(score<best){best=score;win=k;}
                }
                chosen.push_back(win);
            }
            auto slot=out+(n-1)*10;
            if(!std::equal(chosen.begin(),chosen.end(),slot)||best!=((uint64_t(slot[9])<<32)|slot[8])){
                std::fprintf(stderr,"Mismatch blocks=%u ny=%u nu=%u pattern=%u n=%u state=%u\n",
                    blocks,ny,nu,pattern,n,out[Joint::metadata+n-1]);
                throw std::runtime_error("joint winner or cost");
            }
        }
        ++tests;rounds+=actual;early+=actual<Joint::scheduled;
    };
    run(1,1,1,0);
    run(129,9,15,3);
    run(4096,3,2,2);
    run(7,32,32,1);
    run(133,16,8,4);
    run(257,3,5,4);
    for(unsigned i=0;i<10;++i)run(1+rng()%75,1+rng()%11,1+rng()%13,i%5);
    std::printf("Joint device=%s cases=%u rejected=%u early=%u rounds=%u exhaustive=%u\n",
                g.name.c_str(),tests,rejects,early,rounds,tests*Joint::exhaustive);
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"Joint error %s\n",e.what());return 1;}
