#include "../codecs/av2/hooks.h"
#include <array>
#include <cstdio>
#include <windows.h>

static bool run(unsigned mode){
    char opt[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_TIP",opt);
    void* s=vkcf_me_open(69,nullptr);
    if(!s)return false;
    constexpr unsigned w=256,h=256,p=w+9;
    std::array<uint8_t,w*h> pix{};
    std::array<uint32_t,w*h/128> field{};
    std::array<uint32_t,w*h/32> mv{};
    std::array<uint16_t,p*h> src{},a{},b{};
    bool ok=vkcf_tip_enabled(s)&&vkcf_av2_field(s,pix.data(),w,w,h,0,field.data(),field.size())==26;
    auto probe=[&]{return vkcf_tip_probe(s,w,h,src.data(),p,a.data(),p,b.data(),p,mv.data(),1);};
    // Identical references imply zero benefit. Audit must leave TIP enabled.
    ok&=probe()==(mode==2?0:1);
    src.fill(512);b.fill(1023);
    ok&=probe()==0;
    for(unsigned i=0;i<src.size();i++){
        src[i]=(i*2957u+(i>>3))%1024;
        a[i]=(i*2287u^(i>>5))%1024;
        b[i]=(i*9901u+(i>>6))%1024;
    }
    for(unsigned i=0;i<mv.size();i++)mv[i]=i*14660917u;
    mv[0]=0x80008000;mv[1]=0x7fff7fff;
    mv[2]=0xfff9fff7;mv[3]=0x00010007;
    const auto result=probe();
    if(mode==2)ok&=result==0;
    ok&=!vkcf_tip_probe(s,w,h,src.data(),w-1,a.data(),p,b.data(),p,mv.data(),1);
    ok&=!vkcf_tip_probe(s,w,h-1,src.data(),p,a.data(),p,b.data(),p,mv.data(),1);
    ok&=!vkcf_tip_probe(s,w,h,src.data(),p,a.data(),p,b.data(),p,nullptr,1);
    return !vkcf_me_close(s)&&ok;
}
int main(){
    if(!run(2)||!run(1)||!run(3)){std::fprintf(stderr,"TIP probe failed\n");return 1;}
    return 0;
}
