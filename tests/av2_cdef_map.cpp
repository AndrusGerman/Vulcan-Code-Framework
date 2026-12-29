#include "../codecs/av2/cdef-map.hpp"
#include <cstdio>
#include <random>
#include <vector>
#include <cstring>
#ifndef VKCF_SOFTWARE_TEST_ONLY
#error CDEF differential test must use a software ICD
#endif
using namespace vkcf;
using av2::CdefMap;
static void check(bool ok){if(!ok)throw std::runtime_error("invalid CDEF result");}
int main(int argc,char** argv)try{
    const bool full=argc==2&&!std::strcmp(argv[1],"--uhd");
    constexpr unsigned offset=64,maxW=3840;
    const unsigned maxH=full?2160:88;
    const unsigned input=offset+maxW*maxH*6;
    compute::Search g(true,input,CdefMap::required(maxW,maxH,true,true)+64);
    CdefMap map(g,g.outputCapacity-64);
    CdefMap isolated(g,g.outputCapacity-64,input);
    CdefMap stream(g,g.outputCapacity-64,input);
    stream.streamed=true;
    auto streamed=static_cast<uint32_t*>(stream.result(g));
    uint64_t streamedWords=0;
    auto separate=static_cast<uint32_t*>(isolated.result(g));
    check(separate!=g.output.ptr&&isolated.source(g,0,input)!=g.input.ptr);
    check(CdefMap::rowsFor(3840,2160,15)==6&&CdefMap::rowsFor(3840,2160,0)==6);
    check(CdefMap::rowsFor(3840,2160,2)==2&&CdefMap::rowsFor(8192,4320,0)==3);
    check(CdefMap::rowsFor(1920,1088,0)==0);
    unsigned rejects=0;
    auto reject=[&](auto fn){try{fn();}catch(const std::logic_error&){++rejects;}};
    reject([&]{map.run(g,input-4,8,8,1,true,true,1,1,4);});
    reject([&]{map.run(g,offset,16,9,1,true,true,1,1,4);});
    reject([&]{map.run(g,offset,16,8,1,false,true,1,1,4);});
    reject([&]{map.run(g,2,8,8,1,true,true,1,1,4);});
    reject([&]{map.run(g,offset,3840,2168,1,true,true,1,1,4);});
    reject([&]{map.run(g,offset,8,8,1,true,true,1,1,4,9);});
    reject([&]{isolated.source(g,4,input);});
    reject([&]{isolated.source(g,1,4);});
    reject([&]{isolated.source(g,0,0);});
    reject([&]{isolated.run(g,offset,8,8,1,true,true,1,1,4,1,true);});
    isolated.compact=true;
    reject([&]{isolated.run(g,offset,8,8,1,true,true,1,1,4,0);});
    reject([&]{isolated.run(g,offset,8,8,1,true,true,0,1,4,4);});
    reject([&]{isolated.run(g,offset,8,8,1,true,true,1,2,4,4);});
    reject([&]{isolated.run(g,offset,8,8,1,true,true,1024,1,4,4);});
    isolated.compact=false;
    reject([&]{stream.run(g,0,8,8,1,true,true,1,1,4,0);});
    map.streamed=true;
    reject([&]{map.run(g,0,8,8,1,true,true,1,1,4,1);});
    map.streamed=false;
    reject([&]{CdefMap::Spans s;s.add(4,12,16);s.add(8,16,16);});
    reject([&]{CdefMap::Spans s;s.add(0,18,16);});
    check(rejects==18&&map.submits==0&&isolated.submits==0&&stream.submits==0);
    uint64_t compactWords=0,saved=0;
    std::mt19937 rng(288);
    auto pixels=static_cast<uint16_t*>(g.input.ptr);
    auto out=static_cast<uint32_t*>(g.output.ptr);
    uint64_t checked=0,fusedChecks=0;
    for(unsigned w:{8u,136u,3840u}){
        unsigned h=w==8?8:(w==3840?maxH:88);
        for(unsigned i=0;i<input/2;++i)pixels[i]=uint16_t(rng()%1024);
        for(unsigned level:{1u,2u,3u,4u,5u,6u,7u}){
            if(full&&w==3840&&level!=3&&level!=4)continue;
            const bool luma=level>1,chroma=level>2;
            const unsigned mask=level==4?0x15b:level==5?1:1023,uv=level==4?0x281:level==5?3:1023;
            const int damping=3+level%4;
            if(level==6)std::fill(pixels,pixels+input/2,uint16_t(512));
            if(level==7)for(unsigned i=0;i<input/2;i++)pixels[i]=uint16_t((i%13<6)?1023:0);
            const unsigned bytes=CdefMap::required(w,h,luma,chroma);
            std::memset(out,0xaa,g.outputCapacity);
            map.run(g,offset,w,h,0,luma,chroma,mask,uv,damping,0,true);
            std::vector<uint32_t> expected(out,out+bytes/4);
            if(luma){
                // The identity trial has exact SSE, independent of directional scoring.
                for(unsigned y=0;y<h;y+=8)for(unsigned x=0;x<w;x+=8){
                    unsigned sse=0;
                    for(unsigned j=0;j<8;j++)for(unsigned i=0;i<8;i++){
                        auto p=pixels+offset/2+(y+j)*w+x+i;
                        int diff=p[0]-p[w*h];
                        sse+=diff*diff;
                    }
                    check(expected[w*h/64+10*((y/8)*(w/8)+x/8)]==sse);
                }
            }
            const unsigned sourceSize=w*h*(chroma?6u:luma?4u:2u);
            // Use distinct offsets. Destroy the shared copy before dispatch,
            // then require every byte of shared scratch to stay untouched.
            unsigned pos=level%2?0:offset;
            auto staged=isolated.source(g,pos,sourceSize);
            std::memcpy(staged,pixels+offset/2,sourceSize);
            std::memset(pixels+offset/2,0xef,sourceSize);
            std::memset(out,0xab,g.outputCapacity);
            for(unsigned pack:{0u,8u}){
                if(full&&w==3840&&!pack)continue;
                auto u=isolated.uploads,c=isolated.copies;
                auto sent=isolated.uploadedBytes;
                std::memset(separate,0xbc,isolated.capacity);
                isolated.run(g,pos,w,h,6,luma,chroma,mask,uv,damping,pack);
                check(!std::memcmp(separate,expected.data(),bytes));
                if(bytes<isolated.capacity)check(separate[bytes/4]==0xbcbcbcbc);
                check(isolated.uploads==u+1&&isolated.copies==c+1&&isolated.uploadedBytes==sent+sourceSize);
            }
            // The oracle is the earlier separate-pass GPU layout. Traverse
            // the dense words in natural order without using shader indices.
            isolated.compact=true;
            std::memset(separate,0xbd,isolated.capacity);
            const auto copied=isolated.copiedBytes,dense=isolated.denseBytes;
            isolated.run(g,pos,w,h,6,luma,chroma,mask,uv,damping,4);
            const unsigned blocks=w*h/64;
            unsigned index=0;
            for(unsigned k=0;k<bytes/4;++k){
                if(k>=blocks){
                    unsigned active=k<11*blocks?mask:uv;
                    if(!(active&(1u<<((k-blocks)%10))))continue;
                }
                check(separate[index++]==expected[k]);
            }
            check(isolated.resultBytes==4*index&&isolated.copiedBytes==copied+4*index&&
                  isolated.denseBytes==dense+bytes);
            if(4*index<isolated.capacity)check(separate[index]==0xbdbdbdbd);
            if(level==4||level==5)check(4*index<bytes);
            compactWords+=index;saved+=bytes-4*index;
            isolated.compact=false;
            // Use a different allocation, so a full upload cannot hide missing
            // rows. The first run includes the smallest possible chroma band.
            std::memcpy(stream.source(g,pos,sourceSize),staged,sourceSize);
            for(unsigned pack:{1u,2u,4u}){
                if(full&&w==3840&&pack==1)continue;
                const unsigned rows=pack==1?1u:6u;
                stream.compact=pack!=2;
                const unsigned len=stream.compact?4*index:bytes;
                const auto prev=stream.submits;
                const auto up=stream.uploadedBytes,down=stream.copiedBytes;
                std::memset(streamed,0xbe,stream.capacity);
                stream.run(g,pos,w,h,rows,luma,chroma,mask,uv,damping,pack);
                check(stream.resultBytes==len&&stream.uploadedBytes-up==sourceSize&&stream.copiedBytes-down==len);
                check(stream.submits-prev==(h/8+rows*pack-1)/(rows*pack));
                check(stream.uploadCommands==stream.submits&&stream.readbackCommands==stream.submits);
                check(!std::memcmp(streamed,stream.compact?separate:expected.data(),len));
                if(len<stream.capacity)check(streamed[len/4]==0xbebebebe);
                streamedWords+=len/4;
            }
            check(std::all_of(out,out+g.outputCapacity/4,[](uint32_t v){return v==0xabababab;}));
            check(std::all_of(pixels+offset/2,pixels+(offset+sourceSize)/2,[](uint16_t v){return v==0xefef;}));
            std::memcpy(pixels+offset/2,staged,sourceSize);
            for(unsigned rows:{1u,6u})for(unsigned pack:{0u,1u,4u,8u}){
                if(full&&w==3840&&(rows==1||pack!=8))continue;
                auto bands=map.bands,dispatches=map.dispatches;
                auto n=map.submits,c=map.copies;
                auto b=map.copiedBytes;
                std::memset(out,0xbb,g.outputCapacity);
                map.run(g,offset,w,h,rows,luma,chroma,mask,uv,damping,pack);
                if(std::memcmp(out,expected.data(),bytes)){
                    for(unsigned k=0;k<bytes/4;k++)if(out[k]!=expected[k]){
                        std::fprintf(stderr,"w=%u h=%u level=%u pack=%u word=%u actual=%u expected=%u\n",
                                     w,h,level,pack,k,out[k],expected[k]);
                        return 2;
                    }
                }
                check(out[bytes/4]==0xbbbbbbbb&&out[g.outputCapacity/4-1]==0xbbbbbbbb);
                check(map.copies==c+1&&map.copiedBytes==b+bytes&&map.pendingRows==0);
                const unsigned nb=(h/8+rows-1)/rows,size=std::max(1u,pack);
                check(map.submits==n+(nb+size-1)/size&&map.bands==bands+nb);
                check(map.dispatches-dispatches==nb*(pack?1u:1u+unsigned(luma)+unsigned(chroma)));
                if(pack)fusedChecks+=bytes/4;
                if(w==3840&&h==2160)std::printf("UHD bands=%u submits=%u dispatches=%llu\n",nb,map.submits-n,
                                               (unsigned long long)(map.dispatches-dispatches));
                checked+=bytes/4;
            }
        }
    }
    std::printf("Streamed values=%llu maps=%u commands=%u peak_up=%u peak_down=%u\n",
                (unsigned long long)streamedWords,stream.copies,stream.submits,stream.peakUpload,stream.peakReadback);
    std::printf("Dedicated uploads=%u bytes=%llu copies=%u\n",isolated.uploads,
                (unsigned long long)isolated.uploadedBytes,isolated.copies);
    std::printf("Compact words=%llu saved=%llu\n",(unsigned long long)compactWords,(unsigned long long)saved);
    std::printf("Fused values=%llu\n",(unsigned long long)fusedChecks);
    std::printf("%s checked=%llu copies=%u bytes=%llu rejects=%u\n",g.name.c_str(),
                (unsigned long long)checked,map.copies,(unsigned long long)map.copiedBytes,rejects);
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"CDEF: %s\n",e.what());return 1;}
