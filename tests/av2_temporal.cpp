#include "../codecs/av2/hooks.h"
#include <nlohmann/json.hpp>
#include <array>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>
#include <windows.h>

// Exercise both shader paths through SVT's split-plane interface. The audit
// compares every sample and vector here, including the partial edge tiles.
static bool exercise(int mode,unsigned profile=0) {
    const char env[]={char('0'+profile),0};
    SetEnvironmentVariableA("VKCF_AV2_TF_PROFILE",env);
    constexpr unsigned w=120,h=76,tiles=((w+15)/16)*((h+15)/16);
    std::string file="tf-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(mode)+".json";
    void* session=vkcf_me_open(mode,file.c_str());
    if(!session)return false;
    VkcfTfPic pics[5]{};
    std::vector<uint8_t> hi[5][3],lo[5][3];
    std::vector<uint16_t> dst[3];
    std::mt19937 rng(724);
    for(unsigned f=0;f<5;f++)for(unsigned c=0;c<3;c++){
        auto stride=pics[f].stride[c]=(w>>unsigned(c!=0))+12;
        unsigned size=stride*(h>>unsigned(c!=0));
        hi[f][c].resize(size);lo[f][c].resize(size/4);
        for(auto& b:hi[f][c])b=uint8_t(100+rng()%11);
        for(auto& b:lo[f][c])b=uint8_t(rng());
        pics[f].hi[c]=hi[f][c].data();
        pics[f].lo[c]=lo[f][c].data();
        if(!f){
            dst[c].resize(size,65535);
            pics[f].dst[c]=dst[c].data();
        }
    }
    std::array<uint32_t,tiles*2> out{};
    vkcf_av2_field(session,pics[0].hi[0],pics[0].stride[0],w,h,0,out.data(),out.size());
    unsigned x=0,y=0,checks=0;
    bool ok=true;
    for(unsigned n=1;n<=4;n++){
        unsigned chroma=n%2==0;
        if(vkcf_av2_temporal(session,pics,n,w,h,chroma,&x,&y)!=0)ok=false;
        checks+=tiles*n+w*h+(chroma?w*h/2:0);
    }
    if(vkcf_me_close(session))return false;
    nlohmann::json j;
    {std::ifstream in(file);in>>j;}
    std::filesystem::remove(file);
    const auto& tf=j.at("tf_gpu");
    return ok && tf.at("profile")==profile && tf.at("calls")==4 && tf.at("references")==10 && tf.at("checked")==checks &&
           tf.at("differences")==0 && x==0 && y==0;
}
int main(){
    if(!exercise(15))return 1;
    for(unsigned p=0;p<=3;p++)if(!exercise(30,p))return 2+int(p);
    return 0;
}
