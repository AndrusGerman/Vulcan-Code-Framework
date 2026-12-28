// Build with the AVM headers and avm.lib from the decoder used in quality tests.
#include <avm/avm_decoder.h>
#include <avm/avmdx.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <fstream>
#include <iostream>
int main(int argc,char** argv){
    if(argc<2||argc>3)return 2;
    std::ifstream file(argv[1],std::ios::binary);
    char head[32];
    if(!file.read(head,sizeof head)||std::memcmp(head,"DKIF",4)||std::memcmp(head+8,"AV02",4))return 3;
    avm_codec_ctx_t dec{};
    avm_codec_dec_cfg_t cfg{};
    cfg.threads=2;
    if(avm_codec_dec_init(&dec,avm_codec_av2_dx(),&cfg,0))return 4;
    std::vector<uint8_t> data;
    unsigned count=0,master=0,incorrect=0;
    for(;;){
        uint8_t h[12];
        bool flush=file.peek()==EOF;
        if(!flush){
            if(!file.read(reinterpret_cast<char*>(h),12))return 5;
            uint32_t size=h[0]|h[1]<<8|h[2]<<16|uint32_t(h[3])<<24;
            if(!size||size>128*1024*1024)return 6;
            data.resize(size);
            if(!file.read(reinterpret_cast<char*>(data.data()),size))return 7;
        }
        if(avm_codec_decode(&dec,flush?nullptr:data.data(),flush?0:data.size(),nullptr)){
            std::cerr<<avm_codec_error(&dec)<<std::endl;return 8;
        }
        avm_codec_iter_t iter=nullptr;
        while(auto image=avm_codec_get_frame(&dec,&iter)){
            if(!count)std::printf("CICP %d/%d/%d range=%d depth=%u\n",image->cp,image->tc,image->mc,image->range,image->bit_depth);
            ++count;
            incorrect+=(image->cp!=9||image->tc!=16||image->mc!=9||image->range!=0||image->bit_depth!=10);
            for(unsigned i=0;;i++){
                auto m=avm_img_get_metadata(image,i);
                if(!m)break;
                if(m->type!=OBU_METADATA_TYPE_HDR_MDCV||m->sz!=24)continue;
                char hex[49]={};
                for(size_t j=0;j<m->sz;j++)std::snprintf(hex+2*j,3,"%02x",m->payload[j]);
                if(!master)std::printf("MDCV %s\n",hex);
                ++master;
                if(argc==3 && std::strcmp(hex,argv[2]))++incorrect;
            }
        }
        if(flush)break;
    }
    avm_codec_destroy(&dec);
    std::printf("frames=%u errors=%u mastering=%u\n",count,incorrect,master);
    return !count||incorrect||(argc==3&&!master);
}
