#include "../codecs/av2/hooks.h"
#include <array>
#include <atomic>
#include <thread>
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
static bool mapTest(unsigned mode){
    char value[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_RECON",value);
    SetEnvironmentVariableA("VKCF_AV2_TIP","3");
    void* s=vkcf_me_open(69,nullptr);
    if(!s)return false;
    constexpr unsigned w=128,h=128,pitch=w/16,rows=h/16;
    std::array<uint8_t,w*h> pix{};
    std::array<uint32_t,w*h/128> field{};
    std::array<uint32_t,w*h/32> mv{};
    std::array<uint16_t,w*h> src{},a{},b{};
    std::array<uint32_t,2+pitch*rows> map{};
    bool ok=vkcf_av2_field(s,pix.data(),w,w,h,0,field.data(),field.size())==26;
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        const unsigned q=((x/8)&1)+2*((y/8)&1);
        a[y*w+x]=b[y*w+x]=q==0?2:q==1?4:q==2?8:9;
    }
    auto probe=[&](unsigned n){return vkcf_tip_map(s,w,h,src.data(),w,a.data(),w,b.data(),w,mv.data(),1,map.data(),n,rows);};
    map.back()=0xabcdu;
    ok&=probe(pitch-1)&&!map[0];
    ok&=probe(pitch)&&map.back()==0xabcdu;
    const bool live=(mode&1u)!=0;
    ok&=map[0]==(live?(VKCF_RECON_TAG|(mode<<2)):0u);
    const unsigned expected=(((mode-1)&2)?0x17u:0x13u)|(mode>=5?0xfff00u:0u);
    for(unsigned i=1;i<=pitch*rows;i++)ok&=map[i]==(live?expected:0u);
    for(unsigned i=0;i<mv.size();i++)mv[i]=i*36789431u;
    for(unsigned i=0;i<src.size();i++)src[i]=(i*3455u^(i>>3))%1024;
    probe(pitch);
    SetEnvironmentVariableA("VKCF_AV2_RECON",nullptr);
    return !vkcf_me_close(s)&&ok;
}
struct RowTest {
    std::array<std::atomic<unsigned>,271> seen{};
    std::atomic<unsigned> invalid{0};
    unsigned workers,rows;
    static void visit(void* opaque,unsigned id,unsigned begin,unsigned end){
        auto& t=*static_cast<RowTest*>(opaque);
        if(id>=t.workers||begin>=end||end>t.rows){++t.invalid;return;}
        for(unsigned i=begin;i<end;i++)++t.seen[i];
    }
};
static bool rowTest(){
    SetEnvironmentVariableA("VKCF_AV2_ROWS","4");
    void* session=vkcf_me_open(71,nullptr);
    void* cpu=vkcf_me_open(0,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_ROWS",nullptr);
    if(!session||!cpu||vkcf_tip_workers(session)!=4||vkcf_tip_workers(cpu))return false;
    std::atomic<bool> ok{true};
    auto run=[&]{
        for(unsigned j=1;j<=64;j++){
            RowTest t{};t.workers=4;t.rows=j*53%271+1;
            vkcf_tip_rows(session,t.rows,&RowTest::visit,&t);
            if(t.invalid)ok=false;
            for(unsigned i=0;i<t.rows;i++)if(t.seen[i]!=1)ok=false;
        }
    };
    std::thread other(run);
    run();other.join();
    const int closed=vkcf_me_close(session)|vkcf_me_close(cpu);
    return ok&&!closed;
}
static bool budgetTest(){
    SetEnvironmentVariableA("VKCF_AV2_LOCAL","3");
    SetEnvironmentVariableA("VKCF_AV2_BUDGET","1");
    void* direct=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_BUDGET","2");
    void* audit=vkcf_me_open(71,nullptr);
    void* cpu=vkcf_me_open(0,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_LOCAL",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_BUDGET",nullptr);
    const uint32_t token=0xb1000000u|(85u<<12)|0x632u;
    const bool ok=direct&&audit&&cpu&&
        vkcf_budget_delta(direct,token,3,1,20)==2&&vkcf_budget_delta(direct,token,4,1,20)==3&&
        vkcf_budget_delta(direct,token,5,0,20)==6&&vkcf_budget_delta(direct,token,5,0,1)==1&&
        !vkcf_budget_delta(direct,token,2,1,20)&&!vkcf_budget_delta(direct,0,5,0,20)&&
        !vkcf_budget_delta(audit,token,5,0,20)&&!vkcf_budget_delta(cpu,token,5,0,20);
    const int closed=vkcf_me_close(cpu)|vkcf_me_close(direct)|vkcf_me_close(audit);
    return ok&&!closed;
}
static bool lrTest(unsigned mode){
    char opt[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_LR",opt);
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_LR",nullptr);
    if(!s)return false;
    constexpr unsigned w=128,h=128,p=w+3;
    std::array<uint8_t,w*h> pix{};
    std::array<uint32_t,w*h/128> field{};
    std::array<uint16_t,p*h> src{},rec{};
    bool ok=vkcf_av2_field(s,pix.data(),w,w,h,0,field.data(),field.size())==26;
    ok&=vkcf_lr_probe(s,rec.data(),p,src.data(),p,w,h)==((mode&1)?3:2);
    ok&=!vkcf_lr_probe(s,rec.data(),w-1,src.data(),p,w,h);
    ok&=!vkcf_lr_probe(s,rec.data(),p,src.data(),p,w-1,h);
    // Checkerboard with a flat source: smoothing strictly lowers error.
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        rec[y*p+x]=(x+y)&1?520:504;
        src[y*p+x]=512;
    }
    ok&=vkcf_lr_probe(s,rec.data(),p,src.data(),p,w,h)==1;
    for(unsigned i=0;i<src.size();i++){
        src[i]=((i*997)^(i>>7))%1024;
        rec[i]=((i*673)^(i>>4))%1024;
    }
    ok&=vkcf_lr_probe(s,rec.data(),p,src.data(),p,w,h)!=0;
    return !vkcf_me_close(s)&&ok;
}
static bool isolation(){
    SetEnvironmentVariableA("VKCF_AV2_PLANES","1");
    SetEnvironmentVariableA("VKCF_AV2_TIP","4");
    void* bypass=vkcf_me_open(71,nullptr);
    void* cpu=vkcf_me_open(0,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_PLANES","0");
    SetEnvironmentVariableA("VKCF_AV2_TIP","1");
    void* active=vkcf_me_open(71,nullptr);
    bool ok=bypass&&cpu&&active&&vkcf_tip_bypass(bypass)&&!vkcf_tip_enabled(bypass)&&
        !vkcf_tip_bypass(active)&&vkcf_tip_enabled(active)&&!vkcf_tip_bypass(cpu)&&!vkcf_tip_enabled(cpu)&&
        vkcf_planes_enabled(bypass)&&!vkcf_planes_enabled(active)&&!vkcf_planes_enabled(cpu);
    vkcf_planes_saved(bypass,0,128,96);
    vkcf_planes_saved(active,0,128,96);
    vkcf_planes_saved(cpu,1,128,96);
    vkcf_planes_saved(bypass,2,128,96);
    const int closed=vkcf_me_close(active)|vkcf_me_close(bypass)|vkcf_me_close(cpu);
    return ok&&!closed;
}
static bool mosaicTest(unsigned mode){
    const char opt[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_LOCAL","3");
    SetEnvironmentVariableA("VKCF_AV2_MOSAIC",opt);
    void* s=vkcf_me_open(71,nullptr);
    if(!s)return false;
    std::array<uint32_t,512> map{};
    for(unsigned i=0;i<16;i++){
        map[144+i]=0xc5000000u+16+32*16+1024*16;
        map[256+(i/4)*64+(i%4)*4]=0x30180;
    }
    auto decide=[&](unsigned layer){return vkcf_mosaic_pd0(s,map.data(),16,16,0,0,256,layer);};
    bool ok=!decide(0)&&decide(1)==((mode&1)?65536:0);
    ok&=!vkcf_mosaic_pd0(s,map.data(),16,16,64,0,256,2);
    map[256+3*64+12]=64;
    ok&=!decide(1)&&decide(2)==((mode&1)?0x18000:0);
    map[159]=0xc5000000u+10+32*4;
    ok&=decide(2)==(mode==3?0x18000:0);
    map[159]=0;
    ok&=!decide(2);
    map[159]=0xc5000000u+16+32*12+1024*13;
    ok&=!decide(2);
    SetEnvironmentVariableA("VKCF_AV2_MOSAIC",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_LOCAL",nullptr);
    return !vkcf_me_close(s)&&ok;
}
static bool momentTest(unsigned mode){
    SetEnvironmentVariableA("VKCF_AV2_TIP","3");
    SetEnvironmentVariableA("VKCF_AV2_RECON","1");
    SetEnvironmentVariableA("VKCF_AV2_MOMENTS",mode==1?"1":"2");
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_MOMENTS",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_RECON",nullptr);
    if(!s)return false;
    constexpr unsigned w=128,h=128,p=w+5,cells=w*h/256,words=1+17*cells+VKCF_MOMENT_WORDS;
    std::array<uint8_t,w*h> data{};
    std::array<uint32_t,2*cells> field{};
    std::array<uint32_t,w*h/32> mv{};
    std::array<uint16_t,p*h> src{},a{},b{};
    std::array<uint32_t,words+1> map{};
    for(unsigned i=0;i<p*h;i++){
        src[i]=i<8*p?1023:((i*1723)^(i>>2))&1023;
        a[i]=i<8*p?0:1023;
        b[i]=i<8*p?1023:0;
    }
    for(unsigned i=0;i<mv.size();i++)mv[i]=i*413351u;
    bool ok=vkcf_tip_moments(s)==mode&&vkcf_av2_field(s,data.data(),w,w,h,0,field.data(),field.size())==26;
    auto run=[&](unsigned n){
        vkcf_tip_extended(s,w,h,src.data(),p,a.data(),p,b.data(),p,mv.data(),1,map.data(),w/16,h/16,n);
    };
    map.fill(0xdeadbeef);
    run(cells);
    ok&=map[0]==0xdeadbeef;
    run(words-1);
    ok&=map[0]==(VKCF_RECON_TAG|4u)&&map[1+cells]==0xdeadbeef;
    run(words);
    ok&=map.back()==0xdeadbeef&&map[0]==(VKCF_RECON_TAG|4u|VKCF_MOMENTS_PRESENT|
        (mode==2?VKCF_MOMENTS_AUDIT:0u));
    for(unsigned y=0;y<h;y+=8)for(unsigned x=0;x<w;x+=8)for(unsigned r=0;r<2;r++){
        int sum=0,sse=0;
        for(unsigned j=0;j<8;j++)for(unsigned i=0;i<8;i++){
            const unsigned k=(y+j)*p+x+i;
            const int delta=int(r?b[k]:a[k])-src[k];
            sum+=delta;sse+=delta*delta;
        }
        const unsigned pos=1+cells+VKCF_MOMENT_WORDS+4*(y/8*(w/8)+x/8)+2*r;
        ok&=map[pos]==uint32_t(sum)&&map[pos+1]==uint32_t(sse);
    }
    return !vkcf_me_close(s)&&ok;
}
static bool splitTest(unsigned mode){
    const char opt[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_LOCAL","3");
    SetEnvironmentVariableA("VKCF_AV2_SPLIT",opt);
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_SPLIT",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_LOCAL",nullptr);
    if(!s)return false;
    std::array<uint32_t,512> map{};
    for(unsigned i=0;i<16;i++)map[144+i]=0xc5f80000u|(3u<<15)|(3u<<17);
    auto close=[&](unsigned side,unsigned layer=5,unsigned highest=1,unsigned band=2){
        return vkcf_close_split(s,map.data(),16,16,0,0,side,layer,highest,band,1);
    };
    const unsigned live=mode&1u;
    bool ok=!close(8)&&!close(256)&&!close(16)&&!close(64,2,0)&&!close(64,5,1,0);
    map[256]=31u<<10;
    ok&=close(16)==live&&close(32)==live&&close(64,3,0)==live&&close(128)==live;
    ok&=close(64,5,1,1)==unsigned(mode==3);
    map[149]&=~(1u<<22);
    ok&=!close(128)&&close(64)==live;
    map[144]&=~(1u<<20);
    ok&=!close(64)&&close(32)==live;
    map[144]&=~(1u<<23);
    ok&=!close(32);
    ok&=!vkcf_close_split(s,map.data(),16,16,240,0,32,5,1,2,0);
    return !vkcf_me_close(s)&&ok;
}
static bool planTest(unsigned mode){
    const char opt[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_LOCAL","3");
    SetEnvironmentVariableA("VKCF_AV2_PLAN",opt);
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_PLAN",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_LOCAL",nullptr);
    if(!s)return false;
    std::array<uint32_t,256> map{};
    for(unsigned i=0;i<16;i++)map[144+i]=0xc5000000u|(2u<<15)|(3u<<17);
    auto decide=[&](unsigned w,unsigned layer,unsigned highest){
        return vkcf_plan_pd1(s,map.data(),16,16,0,0,w,128,layer,highest);
    };
    const bool live=mode&1u;
    bool ok=!decide(32,1,0)&&!decide(16,5,1)&&!decide(257,5,1);
    ok&=decide(256,5,1)==(live?(mode==3?3u:2u):0u);
    ok&=decide(256,2,0)==unsigned(mode==3);
    ok&=decide(256,3,0)==(live?(mode==3?2u:1u):0u);
    map[149]=0xc5000000u|(1u<<15)|(1u<<17);
    ok&=decide(128,5,1)==unsigned(live);
    map[149]=0;
    ok&=!decide(128,5,1);
    ok&=decide(64,5,1)==(live?(mode==3?3u:2u):0u);
    ok&=!vkcf_plan_pd1(s,map.data(),16,16,248,0,32,64,5,1);
    return !vkcf_me_close(s)&&ok;
}
int main(){
    for(unsigned i=1;i<=4;i++)if(!splitTest(i)){std::fprintf(stderr,"Split mask %u failed\n",i);return 1;}
    for(unsigned i=1;i<=4;i++)if(!planTest(i)){std::fprintf(stderr,"PD1 plan %u failed\n",i);return 1;}
    if(!momentTest(1)||!momentTest(2)){std::fprintf(stderr,"TIP moments failed\n");return 1;}
    for(unsigned i=1;i<=4;i++)if(!mosaicTest(i)){std::fprintf(stderr,"Partition map %u failed\n",i);return 1;}
    for(unsigned i=1;i<=4;i++)if(!lrTest(i)){std::fprintf(stderr,"LR probe %u failed\n",i);return 1;}
    for(unsigned i=1;i<=8;i++)if(!mapTest(i)){std::fprintf(stderr,"map %u failed\n",i);return 1;}
    if(!rowTest()||!budgetTest()||!isolation()||!run(2)||!run(1)||!run(3)){std::fprintf(stderr,"TIP probe failed\n");return 1;}
    return 0;
}
