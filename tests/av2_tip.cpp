#include "../codecs/av2/hooks.h"
#include "../codecs/av2/gate.hpp"
#include <algorithm>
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
static bool projectedTest(){
    SetEnvironmentVariableA("VKCF_AV2_TIP","2");
    SetEnvironmentVariableA("VKCF_AV2_TIP8","2");
    SetEnvironmentVariableA("VKCF_AV2_ROWS","2");
    auto s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_TIP8",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_ROWS",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_TIP",nullptr);
    if(!s)return false;
    constexpr int w=128,h=128,p=w+9,n=w*h/64;
    std::array<uint8_t,w*h> data{};
    std::array<uint32_t,2*n> field{},mv{};
    std::array<uint32_t,n+1> result{};
    std::array<uint16_t,p*h> src{},a{},b{};
    VkcfTip8 t{};
    t.mv=mv.data();t.result=result.data();t.capacity=n-1;
    bool ok=vkcf_tip8_policy(s)==2&&vkcf_av2_field(s,data.data(),w,w,h,0,field.data(),field.size())==26;
    auto run=[&]{
        vkcf_tip_predict(s,w,h,src.data(),p,a.data(),p,b.data(),p,mv.data(),1,nullptr,0,0,0,&t);
    };
    result.fill(0xabcdu);
    run();
    ok&=!t.mode&&result[0]==0xabcdu;
    t.capacity=n;
    for(int pattern=0;pattern<4;pattern++){
        for(int i=0;i<p*h;i++){
            a[i]=pattern==0?0:((i*1231u)^(i>>1))&1023u;
            b[i]=pattern==0?0:pattern==1?1023:((i*2731u)^(i>>3))&1023u;
        }
        if(pattern==3)for(int i=2*p+2;i<p*h;i++)b[i]=a[i-2*p-2];
        for(int i=0;i<2*n;i++)mv[i]=pattern==2?
            uint16_t(i*7%43-21)|(uint32_t(uint16_t(i*23%65-32))<<16):0;
        mv[1]=0x80007fff;
        run();
        ok&=t.mode==2&&t.w==w&&t.h==h&&t.ref[0]==a.data()&&t.ref[1]==b.data()&&result.back()==0xabcdu;
        for(int id=0;id<n;id++){
            int tile[2][16][16]={};
            bool valid=true;
            for(int r=0;r<2;r++){
                int dx=int16_t(mv[id*2+r]),dy=int16_t(mv[id*2+r]>>16);
                int x=(id%(w/8))*8+(dx>>3),y=(id/(w/8))*8+(dy>>3);
                if(x<4||y<4||x+12>w||y+12>h){valid=false;break;}
                auto& ref=r?b:a;
                for(int j=0;j<16;j++)for(int i=0;i<16;i++){
                    int sum=0;
                    for(int u=0;u<2;u++)for(int v=0;v<2;v++){
                        int sx=x+std::clamp(i+u-4,-3,11),sy=y+std::clamp(j+v-4,-3,11);
                        sum+=ref[sy*p+sx]*(u?(dx&7):8-(dx&7))*(v?(dy&7):8-(dy&7));
                    }
                    tile[r][j][i]=(sum+32)/64;
                }
            }
            if(!valid){ok&=result[id]==UINT32_MAX;continue;}
            auto score=[&](int k,int halo,int step){
                int sum=0,dx=k%5-2,dy=k/5-2;
                for(int y=4-halo;y<12+halo;y+=step)for(int x=4-halo;x<12+halo;x++)
                    sum+=std::abs(tile[0][y+dy][x+dx]-tile[1][y-dy][x-dx]);
                return sum/4;
            };
            int winner=12,best=score(12,2,2);
            best-=best/8;
            bool early=best<288;
            if(!early)for(int k=0;k<25;k++){
                int cost=score(k,2,2);
                if(cost<best){best=cost;winner=k;}
            }
            ok&=result[id]==unsigned(winner+32*early+64*score(winner,0,1));
        }
    }
    return !vkcf_me_close(s)&&ok;
}
static bool rmvTest(unsigned mode){
    SetEnvironmentVariableA("VKCF_AV2_TIP","3");
    SetEnvironmentVariableA("VKCF_AV2_RECON","1");
    SetEnvironmentVariableA("VKCF_AV2_MOMENTS","1");
    const char value[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_RMV",value);
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_MOMENTS",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_RECON",nullptr);
    SetEnvironmentVariableA("VKCF_AV2_RMV",nullptr);
    if(!s)return false;
    constexpr unsigned w=160,h=128,p=w+5,cells=w*h/256,words=1+18*cells+VKCF_MOMENT_WORDS;
    std::array<uint8_t,w*h> data{};
    std::array<uint32_t,2*cells> field{};
    std::array<uint32_t,w*h/32> mv{};
    std::array<uint16_t,p*h> src{},a{},b{};
    std::array<uint32_t,words+1> map{};
    bool ok=vkcf_rmv_policy(s)==mode&&vkcf_av2_field(s,data.data(),w,w,h,0,field.data(),field.size())==26;
    auto run=[&](unsigned n){
        vkcf_tip_extended(s,w,h,src.data(),p,a.data(),p,b.data(),p,mv.data(),1,map.data(),w/16,h/16,n);
    };
    map.fill(0xdeadbeef);
    run(words-1);
    ok&=map[words-cells]==0xdeadbeef;
    for(int pattern=0;pattern<7;pattern++){
        for(unsigned i=0;i<p*h;i++){
            a[i]=pattern==0?0:pattern==1?1023:((i*2161u)^(i>>3))&1023u;
            b[i]=pattern<2?0:pattern==2?a[i]:((i*2387u)^(i>>6))&1023u;
        }
        if(pattern==4)a.swap(b);
        if(pattern>=5){
            // At (16,16) exercise both sides of the strict 800 boundary
            // after 10-bit normalization and the integer centre discount.
            a.fill(0);b.fill(18);b[16*p+16]+=pattern==5?52:56;
        }
        if(pattern==3)for(unsigned i=2*p+2;i<p*h;i++)b[i]=a[i-2*p-2];
        run(words);
        const auto t=map.data()+words-cells;
        ok&=map.back()==0xdeadbeef&&t[0]==(VKCF_RMV_TAG|mode);
        for(int y=0;y<int(h);y+=16)for(int x=0;x<int(w);x+=16){
            if(!x&&!y)continue;
            unsigned word=t[y/16*(w/16)+x/16];
            if(!x||!y||x+16==w||y+16==h){ok&=word==UINT32_MAX;continue;}
            if(mode>=3){
                unsigned raw=0;
                for(int j=y-2;j<y+18;j+=2)for(int i=x-2;i<x+18;i++)
                    raw+=std::abs(int(a[j*p+i])-int(b[j*p+i]));
                raw/=4;
                if(raw-raw/8<800){
                    ok&=word==(0x80000000u|raw);
                    continue;
                }
            }
            for(unsigned rev=0;rev<2;rev++){
                auto& u=rev?b:a;auto& v=rev?a:b;
                unsigned best=UINT32_MAX,idx=0,k=0;
                for(int dy=-2;dy<=2;dy++)for(int dx=-2;dx<=2;dx++){
                    if(!dx&&!dy)continue;
                    unsigned sum=0;
                    for(int j=y-2;j<y+18;j+=2)for(int i=x-2;i<x+18;i++)
                        sum+=std::abs(int(u[(std::max)(y-3,j+dy)*p+(std::max)(x-3,i+dx)])-
                                      int(v[(std::max)(y-3,j-dy)*p+(std::max)(x-3,i-dx)]));
                    if(sum/4<best){best=sum/4;idx=k;}
                    ++k;
                }
                ok&=(word>>10)==best && (rev?23-((word>>5)&31):word&31)==idx;
            }
        }
    }
    return !vkcf_me_close(s)&&ok;
}
static bool momentTest(unsigned mode,bool gate=false){
    const char* settings[][2]={{"VKCF_AV2_STOP","13"},{"VKCF_AV2_RANK","17"},{"VKCF_AV2_CONTEST","5"},
        {"VKCF_AV2_ANGLE","1"},{"VKCF_AV2_KEY_ANGLE","3"},{"VKCF_AV2_WARP_CACHE","0"},{"VKCF_AV2_INTRA_GATE","6"}};
    if(gate)for(auto& setting:settings)SetEnvironmentVariableA(setting[0],setting[1]);
    SetEnvironmentVariableA("VKCF_AV2_TIP","3");
    SetEnvironmentVariableA("VKCF_AV2_RECON","1");
    SetEnvironmentVariableA("VKCF_AV2_MOMENTS",mode==1?"1":"2");
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_MOMENTS",nullptr);
    if(gate)for(auto& setting:settings)SetEnvironmentVariableA(setting[0],nullptr);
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
    bool ok=vkcf_intra_gate_policy(s)==(gate?6u:0u)&&vkcf_tip_moments(s)==mode&&vkcf_av2_field(s,data.data(),w,w,h,0,field.data(),field.size())==26;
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
    if(gate){
        mv.fill(0);
        for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
            const auto k=y*p+x;
            src[k]=a[k]=b[k]=((x^y)&1)?1023:0;
            // Bottom left of each cell always disagrees with the temporal pair.
            if((y&8)&&!(x&8))b[k]=1023-src[k];
        }
        run(words);
        for(unsigned i=0;i<cells;i++)ok&=((map[i+1]>>20)&255u)==0xcfu;
        ok&=map.back()==0xdeadbeef;
    }
    return !vkcf_me_close(s)&&ok;
}
// Independent half-pel reference for the single-start TPL path.
static VkcfTplScore scalarTpl(const uint16_t* src,const uint16_t* ref,unsigned stride){
    auto sample=[&](int x,int y){
        const auto* a=ref+(y>>1)*int(stride)+(x>>1);
        auto h=[&](const uint16_t* r){return (x&1)?(r[0]+r[1]+1)/2:int(r[0]);};
        return (y&1)?(h(a)+h(a+stride)+1)/2:h(a);
    };
    auto cost=[&](int dx,int dy){
        int sum=0;int64_t squared=0;
        for(int y=0;y<16;y++)for(int x=0;x<16;x++){
            const int d=sample(x*2+dx,y*2+dy)-int(src[y*stride+x]);
            sum+=d;squared+=d*d;
        }
        const int64_t m=(sum+2)>>2;
        int64_t v=(squared+8)/16-(m*m)/256;
        return uint32_t(v>0?v:0);
    };
    int x=0,y=0;
    unsigned best=cost(0,0);
    auto probe=[&](int i,int j){
        const auto d=cost(i,j);
        if(d<best){best=d;x=i;y=j;}
        return d;
    };
    const auto l=probe(-1,0);const auto r=probe(1,0);
    const auto u=probe(0,-1);const auto d=probe(0,1);
    int dx=l<=r?-1:1,dy=u<=d?-1:1;
    probe(dx,dy);
    if(x||y){
        const int a=x,b=y;
        if(!b)dy=-dy;
        else if(!a)dx=-dx;
        probe(a,b+dy);probe(a+dx,b);
        if(x!=a||y!=b)probe(a+dx,b+dy);
    }
    return {best,unsigned(5*(y+2)+x+2)};
}
static unsigned scalarTplSad(const uint16_t* src,const uint16_t* ref,int stride,unsigned index){
    const int dx=int(index%5)-2,dy=int(index/5)-2;
    ref+=(dx<0?-1:dx/2)+(dy<0?-1:dy/2)*stride;
    const int kernel[8]={0,2,-14,76,76,-14,2,0};
    unsigned sad=0;
    for(int y=0;y<16;y++)for(int x=0;x<16;x++){
        int sum=0;
        for(int j=0;j<8;j++){
            const auto row=ref+(y+j-3)*stride+x;
            int h=0;
            for(int k=0;k<8;k++)h+=row[k-3]*((dx%2)?kernel[k]:(k==3?128:0));
            sum+=((h+4)>>3)*((dy%2)?kernel[j]:(j==3?128:0));
        }
        int pred=(sum+1024)>>11;
        int diff=int(src[y*stride+x])-(pred<0?0:pred>1023?1023:pred);
        sad+=unsigned(diff<0?-diff:diff);
    }
    return sad>>2;
}
static bool tplTest(unsigned mode){
    char opt[]={char('0'+mode),0};
    SetEnvironmentVariableA("VKCF_AV2_TPL",opt);
    void* s=vkcf_me_open(71,nullptr);
    SetEnvironmentVariableA("VKCF_AV2_TPL",nullptr);
    if(!s)return false;
    constexpr unsigned w=128,h=128,stride=w+7,n=w*h/256;
    std::array<uint8_t,w*h> pix{};
    std::array<uint32_t,n*2> map{},mv{};
    std::array<uint16_t,stride*h> src{},a{},b{};
    std::array<VkcfTplScore,n*2> result{};
    bool ok=vkcf_av2_field(s,pix.data(),w,w,h,0,map.data(),map.size())==26;
    VkcfMePlane me[]={{pix.data(),w,0},{pix.data(),w,1}};
    unsigned level=0;
    vkcf_av2_open_prepare(s,s,me,1,w,h,map.data(),map.size(),&level);
    vkcf_av2_open_release(s,s);
    VkcfTplPlane planes[]={{src.data(),stride},{a.data(),stride},{b.data(),stride}};
    for(unsigned i=0;i<src.size();i++){
        src[i]=uint16_t(((i+31)*(i^0x9e3779b9u))>>22);
        a[i]=1023-src[i];
        b[i]=uint16_t((i*1664525u+(i>>1)*231u)&1023u);
    }
    for(unsigned f=0;f<2;f++)for(unsigned i=0;i<n;i++){
        unsigned x=i%(w/16),y=i/(w/16);
        mv[f*n+i]=!x||!y||x+1==w/16||y+1==h/16?0x80008000u:f?0xfffe0001u:0x0001fffdu;
    }
    auto run=[&]{return vkcf_tpl_search(s,w,h,planes,2,mv.data(),result.data());};
    ok&=run()==mode;
    auto first=result;
    result={};
    ok&=run()==mode;
    for(unsigned i=0;i<2*n;i++)ok&=result[i].err==first[i].err&&result[i].index==first[i].index;
    for(unsigned f=0;f<2;f++)for(unsigned i=0;i<n;i++){
        const auto gpu=result[f*n+i];
        if(mv[f*n+i]==0x80008000u){ok&=gpu.err==UINT32_MAX;continue;}
        const int p=int((i/(w/16)*stride+i%(w/16))*16);
        const auto cpu=scalarTpl(src.data()+p,planes[1+f].pixels+p+(f?-2*int(stride)+1:int(stride)-3),stride);
        unsigned packed=cpu.index;
        if(mode>=5){
            auto ref=planes[1+f].pixels+p+(f?-2*int(stride)+1:int(stride)-3);
            packed|=0x80000000u|(scalarTplSad(src.data()+p,ref,stride,cpu.index)<<8);
        }
        ok&=gpu.err==cpu.err&&gpu.index==packed;
    }
    auto checkWide=[&]{
        if(mode<7)return true;
        decltype(mv) starts{};
        decltype(result) scores{};
        for(unsigned i=0;i<n*2;i++)
            starts[i]=(i%11==0)?0x80008000u:(i%3==0)?0xffff0001u:(i%3==1)?0x0002fffdu:0u;
        if(vkcf_tpl_search32(s,w,h,planes,2,starts.data(),scores.data())!=mode)return false;
        for(unsigned i=0;i<n*2;i++){
            int x=int(i%(w/16)/2)*32,y=int((i%n)/(w/16)/2)*32;
            int rx=x+int16_t(starts[i]),ry=y+int16_t(starts[i]>>16);
            if(rx<0||ry<0||rx+32>int(w)||ry+32>int(h)){
                if(scores[i].err!=UINT32_MAX||scores[i].index!=0)return false;
                continue;
            }
            int64_t sum=0,sse=0,sad=0;
            for(int v=0;v<32;v++)for(int u=0;u<32;u++){
                int d=int(planes[1+i/n].pixels[(ry+v)*stride+rx+u])-int(src[(y+v)*stride+x+u]);
                sum+=d;sse+=d*d;sad+=d<0?-d:d;
            }
            sum=(sum+2)>>2;
            int64_t variance=((sse+8)>>4)-((sum*sum)>>10);
            uint32_t packed=0x8000000cu|(uint32_t(sad>>2)<<8);
            if(scores[i].err!=uint32_t(variance<0?0:variance)||scores[i].index!=packed)return false;
        }
        return true;
    };
    ok&=checkWide();
    // Recycle all three buffers under new picture numbers past the LRU capacity.
    src.fill(0);a.fill(1023);b.fill(0);
    for(unsigned turn=1;turn<=8;turn++){
        for(auto& plane:planes)plane.poc=turn;
        ok&=run()==mode;
        for(unsigned i=0;i<2*n;i++)if(mv[i]!=0x80008000u)ok&=!result[i].err&&result[i].index==(mode>=5?(0x8000000cu|(i<n?(1023u*64u<<8):0u)):12u);
    }
    for(auto& plane:planes)plane.poc=9;
    ok&=run()==mode;
    for(unsigned i=0;i<2*n;i++)if(mv[i]!=0x80008000u)ok&=!result[i].err&&result[i].index==(mode>=5?(0x8000000cu|(i<n?(1023u*64u<<8):0u)):12u);
    ok&=checkWide();
    planes[0].stride=w-1;
    ok&=!run();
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
static bool gateTest(){
    using vkcf::av2::gateRank;
    std::array<uint32_t,5*4> map{};
    map.fill(63u<<10);
    auto vote=[&](unsigned mode,unsigned x,unsigned y,unsigned w,unsigned h,unsigned layer=3){
        return gateRank(mode,map.data(),5,4,x,y,w,h,layer,false);
    };
    if(vote(0,0,0,16,16)||vote(1,0,0,16,16,2)||vote(3,0,0,16,16,1)||
       vote(1,64,0,8,8)||vote(1,8,1,8,8)||vote(3,0,8,64,64))return false;
    if(vote(1,0,0,64,64)!=(8u<<8|5u)||vote(4,8,8,16,16)!=(32u<<8|6u))return false;
    map[0]=24u<<10;
    if(vote(1,0,0,8,8)||vote(1,8,8,8,8)!=(4u<<8|1u))return false;
    map[0]=17u<<10;
    if(vote(1,0,0,32,32)||!vote(3,0,0,32,32))return false;
    map[0]=0;
    return !vote(3,0,0,64,64)&&!gateRank(3,nullptr,4,4,0,0,64,64,5,true);
}
int main(){
    if(!gateTest()){std::fprintf(stderr,"Candidate gate failed\n");return 1;}
    if(!tplTest(1)||!tplTest(3)||!tplTest(5)||!tplTest(7)){std::fprintf(stderr,"TPL motion mismatch\n");return 1;}
    for(unsigned i=1;i<=4;i++)if(!splitTest(i)){std::fprintf(stderr,"Split mask %u failed\n",i);return 1;}
    for(unsigned i=1;i<=4;i++)if(!planTest(i)){std::fprintf(stderr,"PD1 plan %u failed\n",i);return 1;}
    if(!projectedTest()){std::fprintf(stderr,"TIP8 projection failure\n");return 1;}
    if(!rmvTest(1)||!rmvTest(2)||!rmvTest(3)||!rmvTest(4)){std::fprintf(stderr,"GPU refineMV failed\n");return 1;}
    if(!momentTest(1)||!momentTest(2)||!momentTest(1,true)){std::fprintf(stderr,"TIP moments failed\n");return 1;}
    for(unsigned i=1;i<=4;i++)if(!mosaicTest(i)){std::fprintf(stderr,"Partition map %u failed\n",i);return 1;}
    for(unsigned i=1;i<=4;i++)if(!lrTest(i)){std::fprintf(stderr,"LR probe %u failed\n",i);return 1;}
    SetEnvironmentVariableA("VKCF_AV2_TIP_PACK","2");
    for(unsigned i:{1u,3u,5u,7u})if(!mapTest(i)){std::fprintf(stderr,"TIP reduction %u failed\n",i);return 1;}
    SetEnvironmentVariableA("VKCF_AV2_TIP_PACK","1");
    for(unsigned i=1;i<=8;i++)if(!mapTest(i)){std::fprintf(stderr,"map %u failed\n",i);return 1;}
    if(!rowTest()||!budgetTest()||!isolation()||!run(2)||!run(1)||!run(3)){std::fprintf(stderr,"TIP probe failed\n");return 1;}
    return 0;
}
