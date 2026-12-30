#include "../codecs/av2/open-me.hpp"
#include <random>
#include <cstdio>

int main(){
    using namespace vkcf;
    using av2::OpenMe;
    {
        // A constant displacement, a horizontal slope and a vertical
        // slope must be distinguishable even with identical SADs.
        uint32_t words[85*7]{};
        for(unsigned r=0;r<7;r++)for(unsigned q=0;q<4;q++){
            auto rec=words+85*r;
            rec[1+q]=r==3?20000:r==4?1248:r==5?3000:r==6?50:1024;
            for(unsigned i=0;i<16;i++){
                const int x=r==1?2*int(OpenMe::mortonX(i))-3:-19;
                const int y=r==2?2*int(OpenMe::mortonX(i>>1))-3:15;
                const unsigned sad=r==3?1250:64;
                rec[21+16*q+i]=sad|((unsigned(x)&63u)<<20)|(unsigned(y)<<26);
            }
        }
        if(OpenMe::translationMask(nullptr,7,true)!=0 ||
           OpenMe::translationMask(words,7,false)!=0x01010101u ||
           OpenMe::translationMask(words,7,true)!=0x19191919u)return 78;
    }
    {
        // Rival wins all children on Q0. A tie, a missing reference,
        // a strict-threshold tie or a coherent slope must protect it.
        uint32_t rec[2*85]{};
        for(unsigned q=0;q<4;q++){
            rec[1+q]=32000;
            rec[86+q]=q==2?13936:8000;
            for(unsigned j=0;j<4;j++){
                rec[5+4*q+j]=8000;
                rec[90+4*q+j]=(q==1&&j==3)?8000:2000;
            }
            for(unsigned k=0;k<16;k++){
                const unsigned dx=q==3?OpenMe::mortonX(k)*4:0;
                rec[21+16*q+k]=1000|(dx<<20);
                rec[106+16*q+k]=500;
            }
        }
        if((OpenMe::translationMask(rec,2,true,true)&0x01010101u)!=1u ||
            OpenMe::translationMask(rec,1,true,true) ||
            OpenMe::translationMask(rec,8,true,true) ||
            (OpenMe::translationMask(rec,2,true)&0x01010101u))return 79;
    }
    {
        // Boundary on child SAD, a wider-only decision, then a coherent
        // gradient that both policies must protect even with noisy samples.
        uint32_t rec[85]{};
        for(unsigned q=0;q<4;q++){
            rec[1+q]=q==1?32256u:q==2?32257u:32000u;
            for(unsigned k=0;k<16;k++){
                int x=int(OpenMe::mortonX(k)),y=int(OpenMe::mortonX(k>>1));
                int dx=q==3?2*x-3+(((x+y)&1)?3:-3):0;
                rec[21+16*q+k]=1000u|((unsigned(dx)&63u)<<20);
            }
        }
        if(OpenMe::translationMask(rec,1,true,true)!=0 ||
           OpenMe::translationMask(rec,1,true,true,12)!=0x101u ||
           OpenMe::translationMask(rec,1,true,true,14)!=0x10101u)return 83;
    }
    constexpr unsigned w=392,h=140,pitch=404,cols=(w+15)/16,cells=cols*((h+15)/16);
    compute::Search gpu(true,OpenMe::inBytes(w,h),OpenMe::outBytes(w,h));
    OpenMe me(gpu);
    std::vector<uint8_t> cur(pitch*h),a(pitch*h),b(pitch*h);
    std::mt19937 rng(275);
    for(auto& p:a)p=uint8_t(16+rng()%176);
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        const unsigned i=y*pitch+x;
        // Left: incompatible translations. Middle: same vector but different
        // references. Right: only a 32x32 child wants the second reference.
        b[i]=uint8_t(a[i]+(x>=256?2:12));
        if(x<128)cur[i]=a[x<64?i+4:i-4];
        else if(x<256)cur[i]=x<192?a[i]:b[i];
        else cur[i]=(x%64>=32&&y%64>=32)?b[i]:a[i];
    }
    VkcfMePlane planes[]={{cur.data(),pitch,1},{a.data(),pitch,2},{b.data(),pitch,3}};
    for(unsigned policy=0;policy<=3;policy++){
        av2::MotionTable table(w,h,2);
        std::vector<uint32_t> map(cells);
        me.run(gpu,0,table,planes,w,h,true,3,map.data(),nullptr,false,false,false,0,0,0,false,0,false,policy);
        const unsigned expected[]={policy?64u:128u,policy>=2?64u:128u,policy==3?32u:128u};
        if(me.differences||me.treeErrors||me.treeChecks!=uint64_t(policy+1)*cells||
           me.verified!=uint64_t(policy+1)*table.words.size())return 1;
        for(unsigned y=0;y<(h+15)/16;y++)for(unsigned x=0;x<cols;x++){
            const auto side=(x>=24||y>=8)?16u:expected[x/8];
            if((map[y*cols+x]&255)!=side){
                std::fprintf(stderr,"policy %u at %u,%u expected %u got %u\n",policy,x,y,side,map[y*cols+x]&255);
                return 2;
            }
        }
    }
    // Force coarse, fine and final searches toward opposite extremes.
    // A single 64x64 plane touches every apron and has a padded CPU pitch.
    av2::OpenMe edge(gpu);
    constexpr int n=64,stride=76;
    uint8_t source[n*stride]{},target[n*stride]{};
    for(auto& px:target)px=uint8_t(rng());
    VkcfMePlane pair[]={{source,stride,10},{target,stride,11}};
    for(int dy:{-19,15})for(int dx:{-19,-18,-17,-16,12,13,14,15}){
        for(int y=0;y<n;++y)for(int x=0;x<n;++x){
            const bool coarse=!((x|y)&7),fine=!((x|y)&3);
            auto shift=[&](int d){return std::clamp(d,coarse?-16:fine?-18:-19,coarse?12:fine?14:15);};
            const int i=std::clamp(y+shift(dy),0,n-1)*stride+std::clamp(x+shift(dx),0,n-1);
            source[y*stride+x]=target[i];
        }
        av2::MotionTable table(n,n,1);
        edge.run(gpu,0,table,pair,n,n,true,0,nullptr,nullptr,false,false,false);
        const uint32_t want=uint16_t(dx)|(uint32_t(dy)<<16);
        if(edge.differences||av2::MotionTable::vectorBits(table.words[0])!=want){
            std::fprintf(stderr,"edge %d,%d got %08x\n",dx,dy,av2::MotionTable::vectorBits(table.words[0]));
            return 3;
        }
    }
    std::fill_n(target,n*stride,255);
    std::fill_n(source,n*stride,0);
    av2::MotionTable limit(n,n,1);
    edge.run(gpu,0,limit,pair,n,n,true,0,nullptr,nullptr,false,false,false);
    if(edge.differences||edge.verified!=17*85||limit.words[0]!=64*64*255)return 4;
    // Seven references with a locally competitive quadrant and a padded
    // right/bottom edge. Exercise the last optional map beside the budget.
    constexpr unsigned rw=324,rh=260,nx=(rw+63)/64,ny=(rh+63)/64,tiles=nx*ny;
    constexpr unsigned count=((rw+15)/16)*((rh+15)/16);
    compute::Search rankGpu(true,OpenMe::inBytes(rw,rh),OpenMe::outBytes(rw,rh));
    OpenMe rankMe(rankGpu);
    std::vector<uint8_t> planes8(8*rw*rh);
    VkcfMePlane refs[8]{};
    for(unsigned i=0;i<8;i++){
        auto p=planes8.data()+i*rw*rh;
        refs[i]={p,rw,20+i};
        for(unsigned y=0;y<rh;y++)for(unsigned x=0;x<rw;x++)
            p[y*rw+x]=!i?uint8_t(16+rng()%128):uint8_t(planes8[y*rw+x]+
                (i==1||((x%64)<16&&(y%64)<16&&i==2)?0:i*4));
    }
    av2::MotionTable costs(rw,rh,7);
    std::vector<uint32_t> tmp(count*2);
    for(unsigned policy=1;policy<=4;policy++){
        std::fill(tmp.begin(),tmp.end(),~0u);
        rankMe.run(rankGpu,0,costs,refs,rw,rh,false,3,tmp.data(),tmp.data()+count,
                   false,true,true,10,3,5,true,3,true,3,policy);
        if((tmp.back()>>24)!=0xb1u)return 5;
        for(unsigned j=0;j<ny;j++)for(unsigned i=0;i<nx;i++){
            const unsigned word=tmp[count+10*tiles+j*nx+i];
            if(word!=OpenMe::weakMask(costs.block(i,j),7,policy>=3))return 6;
            if(i>=rw/64||j>=rh/64){if(word)return 7;}
            else if((word&0x01010101u)||!(word&64u)||bool(word&2u)!=(policy>=3))return 8;
        }
    }
    // Stable translations are retained by the warp screen even when
    // the reference is the best one. Test the 7-bit lane boundaries.
    for(unsigned policy:{13u,16u})for(unsigned n:{1u,2u,7u}){
        av2::MotionTable warp(rw,rh,n);
        std::fill(tmp.begin(),tmp.end(),~0u);
        rankMe.run(rankGpu,0,warp,refs,rw,rh,false,3,tmp.data(),tmp.data()+count,
                   false,true,true,10,3,5,true,3,true,3,policy);
        if((tmp.back()>>24)!=0xb1u)return 38;
        for(unsigned j=0;j<ny;j++)for(unsigned i=0;i<nx;i++){
            const auto word=tmp[count+10*tiles+j*nx+i];
            if(word!=OpenMe::warpMask(warp.block(i,j),n,policy>=15))return 39;
            if(word&~(0x01010101u*((1u<<n)-1)))return 40;
            if(i<rw/64&&j<rh/64){
                if((word&0x01010101u)!=0x01010101u)return 41;
            }else if(word)return 42;
        }
    }
    // Costs with two different child vectors around the decision limit.
    // 128 saved units pass the absolute guard, 129 require vector support.
    std::array<uint32_t,85> boundary{};
    boundary[1]=2048;
    for(unsigned k=5;k<=8;k++)boundary[k]=480u|((k%2)<<20);
    if(!(OpenMe::warpMask(boundary.data(),1,false)&1))return 43;
    --boundary[5];
    if(OpenMe::warpMask(boundary.data(),1,false)&1)return 44;
    boundary[5]&=0xfffffu;
    if(!(OpenMe::warpMask(boundary.data(),1,false)&1))return 45;
    if(OpenMe::warpMask(nullptr,1,true)||OpenMe::warpMask(boundary.data(),8,true))return 46;
    // The blend pass consumes the preceding dispatch's selected phases,
    // and replaces only the optional rank word, including on partial tiles.
    for(unsigned policy:{9u,12u})for(unsigned n:{1u,2u,7u}){
        av2::MotionTable blend(rw,rh,n);
        std::fill(tmp.begin(),tmp.end(),~0u);
        rankMe.run(rankGpu,0,blend,refs,rw,rh,false,3,tmp.data(),tmp.data()+count,
                   false,true,true,10,3,5,true,3,true,3,policy);
        if((tmp.back()>>24)!=0xb1u)return 30;
        unsigned marked=0;
        for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
            const auto t=y*nx+x;
            auto mask=tmp[count+10*tiles+t];
            if(mask!=OpenMe::blendMask(refs,n,rw,rh,x,y,tmp.data()+count+tiles+7*t,policy>=11))return 31;
            if((x>=rw/64||y>=rh/64||n<3)&&mask)return 32;
            marked+=mask!=0;
        }
        if(n==7&&!marked)return 33;
    }
    // The TX map needs two more words per tile and must not collide
    // with the frame budget. Check a fallback and a padded, odd tile grid.
    if(count>13*tiles)return 9;
    std::fill(tmp.begin(),tmp.end(),~0u);
    rankMe.run(rankGpu,0,costs,refs,rw,rh,false,3,tmp.data(),tmp.data()+count,
               false,true,true,10,3,5,true,3,true,3,2,2);
    if(tmp[count+11*tiles]!=~0u || (tmp.back()>>24)!=0xb1u)return 10;
    constexpr unsigned tw=628,th=564,tx=(tw+63)/64,ty=(th+63)/64,nt=tx*ty;
    constexpr unsigned tc=((tw+15)/16)*((th+15)/16),ts=tw+24;
    static_assert(tc>14*nt);
    compute::Search txGpu(true,OpenMe::inBytes(tw,th),OpenMe::outBytes(tw,th,true,true));
    OpenMe txMe(txGpu);
    av2::MotionTable tm(tw,th,7);
    std::vector<uint8_t> images(8*ts*th);
    std::vector<uint32_t> out(tc*2,~0u);
    for(unsigned i=0;i<8;i++){
        auto p=images.data()+i*ts*th;
        refs[i]={p,ts,300+i};
        for(unsigned y=0;y<th;y++)for(unsigned x=0;x<tw;x++){
            const unsigned off=y*ts+x;
            if(!i){p[off]=uint8_t(48+rng()%(y<192?40:144));continue;}
            const unsigned noise=(x/16+y/16)%4;
            const int delta=noise==0?0:noise==1?1:noise==2?3:10;
            p[off]=uint8_t(images[off]+(i==1+(x/64)%7?((rng()&1)?delta:-delta):24));
            // Some children prefer another reference even though the
            // parent has a small SAD and a stable vector.
            if(x>=320 && i==1+(x/64+1)%7 && noise==1)p[off]=images[off];
        }
    }
    // Flat bands at controlled residuals hit all precision grades. The
    // textured region below tests rejection even at a good integer match.
    constexpr unsigned deltaLuma[8]={0,0,1,2,4,5,8,9};
    for(unsigned i=0;i<8;i++)for(unsigned y=0;y<96;y++)
        std::fill_n(images.data()+i*ts*th+y*ts,tw,uint8_t(64+deltaLuma[i]));
    // Test incomplete edge tiles, Morton conversion and disjoint output
    // ranges with both orders of the temporal references.
    for(unsigned turn=0;turn<2;turn++){
        std::swap(refs[1],refs[7]);
        auto runQuota=[&](bool enabled){
            txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,false,enabled);
        };
        runQuota(false);
        auto old=out;
        std::fill(out.begin()+tc+11*nt,out.begin()+tc+12*nt,0u);
        runQuota(true);
        unsigned levels=0;
        for(unsigned k=0;k<out.size();k++)if((k<tc+11*nt||k>=tc+12*nt)&&out[k]!=old[k])return 83;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++){
            const unsigned word=out[tc+11*nt+y*tx+x];
            if(word!=OpenMe::splitWeights(tm,x,y))return 84;
            for(unsigned k=0;k<16;k++)levels|=1u<<((word>>(2*k))&3u);
        }
        if(levels!=15u)return 85;
        std::fill(out.begin()+tc+11*nt,out.begin()+tc+12*nt,~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
            false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,false,false,true);
        for(unsigned k=0;k<out.size();k++)if((k<tc+11*nt||k>=tc+12*nt)&&out[k]!=old[k])return 86;
        auto* response=out.data()+tc+11*nt;
        const auto prior=txMe.responseChecks;
        txMe.auditPrecision(tm,refs,out.data()+tc,tw,th,true,response,true);
        if(txMe.responseErrors||txMe.responseChecks-prior!=nt)return 87;
        unsigned histogram=0;
        for(unsigned i=0;i<nt;i++)for(unsigned r=0;r<7;r++)
            histogram|=1u<<((response[i]>>(2*r))&3u);
        std::printf("Phase response tiles=%u levels=%u\n",nt,histogram);
        if(histogram!=15u)return 88;
        std::fill(out.begin()+tc+11*nt,out.begin()+tc+12*nt,~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
            false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,false,false,false,true);
        for(unsigned k=0;k<out.size();k++)if((k<tc+11*nt||k>=tc+12*nt)&&out[k]!=old[k])return 89;
        unsigned nonzero=0,saturated=0;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++)for(unsigned q=0;q<4;q++){
            const unsigned v=(out[tc+11*nt+y*tx+x]>>(8*q))&255u;
            if(v!=OpenMe::fanVote(tm,refs[0],x,y,q,true))return 90;
            nonzero+=v!=0;saturated+=v==255;
        }
        std::printf("Spatial margin quadrants=%u nonzero=%u saturated=%u\n",4*nt,nonzero,saturated);
        if(!saturated||nonzero==saturated||nonzero==4*nt)return 91;
        auto spatialOnly=out;
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
            false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,true,false,false,true);
        for(unsigned k=0;k<out.size();k++)if((k<tc+14*nt||k>=tc+15*nt)&&out[k]!=spatialOnly[k])return 92;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++)for(unsigned q=0;q<4;q++)
            if(((out[tc+14*nt+y*tx+x]>>(8*q))&255u)!=OpenMe::fanVote(tm,refs[0],x,y,q))return 93;
        std::printf("Spatial margin plus fan quadrants=%u\n",4*nt);
        const auto baseline=out;
        for(unsigned policy:{7u,8u,9u,11u}){
            txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                false,true,true,10,3,policy,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,true,false,false,true);
            unsigned score=0,stable=0;
            for(unsigned k=0;k<tc;k++){
                unsigned flags=(out[k]>>10)&63u;
                score+=unsigned(flags>=31u)+unsigned(flags==63u);
                stable+=unsigned((flags&15u)==15u);
            }
            const unsigned full=(tw/64)*(th/64)*16;
            if(out.back()!=OpenMe::layerBudget(policy,score*50/tc,(full-stable)*100/full))return 113;
            if(!std::equal(out.begin(),out.end()-1,baseline.begin()))return 114;
            std::printf("Layer budget mode %u checked %u cells\n",policy,tc);
        }
        for(unsigned policy:{13u,14u,15u,17u,19u,21u,23u,25u,27u,29u}){
            txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                false,true,true,10,3,policy,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,true,false,false,true);
            const auto expected=OpenMe::referenceVotes(tm,out.data(),(tw+15)/16);
            const auto* bins=out.data()+tc+9*nt;
            unsigned sum=0;
            for(unsigned r=0;r<7;r++){
                if(expected[r]!=bins[r])return 115;
                sum+=bins[r];
            }
            if(!sum||bins[7]!=0xd6000007u||bins[8])return 116;
            unsigned score=0,stable=0;
            for(unsigned k=0;k<tc;k++){
                const unsigned flags=(out[k]>>10)&63u;
                score+=(flags>=31u)+(flags==63u);
                stable+=(flags&15u)==15u;
            }
            const unsigned full=(tw/64)*(th/64)*16;
            if(out.back()!=OpenMe::layerBudget(policy,score*50/tc,(full-stable)*100/full))return 118;
            for(unsigned k=0;k+1<out.size();k++)
                if((k<tc+9*nt||k>=tc+9*nt+9)&&baseline[k]!=out[k])return 117;
            std::printf("Reference votes mode %u covered %u cells\n",policy,sum);
        }
        out=baseline;
        const unsigned rayCols=(tw+31)/32,rayRows=(th+31)/32;
        std::vector<uint32_t> ray(2*rayCols*rayRows+2,~0u);
        unsigned previousRayCount=0;
        for(unsigned policy:{2u,4u,6u}){
            txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,true,false,false,true,false,policy,ray.data()+1);
            if(out!=baseline||ray.front()!=~0u||ray.back()!=~0u)return 97;
            unsigned excluded=0;
            for(unsigned y=0;y<rayRows;y++)for(unsigned x=0;x<rayCols;x++){
                auto expected=OpenMe::rayMask(refs[0],tw,th,x,y,policy);
                unsigned k=1+2*(y*rayCols+x);
                if(ray[k]!=(expected&0xfffffffu)||ray[k+1]!=expected>>28)return 98;
                for(;expected;expected&=expected-1)++excluded;
            }
            if(!excluded||excluded<previousRayCount)return 99;
            previousRayCount=excluded;
            std::printf("Ray policy %u checked %u excluded %u\n",policy,rayCols*rayRows,excluded);
        }
        for(unsigned policy:{6u,8u,10u,12u,14u,16u,18u,20u,22u,24u,26u,28u,30u,32u,34u,36u}){
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
            false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,true,false,false,true,false,0,nullptr,policy);
        const unsigned firstRoot=tc+15*nt,cols128=(tw+127)/128,rows128=(th+127)/128;
        for(unsigned k=0;k<out.size();k++)if((k<firstRoot||k>=firstRoot+cols128*rows128)&&out[k]!=baseline[k])return 101;
        for(unsigned y=0;y<rows128;y++)for(unsigned x=0;x<cols128;x++)
            if(out[firstRoot+y*cols128+x]!=OpenMe::seedTree(tm,refs,tw,th,x,y,false,true,(policy-6)/2))return 102;
        if(policy>=26)for(unsigned j=0;j<cols128*rows128;j++)
            if(out[firstRoot+j]&0xf0000u)return 103;
        std::printf("Spatial roots checked %u mode %u\n",cols128*rows128,policy);
        }
        out=baseline;
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
            false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,false,false,false,true,true);
        for(unsigned k=0;k<out.size();k++)if((k<tc+14*nt||k>=tc+15*nt)&&out[k]!=spatialOnly[k])return 94;
        auto grades=out.data()+tc+14*nt;
        const auto checked=txMe.scoutChecks;
        txMe.auditPrecision(tm,refs,out.data()+tc,tw,th,true,nullptr,true,grades);
        if(txMe.scoutErrors||txMe.scoutChecks-checked!=nt)return 95;
        unsigned kinds=0;
        for(unsigned k=0;k<nt;k++)for(unsigned i=0;i<7;i++)kinds|=1u<<((grades[k]>>(4*i))&15u);
        std::printf("Scout grades=%u tiles=%u\n",kinds,nt);
        if(!(kinds&1)||!(kinds&14)||!(kinds&112))return 96;
        std::printf("Quota map tiles=%u codes=%u\n",nt,levels);
    }
    // Check all eight directions, including the clipped corner and partial
    // tiles. Fan scores must not change the original spatial or stop votes.
    {
        unsigned covered=0;
        for(unsigned pass=0;pass<2;pass++){
            if(pass)std::swap(refs[1],refs[7]);
            auto runFan=[&](bool enabled){
                txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                    false,true,true,10,3,1,false,3,false,0,17,0,nullptr,nullptr,5,1,0,13,0,0,enabled);
            };
            runFan(false);
            const auto before=out;
            std::fill(out.begin()+tc+11*nt,out.begin()+tc+12*nt,~0u);
            runFan(true);
            for(unsigned i=0;i<2*tc;i++)if((i<tc+11*nt||i>=tc+12*nt)&&out[i]!=before[i])return 80;
            for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++)for(unsigned q=0;q<4;q++){
                const unsigned observed=(out[tc+11*nt+y*tx+x]>>(8*q))&255u;
                if(observed!=OpenMe::fanVote(tm,refs[0],x,y,q))return 81;
                covered|=observed;
            }
            if(pass)std::swap(refs[1],refs[7]);
        }
        if(covered!=255)return 82;
        std::printf("Base layer angular masks checked=%u directions=%u\n",8*nt,covered);
    }
    unsigned votes[3]={},mask=0,grades=0,agree=0,protectedBlocks=0;
    for(unsigned iter=0;iter<3;iter++){
        if(iter)std::swap(refs[1],refs[7]);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,2,8,nullptr,nullptr,iter==2?10:iter?8:2,iter?2:0);
        if((out.back()>>24)!=0xb1u)return 11;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++){
            const unsigned tile=y*tx+x;
            for(unsigned q=0;q<4;q++){
                const unsigned value=(out[tc+13*nt+tile]>>(8*q))&255u;
                if((value>>4)!=(iter?OpenMe::angleVote(tm,refs[0],x,y,q):0u))return 40;
                const unsigned v=value&15u;
                if(v!=OpenMe::contestVote(tm,refs[0],x,y,q,iter!=0,iter==2))return 32;
                if(iter==2){
                    if(v>=4)++agree;
                    const unsigned broad=OpenMe::contestVote(tm,refs[0],x,y,q,true);
                    if((v&3)!=(broad&3)||v>broad)return 34;
                    protectedBlocks+=v<broad;
                }
                if(iter&&v>=4)++grades;
            }
            if(out[tc+10*nt+tile]!=OpenMe::weakMask(tm.block(x,y),7,false))return 12;
            for(unsigned k=0;k<16;k++){
                const unsigned v=(out[tc+11*nt+2*tile+k/8]>>(4*(k%8)))&15u;
                if(v!=OpenMe::residualVote(tm,refs,tw,th,x,y,k))return 13;
                if(tm.block(x,y)){votes[v?1+(v>>3):0]++;mask|=1u<<(v&7);}
                else if(v)return 14;
            }
        }
    }
    std::printf("Motion agreement=%u protected=%u\n",agree,protectedBlocks);
    if(!grades||!agree||!protectedBlocks)return 33;
    if(!votes[0]||!votes[1]||!votes[2]||mask!=255)return 15;
    for(unsigned policy:{14u,16u}){
        unsigned suggested=0;
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,policy,8,nullptr,nullptr,5);
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++){
            const unsigned result=out[tc+10*nt+y*tx+x];
            if(result!=OpenMe::warpMask(tm.block(x,y),7,policy==16))return 35;
            if(result&0x80808080u)return 36;
            suggested+=result!=0;
        }
        if(!suggested)return 37;
        std::printf("warp policy=%u supported=%u\n",policy,suggested);
    }
    for(unsigned policy:{2u,4u}){
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,0,9,0,policy);
        unsigned supported=0;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++){
            const unsigned value=out[tc+11*nt+y*tx+x];
            if(value!=OpenMe::finishMask(tm.block(x,y),7,policy==4)||(value&0x80808080u))return 80;
            supported+=value!=0;
            if(out[tc+12*nt+y*tx+x]!=OpenMe::translationMask(tm.block(x,y),7,true,true))return 81;
        }
        if(!supported||OpenMe::finishMask(nullptr,7,true))return 82;
        std::printf("Final policy=%u tiles=%u supported=%u\n",policy,nt,supported);
    }
    for(unsigned policy:{6u,8u,10u,12u,14u}){
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,0,policy);
        unsigned nonzero=0;
        for(unsigned y=0;y<ty;++y)for(unsigned x=0;x<tx;++x){
            const unsigned packed=out[tc+12*nt+y*tx+x];
            const auto expected=OpenMe::translationMask(tm.block(x,y),7,policy>=8,policy>=10,policy>=12?policy:0u);
            if(packed!=expected || (packed&0x80808080u))return 76;
            nonzero+=packed!=0;
        }
        if(!nonzero)return 77;
        std::printf("Affine policy=%u tiles=%u supported=%u\n",policy,nt,nonzero);
    }
    for(unsigned pass=0;pass<2;pass++){
        if(pass)std::swap(refs[1],refs[7]);
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,0,2);
        unsigned nonzero=0;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++)for(unsigned q=0;q<4;q++){
            unsigned v=(out[tc+12*nt+y*tx+x]>>(8*q))&255u;
            if(v!=OpenMe::stopVote(tm,refs,tw,th,x,y,q))return 56;
            nonzero+=v!=0;
        }
        if(!nonzero)return 57;
        std::printf("Stop quadrants=%u nonzero=%u\n",4*nt,nonzero);
        if(pass)std::swap(refs[1],refs[7]);
    }
    for(unsigned policy:{2u,4u}){
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,policy);
        unsigned weakTiles=0;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++){
            const unsigned tile=y*tx+x;
            const auto weak=out[tc+11*nt+tile];
            if(weak!=OpenMe::weakMask(tm.block(x,y),tm.refs,policy==4))return 53;
            if(out[tc+10*nt+tile]!=OpenMe::warpMask(tm.block(x,y),tm.refs,true))return 54;
            if(weak)++weakTiles;
        }
        if(!weakTiles)return 55;
        std::printf("Early policy=%u nonzero=%u\n",policy,weakTiles);
    }
    // Known directions on quadrant 3 of the first tile. The source row
    // preceding the diagonal ramp repeats its rightmost edge at x=63.
    for(unsigned direction=0;direction<5;direction++){
        for(unsigned y=0;y<th;y++)for(unsigned x=0;x<tw;x++){
            const int dx=int(x)-32,dy=int(y)-32;
            const int t=direction==0?dy:direction==1?dx:
                direction==2?std::min(31,dx+dy+1):direction==3?dx-dy:0;
            images[y*ts+x]=uint8_t(t*17+113);
        }
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,18,0,nullptr,nullptr,5,4);
        const unsigned value=out[tc+13*nt]>>28;
        const unsigned expected=direction<4?15u^(1u<<direction):0u;
        if(value!=expected)return 41;
        // A key picture reuses the pipeline but may not alter any of the
        // reference slots, including those outside the active reference list.
        const auto saved=static_cast<const uint8_t*>(txGpu.input.ptr)+tw*th;
        const std::vector<uint8_t> before(saved,saved+OpenMe::cacheSize*tw*th);
        std::array<uint32_t,nt+2> votes{};
        votes.front()=votes.back()=0x73524163u;
        txMe.keyAngles(txGpu,0,refs[0],tw,th,votes.data()+1);
        if(votes.front()!=0x73524163u || votes.back()!=0x73524163u ||
           !std::equal(before.begin(),before.end(),saved))return 51;
        for(unsigned i=0;i<nt;++i)
            if(votes[i+1]!=(out[tc+13*nt+i]&0xf0f0f0f0u))return 52;
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++)for(unsigned q=0;q<4;q++){
            const unsigned vote=out[tc+13*nt+y*tx+x]>>(8*q+4);
            if((vote&15u)!=OpenMe::angleVote(tm,refs[0],x,y,q))return 42;
        }
    }
    std::printf("Directional ramps=4 ties=1\n");
    // Independent matrices exercise the fixed-point math, the transpose
    // and deterministic ties without linking SVT into this test.
    std::array<uint16_t,6*11*64> coeff{};
    for(auto& v:coeff)v=uint16_t(850+rng()%360);
    const unsigned entries=av2::Dip::words(tw,th);
    if(entries>3*tc)return 16;
    std::vector<uint32_t> grid(entries+2,0xffffffffu);
    for(unsigned pass=0;pass<2;pass++){
        if(pass)std::fill_n(images.data(),ts*th,0);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,2,8,grid.data()+1,coeff.data());
        if(!txMe.dip || txMe.dip->verify(refs[0],tw,th,grid.data()+1))return 17;
        if(grid.front()!=~0u||grid.back()!=~0u||(out.back()>>24)!=0xb1u)return 18;
        unsigned valid=0;
        for(unsigned j=1;j<=entries;j++)if(grid[j]){
            if(pass && grid[j]!=0x1000f003u)return 19;
            ++valid;
        }
        if(!valid)return 20;
    }
    // One result per 128x128 tree, including zeroes on incomplete edges.
    // Check merge, fallback and mixed leaf choices against the CPU oracle.
    for(unsigned pass=0;pass<3;pass++){
        if(pass==0)std::fill(images.begin(),images.end(),128);
        if(pass)for(unsigned y=0;y<th;y++)for(unsigned x=0;x<tw;x++){
            const unsigned scale=pass==1?(x/64%2?7:1):96;
            images[y*ts+x]=uint8_t(128+((x+y)%2?int(scale):-int(scale)));
        }
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,0,0,2);
        const unsigned sx=(tw+127)/128,sy=(th+127)/128;
        for(unsigned y=0;y<sy;y++)for(unsigned x=0;x<sx;x++){
            unsigned v=out[tc+11*nt+y*sx+x];
            unsigned expected=x>=tw/128||y>=th/128?0u:pass==0?0xd4000010u:pass==1?0xd400020au:0xd400040fu;
            if(v!=expected||v!=OpenMe::seedTree(tm,refs,tw,th,x,y))return 59;
        }
        std::printf("Seed pass=%u roots=%u\n",pass,sx*sy);
    }
    // At variance 36 a common vector should retain 64x64 leaves
    // under the coarser policy. The fine policy must split all four.
    for(unsigned y=0;y<th;y++)for(unsigned x=0;x<tw;x++)
        images[y*ts+x]=uint8_t(128+((x+y)%2?6:-6));
    for(unsigned policy:{4u,6u}){
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,0,0,policy);
        const unsigned sx=(tw+127)/128,sy=(th+127)/128;
        for(unsigned y=0;y<sy;y++)for(unsigned x=0;x<sx;x++){
            unsigned v=out[tc+11*nt+y*sx+x];
            unsigned expected=x>=tw/128||y>=th/128?0u:policy==6?0xd4000000u:0xd400000fu;
            if(v!=expected||v!=OpenMe::seedTree(tm,refs,tw,th,x,y,policy>=5))return 60;
        }
        std::printf("Seed threshold=%u roots=%u\n",policy,sx*sy);
    }
    // Extreme offsets exceed 32 bits if squared before the mean correction.
    // Update in place, keeping the same plane addresses and identities.
    for(unsigned pass=0;pass<3;pass++){
        std::fill(images.begin(),images.end(),pass==0?255:0);
        for(unsigned y=0;y<th;y++)for(unsigned x=0;x<tw;x++)
            images[y*ts+x]=pass==0?0:pass==1?255:uint8_t((x&1)*255);
        std::fill(out.begin(),out.end(),~0u);
        txMe.run(txGpu,0,tm,refs,tw,th,false,3,out.data(),out.data()+tc,
                 false,true,true,10,3,5,true,3,true,3,17,0,nullptr,nullptr,5,1,0,4);
        for(unsigned y=0;y<ty;y++)for(unsigned x=0;x<tx;x++)for(unsigned q=0;q<4;q++){
            unsigned v=(out[tc+12*nt+y*tx+x]>>(8*q))&255u;
            unsigned expected=(x<tm.nx && y<tm.ny && pass!=2)?1u:0u;
            if(v!=expected||v!=OpenMe::stopVote(tm,refs,tw,th,x,y,q))return 58;
        }
    }
    std::printf("Stop offsets=-255,+255,alternating quadrants=%u\n",12*nt);
    return 0;
}
