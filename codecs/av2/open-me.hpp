#pragma once
#include "hooks.h"
#include "dip.hpp"
#include "../../compute/motion/search.hpp"
#include <array>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>
#include <cstdint>

namespace vkcf::av2 {
struct MotionTable {
    static constexpr uint32_t cost(uint32_t word){return word&0xfffffu;}
    static constexpr uint32_t vectorBits(uint32_t word){
        const unsigned x=((word>>20)&63u)^32u,y=(word>>26)^32u;
        return ((x-32u)&65535u)|((y-32u)<<16);
    }
    unsigned nx,ny,refs;
    std::vector<uint32_t> words;
    MotionTable(unsigned w,unsigned h,unsigned n):nx(w/64),ny(h/64),refs(n),words(nx*ny*n*85){}
    const uint32_t* block(unsigned bx,unsigned by)const{
        return bx<nx&&by<ny?words.data()+(by*nx+bx)*refs*85:nullptr;
    }
};

struct OpenMe {
    static constexpr unsigned cacheSize=8, maxRefs=7;
    static std::array<uint32_t,7> referenceVotes(const MotionTable& t,const uint32_t* decisions,unsigned pitch){
        std::array<uint32_t,7> bins{};
        for(unsigned y=0;y<t.ny;y++)for(unsigned x=0;x<t.nx;x++){
            const auto* costs=t.block(x,y);
            for(unsigned q=0;q<4;q++)for(unsigned sub=0;sub<4;sub++){
                const unsigned row=4*y+2*(q/2)+sub/2,col=4*x+2*(q%2)+sub%2;
                if(!(decisions[row*pitch+col]&(16u<<10)))continue;
                const auto* b=costs+5+4*q+sub;
                unsigned selected=0;
                for(unsigned i=1;i<t.refs;i++)
                    if(MotionTable::cost(b[85*i])<MotionTable::cost(b[85*selected]))selected=i;
                bins[selected]++;
            }
        }
        return bins;
    }
    static unsigned layerBudget(unsigned mode,unsigned confidence,unsigned busy){
        const unsigned policy=mode;
        const bool adjust=mode==25||mode==27||mode==29;
        const bool shift=mode==21||mode==23||adjust,full=mode==23||adjust;
        if(mode==19||shift)mode=9;
        if(mode==14)mode=8;
        if(mode==13||mode==15||mode==17)mode=9;
        if((mode!=7&&mode!=8&&mode!=9&&mode!=11)||busy>100||confidence>100)
            throw std::invalid_argument("AV2 layered budget");
        unsigned tier=confidence<25?0:confidence<50?1:confidence<77?2:3;
        unsigned early=0,mid=tier?tier-1:0,late=tier,last=tier*2;
        if(mode!=8){
            unsigned load=std::min(7u,(busy+1)/2+(100-confidence)/14);
            if(mode==11)load=tier*2;
            early=load/2+(mode==9?2:0);
            mid=std::min(7u,load+(mode==9?2:1));
            late=std::min(7u,mid+1);
            last=2+load/2;
            if(shift){
                if(load<3){
                    last=full?0:1;
                    if(adjust&&load==0)mid=policy==25?3:4;
                    if(adjust&&load)last=2;
                }
                else{
                    early=std::min(7u,early+2);
                    mid=late=7;
                    if(policy!=29)last+=2;
                }
            }
        }
        return 0xa8000000u|(busy<<19)|(confidence<<12)|(last<<9)|(late<<6)|(mid<<3)|early;
    }
    static unsigned inBytes(unsigned w,unsigned h){return (cacheSize+1)*w*h+Dip::matrixBytes;}
    std::unique_ptr<Dip> dip;
    static unsigned rayWords(unsigned w,unsigned h){return 2*((w+31)/32)*((h+31)/32);}
    static unsigned outBytes(unsigned w,unsigned h,bool withDip=false,bool rays=false){return ((rays?rayWords(w,h):0)+(withDip?Dip::words(w,h):0)+(w/64)*(h/64)*85*maxRefs+((w+15)/16)*((h+15)/16)+15*((w+63)/64)*((h+63)/64)+1)*4;}
    struct Resident {
        uint64_t id=0,stamp=0;
        const uint8_t* address=nullptr;
        // Compare the exact luma plane on reuse. A pooled PA object can
        // be repopulated in place or changed by filtering.
        std::vector<uint8_t> mirror;
    };
    vk::UniquePipeline pipe;
    std::array<Resident,cacheSize> cache;
    uint64_t clock=0,uploads=0,hits=0,verified=0,differences=0;
    explicit OpenMe(compute::Search& g){
        static const uint32_t shader[]=
#include "av2_open_me.inc"
        ;
        pipe=compute::kernel(*g.device,*g.layout,shader,sizeof(shader));
    }
    static unsigned mortonX(unsigned i){return (i&1)|((i>>1)&2)|((i>>2)&4);}
    void audit(const MotionTable& table,const VkcfMePlane* planes,int w,int h){
        auto load=[&](unsigned f,int x,int y){
            return int(planes[f].data[std::clamp(y,0,h-1)*planes[f].stride+std::clamp(x,0,w-1)]);
        };
        for(unsigned by=0;by<table.ny;by++)for(unsigned bx=0;bx<table.nx;bx++){
            unsigned index=by*table.nx+bx;
            if(w*h>512*512 && index%113 && !(bx%13==0 && (by==0||by+1==table.ny))
                && !(by%11==0 && (bx==0||bx+1==table.nx)))continue;
            for(unsigned r=0;r<table.refs;r++){
                const auto* result=table.block(bx,by)+r*85;
                auto sad=[&](int x,int y,int size,int step,int dx,int dy){
                    uint32_t v=0;
                    for(int j=y;j<y+size;j+=step)for(int i=x;i<x+size;i+=step)
                        v+=std::abs(load(0,i,j)-load(r+1,i+dx,j+dy));
                    return v;
                };
                int cx=0,cy=0;
                for(int stage=0;stage<2;stage++){
                    int n=stage?5:8,scale=stage?1:4;
                    unsigned best=UINT32_MAX;
                    int px=cx,py=cy;
                    for(int k=0;k<n*n;k++){
                        int dx=px+scale*(k%n-n/2),dy=py+scale*(k/n-n/2);
                        auto err=sad(bx*64,by*64,64,stage?4:8,dx,dy)+2*(std::abs(dx)+std::abs(dy));
                        unsigned score=err*64+(k^(stage?12:36));
                        if(score<best){best=score;cx=dx;cy=dy;}
                    }
                }
                for(unsigned i=0;i<85;i++){
                    int size=i==0?64:i<5?32:i<21?16:8;
                    unsigned id=i==0?0:i<5?i-1:i<21?i-5:i-21;
                    int x=bx*64+size*mortonX(id),y=by*64+size*mortonX(id>>1);
                    uint32_t cost=UINT32_MAX,mv=0;
                    for(int k=0;k<10;k++){
                        int dx=k?cx+(k-1)%3-1:0,dy=k?cy+(k-1)/3-1:0;
                        auto err=sad(x,y,size,1,dx,dy);
                        if(err<cost){cost=err;mv=uint16_t(dx)|(uint32_t(dy)<<16);}
                    }
                    ++verified;
                    differences+=cost!=MotionTable::cost(result[i])||mv!=MotionTable::vectorBits(result[i]);
                }
            }
        }
    }
    uint64_t treeChecks=0,treeErrors=0,tableBytes=0;
    // Scalar audit of the blended luma ranking. Decode the published MV
    // table in eighth-pel units, including negative half-sample positions.
    static unsigned blendMask(const VkcfMePlane* planes,unsigned refs,unsigned w,unsigned h,
                              unsigned x,unsigned y,const uint32_t* anchors,bool broad){
        if(refs<2||refs>7||x>=w/64||y>=h/64)return 0;
        unsigned single[7]{},pair[21]{};
        for(unsigned j=2;j<64;j+=4)for(unsigned i=2;i<64;i+=4){
            const int sx=int(64*x+i),sy=int(64*y+j);
            const int target=planes[0].data[sy*planes[0].stride+sx];
            int value[7];
            for(unsigned r=0;r<refs;r++){
                const auto& p=planes[r+1];
                int mx=int(anchors[r]&511)-256,my=int(anchors[r]>>9&511)-256;
                int sum=0;
                for(int dy:{0,4})for(int dx:{0,4}){
                    // Round toward the two adjacent samples, using positive
                    // biased coordinates so truncation also works left of 0.
                    int xx=std::clamp(sx+(mx+256+dx)/8-32,0,int(w)-1);
                    int yy=std::clamp(sy+(my+256+dy)/8-32,0,int(h)-1);
                    sum+=p.data[yy*p.stride+xx];
                }
                value[r]=(sum+2)/4;
                single[r]+=std::abs(value[r]-target);
                for(unsigned a=0;a<r;a++)pair[r*(r-1)/2+a]+=std::abs((value[r]+value[a]+1)/2-target);
            }
        }
        if(*std::min_element(single,single+refs)>1536)return 0;
        unsigned best=*std::min_element(pair,pair+refs*(refs-1)/2),mask=0,k=0;
        for(unsigned b=1;b<refs;b++)for(unsigned a=0;a<b;a++,k++){
            unsigned solo=std::min(single[a],single[b]);
            bool weak=broad?(pair[k]>=solo && pair[k]>best+best/16+16):
                (pair[k]>solo+solo/8+32 && pair[k]>best+best/8+32);
            if(weak)mask|=1u<<k;
        }
        return mask;
    }
    static unsigned warpMask(const uint32_t* block,unsigned refs,bool fast){
        if(!block||!refs||refs>maxRefs)return 0;
        unsigned bits=0;
        for(unsigned q=0;q<4;q++){
            unsigned best=0xfffffu,mins[4]={0xfffffu,0xfffffu,0xfffffu,0xfffffu};
            for(unsigned r=0;r<refs;r++){
                const auto ref=block+85*r;
                best=std::min(best,MotionTable::cost(ref[1+q]));
                for(unsigned i=0;i<4;i++)mins[i]=std::min(mins[i],MotionTable::cost(ref[5+4*q+i]));
            }
            for(unsigned r=0;r<refs;r++){
                const auto ref=block+85*r;
                const unsigned parent=MotionTable::cost(ref[q+1]);
                unsigned different=0,competitive=0,total=0;
                for(unsigned i=0;i<4;i++){
                    const auto v=ref[5+4*q+i];
                    different+=MotionTable::vectorBits(v)!=MotionTable::vectorBits(ref[1+q]);
                    competitive+=MotionTable::cost(v)<=mins[i]+mins[i]/8+24;
                    total+=MotionTable::cost(v);
                }
                if(total>parent)continue;
                bool weak=best<=12288&&parent>best+best/4+192&&competitive<=unsigned(fast);
                bool stable=parent<=(fast?32768u:16384u)&&(different<=1||parent-total<=128)&&
                    parent-total<=(parent+512)/(fast?5u:10u);
                if(stable||weak)bits|=1u<<(q*8+r);
            }
        }
        return bits;
    }
    static unsigned finishMask(const uint32_t* block,unsigned refs,bool loose){
        if(!block||!refs||refs>7)return 0;
        unsigned votes=0;
        for(unsigned q=0;q<4;q++){
            unsigned best=~0u,sub=0;
            for(unsigned j=0;j<4;j++){
                unsigned minCost=~0u;
                for(unsigned r=0;r<refs;r++){
                    const auto* rec=block+85*r;
                    minCost=std::min(minCost,unsigned(MotionTable::cost(rec[5+4*q+j])));
                    best=std::min(best,unsigned(MotionTable::cost(rec[1+q])));
                }
                sub+=minCost;
            }
            for(unsigned r=0;r<refs;r++){
                const auto* rec=block+85*r;
                const auto word=rec[1+q];
                const unsigned cost=MotionTable::cost(word);
                if(cost>(loose?16384u:8192u)||cost<sub||
                   cost-best>(loose?best/3+256:best/8+96))continue;
                unsigned same=0,own=0;
                for(unsigned j=0;j<4;j++){
                    const auto child=rec[5+4*q+j];
                    same+=MotionTable::vectorBits(word)==MotionTable::vectorBits(child);
                    own+=MotionTable::cost(child);
                }
                if(own>cost || cost-sub>(cost+1024)/(loose?3:6))continue;
                if(loose||same>=2||cost-sub<=192)votes|=1u<<(8*q+r);
            }
        }
        return votes;
    }
    static unsigned translationMask(const uint32_t* block,unsigned refs,bool broad,bool rival=false,unsigned check=0){
        if(!block||refs>7)return 0;
        unsigned mask=0;
        for(unsigned q=0;q<4;++q)for(unsigned r=0;r<refs;++r){
            const auto* rec=block+85*r;
            int v[2][16]{},sad=0;
            for(unsigned k=0;k<16;++k){
                const auto word=rec[21+16*q+k];
                const auto vec=MotionTable::vectorBits(word);
                v[0][k]=int16_t(vec);
                v[1][k]=int16_t(vec>>16);
                sad+=int(MotionTable::cost(word));
            }
            const int base=int(MotionTable::cost(rec[q+1]));
            if(sad>base)continue;
            // Independently sum pairwise squared differences for centered energy.
            int total=0,fit=0;
            for(const auto& axis:v){
                int dx=0,dy=0;
                for(unsigned i=0;i<16;++i){
                    dx+=axis[i]*(int(2*mortonX(i))-3);
                    dy+=axis[i]*(int(2*mortonX(i>>1))-3);
                    for(unsigned j=0;j<i;++j){
                        const int d=axis[i]-axis[j];
                        total+=5*d*d;
                    }
                }
                fit+=dx*dx+dy*dy;
            }
            const bool modest=fit<=(broad?512:128)||fit*(broad?3:6)<=total;
            bool accept=base<=(broad?24576:12288)&&(base-sad)*(broad?4:8)<=base+256&&modest;
            if(!accept && rival && base<=49152 && (fit<=512||fit*2<=total)){
                accept=base<=4096 && base-sad<=1024;
                if(check){
                    // Form the two samples independently of the shader's
                    // alternating sum. Each grid has a zero spatial mean.
                    int shared=0;
                    for(const auto& axis:v){
                        int dx[2]{},dy[2]{};
                        for(unsigned k=0;k<16;++k){
                            int x=int(mortonX(k)),y=int(mortonX(k>>1));
                            dx[(x+y)&1]+=(2*x-3)*axis[k];
                            dy[(x+y)&1]+=(2*y-3)*axis[k];
                        }
                        shared+=4*(dx[0]*dx[1]+dy[0]*dy[1]);
                    }
                    const bool wide=check>=13;
                    const bool bounded=wide?4*(base-sad)<=3*base+1024:
                        base<=32768&&2*(base-sad)<=base+256;
                    accept|=bounded&&(shared<=(wide?256:64)||shared*(wide?4:8)<=total);
                }
                for(unsigned i=0;i<refs&&!accept;++i){
                    const auto* other=block+i*85;
                    if(i==r || 8*int(MotionTable::cost(other[1+q]))+512>=7*sad)continue;
                    unsigned wins=0;
                    for(unsigned j=5+q*4;j<9+q*4;++j)
                        wins+=MotionTable::cost(other[j])<MotionTable::cost(rec[j]);
                    accept=wins==4;
                }
            }
            if(accept)mask|=1u<<(8*q+r);
        }
        return mask;
    }
    static unsigned weakMask(const uint32_t* block,unsigned refs,bool broad){
        if(!block)return 0;
        unsigned word=0;
        auto cost=[&](unsigned r,unsigned k){return MotionTable::cost(block[85*r+k]);};
        auto least=[&](unsigned k){
            unsigned v=0xfffffu;
            for(unsigned r=0;r<refs;r++)v=std::min(v,cost(r,k));
            return v;
        };
        for(unsigned q=0;q<4;q++){
            const unsigned best=least(q+1);
            if(best>(broad?12288u:6144u))continue;
            for(unsigned r=0;r<refs;r++){
                if(cost(r,q+1)<=best+(broad?best/8+96:best/4+192))continue;
                unsigned competitive=0;
                for(unsigned k=5+q*4;k<9+q*4;k++){
                    const unsigned v=least(k);
                    competitive+=cost(r,k)<=v+v/16+12;
                }
                if(competitive<=unsigned(broad))word|=1u<<(q*8+r);
            }
        }
        return word;
    }
    static unsigned splitMask(const uint32_t* block,unsigned refs){
        unsigned mask=1u<<23;
        auto least=[&](unsigned offset){
            unsigned best=0xfffffu;
            for(unsigned r=0;r<refs;r++)best=std::min(best,MotionTable::cost(block[85*r+offset]));
            return best;
        };
        for(unsigned q=0;q<4;q++){
            const unsigned parent=least(1+q);
            unsigned sum=0,peak=0;
            for(unsigned i=0;i<4;i++){
                const unsigned child=least(5+4*q+i);
                sum+=child;peak=std::max(peak,child);
            }
            if(parent<=9216&&peak<=4096&&sum<=parent&&parent-sum<=512+parent/4)
                mask|=1u<<(19+q);
        }
        return mask;
    }
    static unsigned effortRank(const uint32_t* block,unsigned refs,unsigned word,bool rapid){
        const unsigned stable=word&31u,inter=(word>>5)&31u,clear=(word>>10)&31u;
        unsigned parent=0xfffffu,peak=0,total=0;
        for(unsigned a=0;a<refs;a++)parent=std::min(parent,MotionTable::cost(block[85*a]));
        for(unsigned i=5;i<=20;i++){
            unsigned child=0xfffffu;
            for(unsigned a=0;a<refs;a++)child=std::min(child,MotionTable::cost(block[85*a+i]));
            total+=child;peak=std::max(peak,child);
        }
        if(parent<total)return 0;
        const unsigned gain=parent-total;
        if(rapid){
            if(stable<10||inter<5||peak>4608||parent>36864||gain>10240)return 0;
            if(parent<=18432&&peak<=2560&&inter>=11&&clear>=5&&gain<=4608)return 3;
            return 1+unsigned(parent<=28672&&stable>=13&&inter>=8&&gain<=7168);
        }
        if(stable<14||inter<10||peak>3072||parent>22528||gain>5120)return 0;
        if(parent<=10240&&peak<=1536&&inter>=15&&clear>=10&&gain<=2048)return 3;
        return 1+unsigned(parent<=16384&&stable>=15&&inter>=12&&gain<=3584);
    }
    static bool lowAffineGain(const uint32_t* rec,bool rapid){
        // Independent scalar check. Recover the raster vector field, then
        // measure the centered energy explicitly instead of squaring totals.
        int64_t total=0,explained=0;
        unsigned split=0;
        for(unsigned i=0;i<16;i++)split+=MotionTable::cost(rec[5+i]);
        const unsigned parent=MotionTable::cost(*rec);
        if(split>parent||parent>(rapid?196608u:98304u)||
           100u*(parent-split)>(rapid?55u:30u)*parent+51200u)return false;
        for(unsigned axis=0;axis<2;axis++){
            int values[16],mean=0;
            int64_t xSlope=0,ySlope=0;
            for(int y=0;y<4;y++)for(int x=0;x<4;x++){
                const unsigned k=(x&1)+2*(y&1)+4*(x>>1)+8*(y>>1);
                int v=int16_t(MotionTable::vectorBits(rec[5+k])>>(16*axis));
                values[4*y+x]=v;
                mean+=v;
                xSlope+=v*(2*x-3);ySlope+=v*(2*y-3);
            }
            for(int v:values)total+=5LL*(16*v-mean)*(16*v-mean);
            explained+=xSlope*xSlope+ySlope*ySlope;
        }
        total/=16;
        return explained<=total&&(total<=(rapid?2560:640)||100*explained<=(rapid?45:22)*total);
    }
    static unsigned localVote(const MotionTable& table,const VkcfMePlane& pic,unsigned x,unsigned y,bool rapid){
        const auto block=table.block(x/4,y/4);
        if(!block)return 0;
        const unsigned k=x%2+2*(y%2)+4*((x/2)%2)+8*((y/2)%2);
        auto best=block;
        for(unsigned r=1;r<table.refs;r++)
            if(MotionTable::cost(block[85*r+5+k])<MotionTable::cost(best[5+k]))best=block+85*r;
        unsigned err=MotionTable::cost(best[5+k]),sum=0,mask=0;
        for(unsigned i=0;i<4;i++){
            unsigned v=MotionTable::cost(best[21+4*k+i]);
            sum+=v;
            if(v<=(rapid?896u:512u))mask|=1u<<i;
        }
        if(sum>err||err-sum>(err*(rapid?18u:9u))/100+(rapid?72u:32u))return 0;
        if(mask!=15||err>(rapid?1664u:896u))return mask;
        const int left=int(16*x),top=int(16*y);
        auto pixel=[&](int u,int v){return int(pic.data[std::max(v,0)*pic.stride+std::max(u,0)]);};
        int dc=4,hor=0,ver=0,flat=0;
        for(int i=0;i<16;i+=4)dc+=pixel(left-1,top+i)+pixel(left+i,top-1);
        for(int j=0;j<16;j+=4)for(int i=0;i<16;i+=4){
            const int v=pixel(left+i,top+j);
            flat+=std::abs(v-dc/8);hor+=std::abs(v-pixel(left-1,top+j));ver+=std::abs(v-pixel(left+i,top-1));
        }
        const unsigned intra=16*std::min({flat,hor,ver});
        if(err>(rapid?384u:192u)&&err>intra*(rapid?4u:3u)/4)return mask;
        return err<=(rapid?960u:512u)&&(err<=128u||err<=intra/2)?63u:31u;
    }
    static unsigned spatialCost(const VkcfMePlane& pic,unsigned x,unsigned y){
        auto get=[&](int u,int v){return int(pic.data[std::max(0,v)*pic.stride+std::max(0,u)]);};
        unsigned cost=0;
        for(int sy=y;sy<int(y)+64;sy+=16)for(int sx=x;sx<int(x)+64;sx+=16){
            int dc=4;
            for(int k=0;k<16;k+=4)dc+=get(sx+k,sy-1)+get(sx-1,sy+k);
            int flat=0,horiz=0,vert=0;
            for(int j=0;j<16;j+=4)for(int i=0;i<16;i+=4){
                int v=get(sx+i,sy+j);
                flat+=std::abs(v-dc/8);
                horiz+=std::abs(v-get(sx-1,sy+j));
                vert+=std::abs(v-get(sx+i,sy-1));
            }
            cost+=16*std::min({flat,horiz,vert});
        }
        return cost;
    }
    void auditTree(const MotionTable& table,const uint32_t* out,unsigned w,unsigned h,
                   unsigned tree,const VkcfMePlane& pic,unsigned coherence=0){
        unsigned pitch=(w+15)/16,rows=(h+15)/16;
        for(unsigned y=0;y<rows;y+=8)for(unsigned x=0;x<pitch;x+=8){
            uint32_t expected[64];
            bool merge=true;
            uint32_t mv=0,ref=0;
            std::fill_n(expected,64,16u);
            for(unsigned q=0;q<4;q++){
                auto block=table.block(x/4+q%2,y/4+q/2);
                if(!block){merge=false;continue;}
                uint32_t err[16],best=UINT32_MAX,bestMv=0,bestRef=0,sum=0,peak=0;
                for(unsigned r=0;r<table.refs;r++)if(MotionTable::cost(block[r*85])<best){
                    best=MotionTable::cost(block[r*85]);bestMv=MotionTable::vectorBits(block[r*85]);bestRef=r;
                }
                if(!q){mv=bestMv;ref=bestRef;}
                bool prefer32=false;
                if(coherence>=3){
                    unsigned split=0;
                    for(unsigned i=1;i<=4;i++){
                        unsigned cost=UINT32_MAX;
                        for(unsigned r=0;r<table.refs;r++)cost=std::min(cost,MotionTable::cost(block[r*85+i]));
                        split+=cost;
                    }
                    prefer32=split<best && best-split>512+best/16;
                }
                for(unsigned k=0;k<16;k++){
                    err[k]=UINT32_MAX;
                    for(unsigned r=0;r<table.refs;r++)err[k]=std::min(err[k],MotionTable::cost(block[r*85+5+k]));
                    sum+=err[k];peak=std::max(peak,err[k]);
                }
                uint32_t guide=0;
                if(tree==3){
                    merge&=best<=14336&&best<=sum+3584&&peak<=1920&&
                           (!coherence||bestMv==mv)&&(coherence<2||bestRef==ref)&&!prefer32;
                    if(best<=16384&&best<=sum+4096&&peak<=2048){
                        unsigned spatial=spatialCost(pic,x*16+(q%2)*64,y*16+(q/2)*64);
                        unsigned mask=3,flags=best<=6144||best*4<=spatial*3?1:0;
                        if(best<=4096&&peak<=640&&!bestMv)flags=3;
                        for(unsigned r=2;r<table.refs;r++)
                            if(MotionTable::cost(block[r*85])<=best+best/5+512)mask|=1u<<r;
                        guide=mask<<16|flags<<8;
                    }
                }else merge&=best<=11264&&best<=sum+1536&&peak<=1536&&bestMv==mv;
                for(unsigned k=0;k<16;k++){
                    unsigned idx=(q/2*4+mortonX(k>>1))*8+q%2*4+mortonX(k);
                    expected[idx]=tree==3?(guide|(prefer32||peak>2560||best>sum+6144?32u:64u)):
                        err[k]>2048?16:best>sum+2800||peak>2048?32:64;
                }
            }
            for(unsigned j=0;j<8&&y+j<rows;j++)for(unsigned i=0;i<8&&x+i<pitch;i++){
                ++treeChecks;
                uint32_t value=expected[j*8+i];
                if(merge)value=(value&~255u)|128u;
                treeErrors+=out[(y+j)*pitch+x+i]!=value;
            }
        }
    }
    uint64_t dirCosts=0,dirChecks=0,dirErrors=0;
    void auditDirections(const VkcfMePlane& plane,const uint32_t* masks,unsigned w,unsigned h){
        constexpr int dx[8]={0,-2,2,-2,-1,-2,-2,1},dy[8]={-2,0,-2,-2,-2,-1,1,-2};
        constexpr unsigned norm[8]={256,256,181,181,229,229,229,229};
        unsigned pitch=(w+63)/64;
        for(unsigned y=0;y<h;y+=64)for(unsigned x=0;x<w;x+=64){
            uint32_t expected=0;
            if(x+64<=w&&y+64<=h){
                std::array<std::pair<uint32_t,unsigned>,8> order;
                for(int k=0;k<8;k++){
                    unsigned total=0;
                    for(unsigned j=y+2;j<y+64;j+=4)for(unsigned i=x+2;i<x+64;i+=4){
                        unsigned a=std::min(w-1,i+dx[k]),b=j+dy[k];
                        total+=std::abs(int(plane.data[j*plane.stride+i])-int(plane.data[b*plane.stride+a]));
                    }
                    order[k]={total*norm[k],k};
                }
                std::sort(order.begin(),order.end());
                expected=(1u<<order[0].second)|(1u<<order[1].second);
                if(order[0].first<=65536)expected|=256;
            }
            ++dirChecks;
            dirErrors+=expected!=masks[(y/64)*pitch+x/64];
        }
    }
    uint64_t compoundCount=0,compoundChecked=0,compoundErrors=0;
    // Reconstruct the ranked sets independently from the uncompressed planes.
    uint64_t probeCosts=0,probeChecks=0,probeErrors=0,anchorChecks=0,anchorErrors=0,anchors=0;
    uint64_t responseChecks=0,responseErrors=0,scoutChecks=0,scoutErrors=0;
    void auditPrecision(const MotionTable& table,const VkcfMePlane* pic,const uint32_t* masks,unsigned w,unsigned h,bool vectors,
                        const uint32_t* response=nullptr,bool exhaustive=false,const uint32_t* scout=nullptr){
        unsigned pitch=(w+63)/64;
        for(unsigned y=0;y<(h+63)/64;y++)for(unsigned x=0;x<pitch;x++){
            auto block=table.block(x,y);
            if(!exhaustive && block && w*h>512*512 && x && y && x+1<table.nx && y+1<table.ny && (y*pitch+x)%79)continue;
            unsigned expected=0,minimum=65535,scores[7]{};
            unsigned grades=0,spans[7]{};
            uint32_t expectedAnchor[7];
            std::fill_n(expectedAnchor,7,UINT32_MAX);
            if(block)for(unsigned r=0;r<table.refs;r++){
                auto mv=MotionTable::vectorBits(block[r*85]);
                int dx=int(mv&65535u),dy=int(mv>>16);
                if(dx>=32768)dx-=65536;
                if(dy>=32768)dy-=65536;
                auto& plane=pic[r+1];
                auto value=[&](int i,int j){
                    return int(plane.data[std::clamp(j,0,int(h)-1)*plane.stride+std::clamp(i,0,int(w)-1)]);
                };
                unsigned best=UINT32_MAX,full=0,peak=0;
                int shiftX=0,shiftY=0;
                // Tie order agrees with full, horizontal, vertical, diagonal.
                for(int k=0;k<9;k++){
                    const int a=k==1||k==5||k==7?-1:k==2||k==6||k==8?1:0;
                    const int b=k==3||k==5||k==6?-1:k==4||k==7||k==8?1:0;
                    unsigned sum=0;
                    for(int j=2;j<64;j+=4)for(int i=2;i<64;i+=4){
                        int px=int(x)*64+i,py=int(y)*64+j;
                        int v=pic[0].data[py*pic[0].stride+px],u=px+dx,t=py+dy;
                        int prediction=(value(u,t)+value(u+a,t)+value(u,t+b)+value(u+a,t+b)+2)/4;
                        sum+=std::abs(v-prediction);
                    }
                    peak=std::max(peak,sum);
                    if(sum<best){best=sum;shiftX=a;shiftY=b;}
                    if(!a&&!b)full=sum;
                }
                const unsigned span=peak-best;
                spans[r]=span;
                unsigned grade=0;
                if(best<=2048&&span<=256)++grade;
                if(best<=1024&&span<=96)++grade;
                if(best<=448&&span<=32)++grade;
                grades|=grade<<(2*r);
                expectedAnchor[r]=unsigned(256+dx*8+shiftX*4)|
                    (unsigned(256+dy*8+shiftY*4)<<9)|(std::min(16383u,best)<<18);
                if(full<=1024 && full-best<=8+full/32)expected|=1u<<r;
                if(full<=1792 && full-best<=16+full/16)expected|=1u<<(8+r);
                scores[r]=best;
                minimum=std::min(minimum,best);
                if(!mv && (block[r*85]&0xfffffu)<=8192 && full<=512 && full-best<=8+full/32)
                    expected|=1u<<(24+r);
            }
            if(minimum<=1280){
                expected|=0x80000000u;
                if(minimum<=512)expected|=1u<<23;
                for(unsigned r=0;r<table.refs;r++)
                    if(scores[r]<=minimum+minimum/8+40)expected|=1u<<(16+r);
            }
            if(scout){
                unsigned bestSad=0xfffffu,word=0;
                if(block)for(unsigned i=0;i<table.refs;i++)bestSad=std::min(bestSad,block[i*85]&0xfffffu);
                if(block)for(unsigned i=0;i<table.refs;i++){
                    const auto src=block+i*85;
                    const unsigned sad=src[0]&0xfffffu,score=scores[i];
                    unsigned split=0,g=0;
                    for(int q=1;q<=4;q++)split+=src[q]&0xfffffu;
                    const unsigned gain=sad-std::min(sad,split);
                    if(minimum<=2048 && bestSad<=32768 && score>minimum+minimum/8+32 && sad>bestSad+bestSad/8+512){
                        g=score>2*minimum+128 && sad>2*bestSad+2048?3:
                          score>minimum+minimum/3+64 && sad>bestSad+bestSad/3+1024?2:1;
                    }else if(score<=1536 && spans[i]<=192 && gain<=sad/4+512){
                        g=score<=384 && spans[i]<=24 && gain<=sad/16+128?6:
                          score<=768 && spans[i]<=80 && gain<=sad/8+256?5:4;
                    }
                    word|=g<<(4*i);
                }
                ++scoutChecks;
                scoutErrors+=word!=scout[y*pitch+x];
                continue;
            }
            if(response){
                ++responseChecks;
                responseErrors+=grades!=response[y*pitch+x];
                continue;
            }
            if(vectors)for(unsigned r=0;r<7;r++){
                ++anchorChecks;
                anchorErrors+=masks[pitch*((h+63)/64)+7*(y*pitch+x)+r]!=expectedAnchor[r];
            }
            ++probeChecks;
            probeErrors+=masks[y*pitch+x]!=expected;
        }
    }
    void auditPairs(const MotionTable& table,const VkcfMePlane* pic,const uint32_t* masks,unsigned w,unsigned h){
        unsigned pitch=(w+63)/64;
        for(unsigned y=0;y<(h+63)/64;y++)for(unsigned x=0;x<pitch;x++){
            auto block=table.block(x,y);
            if(block && w*h>512*512 && x && y && x+1<table.nx && y+1<table.ny && (y*pitch+x)%79)continue;
            unsigned expected=0;
            if(block&&table.refs>=2){
                uint32_t single[7]={},pair[21]={};
                int dx[7],dy[7];
                for(unsigned r=0;r<table.refs;r++){
                    auto mv=MotionTable::vectorBits(block[r*85]);
                    dx[r]=int(mv&65535u);dy[r]=int(mv>>16);
                    if(dx[r]>=32768)dx[r]-=65536;
                    if(dy[r]>=32768)dy[r]-=65536;
                }
                for(int j=2;j<64;j+=4)for(int i=2;i<64;i+=4){
                    int px=int(x)*64+i,py=int(y)*64+j;
                    int cur=pic[0].data[py*pic[0].stride+px],v[7];
                    unsigned k=0;
                    for(unsigned a=0;a<table.refs;a++){
                        auto& plane=pic[a+1];
                        int u=std::clamp(px+dx[a],0,int(w)-1),s=std::clamp(py+dy[a],0,int(h)-1);
                        v[a]=plane.data[s*plane.stride+u];
                        single[a]+=std::abs(v[a]-cur);
                        for(unsigned b=0;b<a;b++)pair[k++]+=std::abs(cur-(v[a]+v[b]+1)/2);
                    }
                }
                unsigned n=table.refs*(table.refs-1)/2;
                auto s=*std::min_element(single,single+table.refs);
                auto p=*std::min_element(pair,pair+n);
                if(std::min(s,p)<=1024){
                    expected=1u|(3u<<21);
                    if(std::min(s,p)<=512)expected|=1u<<28;
                    for(unsigned i=0;i<n;i++)if(pair[i]<=p+p/8+40)expected|=1u<<i;
                    for(unsigned r=0;r<table.refs;r++)if(single[r]<=s+s/6+40)expected|=1u<<(21+r);
                }
            }
            ++compoundChecked;
            compoundErrors+=masks[y*pitch+x]!=expected;
        }
    }
    // Independent integer matrix reference. The shader uses butterflies.
    static unsigned residualVote(const MotionTable& table,const VkcfMePlane* planes,
                                 unsigned w,unsigned h,unsigned bx,unsigned by,unsigned cell){
        const auto* base=table.block(bx,by);
        if(!base)return 0;
        const unsigned i=5+(cell&1)+((cell&2)<<1)+((cell&4)>>1)+(cell&8);
        unsigned best=0;
        for(unsigned r=1;r<table.refs;r++)
            if(MotionTable::cost(base[r*85+i])<MotionTable::cost(base[best*85+i]))best=r;
        const unsigned rec=base[best*85+i],sad=MotionTable::cost(rec);
        if(sad>1536)return 0;
        const unsigned mv=MotionTable::vectorBits(rec);
        const int dx=int16_t(mv),dy=int16_t(mv>>16);
        const auto& ref=planes[best+1];
        constexpr int sign[4][4]={{1,1,1,1},{1,-1,1,-1},{1,1,-1,-1},{1,-1,-1,1}};
        unsigned total=0,peak=0;
        for(int j=0;j<16;j+=4)for(int k=0;k<16;k+=4){
            int tmp[4][4]={};
            for(int y=0;y<4;y++)for(int x=0;x<4;x++){
                int u=int(bx*64+(cell%4)*16)+k+x,v=int(by*64+(cell/4)*16)+j+y;
                int a=std::clamp(u+dx,0,int(w)-1),b=std::clamp(v+dy,0,int(h)-1);
                int d=int(planes[0].data[v*planes[0].stride+u])-int(ref.data[b*ref.stride+a]);
                for(int f=0;f<4;f++)tmp[y][f]+=d*sign[f][x];
            }
            unsigned ac=0;
            for(int y=0;y<4;y++)for(int x=0;x<4;x++)if(x||y){
                int sum=0;
                for(int f=0;f<4;f++)sum+=sign[y][f]*tmp[f][x];
                ac+=unsigned(std::abs(sum));
            }
            total+=ac;peak=std::max(peak,ac);
        }
        if(total>5120||peak>640)return 0;
        return (best+1)|((sad<=512&&peak<=256&&total<=2048)?8u:0u);
    }
    // Key pictures have no PA references. Only the current luma slot
    // is overwritten, leaving all resident reference slots untouched.
    void keyAngles(compute::Search& g,unsigned offset,const VkcfMePlane& src,
                   unsigned w,unsigned h,uint32_t* result){
        const unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
        auto dst=static_cast<uint8_t*>(g.input.ptr)+offset;
        for(unsigned j=0;j<h;++j)std::memcpy(dst+j*w,src.data+j*src.stride,w);
        const uint32_t pc[]={offset/4,w,h,w*h/4,0,0,24,0,0,2048};
        g.device->resetCommandPool(*g.commands);
        g.cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::OpenME);
        auto stage=vk::PipelineBindPoint::eCompute;
        g.cb.bindPipeline(stage,*pipe);
        g.cb.bindDescriptorSets(stage,*g.layout,0,1,&g.ds,0,nullptr);
        g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),pc);
        g.cb.dispatch(nx,ny,1);
        g.finish();
        std::memcpy(result,static_cast<const uint32_t*>(g.output.ptr)+13*tiles+1,tiles*4);
    }
    static unsigned angleVote(const MotionTable& table,const VkcfMePlane& src,unsigned bx,unsigned by,unsigned q){
        return table.block(bx,by)?spatialVote(src,bx,by,q):0;
    }
    static unsigned spatialVote(const VkcfMePlane& src,unsigned bx,unsigned by,unsigned q){
        const unsigned x=bx*64+32*(q&1),y=by*64+32*(q>>1);
        if(q>=4||!x||!y)return 0;
        auto pixel=[&](int dx,int dy){
            return int(src.data[(int(y)+dy)*src.stride+int(x)+dx]);
        };
        unsigned mean=32;
        for(int k=0;k<32;++k)mean+=pixel(-1,k)+pixel(k,-1);
        unsigned costs[5]{};
        for(int j=0;j<32;++j)for(int i=0;i<32;++i){
            const int v=pixel(i,j);
            costs[0]+=std::abs(v-pixel(-1,j));
            costs[1]+=std::abs(v-pixel(i,-1));
            costs[2]+=std::abs(v-pixel(std::min(31,i+j+1),-1));
            costs[3]+=std::abs(v-(i>j?pixel(i-j-1,-1):pixel(-1,j-i-1)));
            costs[4]+=std::abs(v-int(mean/64));
        }
        const unsigned best=*std::min_element(costs,costs+5);
        unsigned veto=0;
        for(unsigned k=0;k<4;++k)if(costs[k]>best+best/8+128)veto|=1u<<k;
        return veto;
    }
    static uint32_t splitWeights(const MotionTable& table,unsigned bx,unsigned by){
        const auto* rec=table.block(bx,by);
        if(!rec||!table.refs)return 0;
        uint32_t word=0;
        for(unsigned q=0;q<4;q++)for(unsigned c=0;c<4;c++){
            unsigned error=0;
            for(unsigned k=0;k<4;k++){
                unsigned minCost=~0u;
                for(unsigned ref=0;ref<table.refs;ref++)
                    minCost=std::min(minCost,MotionTable::cost(rec[85*ref+21+16*q+4*c+k]));
                error+=minCost;
            }
            const unsigned pos=(q%2)*2+(q/2)*8+c%2+(c/2)*4;
            word|=(error<256u?1u:error<640u?2u:3u)<<(2*pos);
        }
        return word;
    }
    // Scalar oracle uses trigonometry for the slopes and reads the source
    // plane directly, independently of the shader's lane layout and LUT.
    static uint64_t rayMask(const VkcfMePlane& src,unsigned w,unsigned h,unsigned bx,unsigned by,unsigned policy){
        if(!bx||!by||bx>=w/32||by>=h/32||policy<1||policy>6)return 0;
        static const auto steps=[](){
            constexpr int base[]={180,90,45,135,67,113,157,203};
            std::array<std::array<int,2>,56> result{};
            for(int k=0;k<56;k++){
                int deg=base[k/7]+3*(k%7-3);
                double t=std::tan(deg*3.14159265358979323846/180.0);
                result[k]={deg>=180?-8192:int(std::lround(64/t)),deg<=90?0:int(std::lround(64*t))};
            }
            return result;
        }();
        const int stride=int(src.stride);
        const int ox=int(bx)*32,oy=int(by)*32;
        unsigned costs[56]{};
        for(int y=2;y<32;y+=4)for(int x=2;x<32;x+=4){
            int sample=src.data[(oy+y)*stride+ox+x];
            for(int k=0;k<56;k++){
                int u=x*64+(y+1)*steps[k][0],v=y*64+(x+1)*steps[k][1];
                int col=u>=-64?std::min({ox+63,ox+((u+32)>>6),int(w)-1}):ox-1;
                int row=u>=-64?oy-1:std::min(oy+std::clamp((v+32)>>6,-1,63),int(h)-1);
                costs[k]+=std::abs(sample-int(src.data[row*stride+col]));
            }
        }
        const unsigned best=*std::min_element(costs,costs+56);
        const unsigned bound=best+((best+64)>>(2+(policy-1)/2));
        uint64_t mask=0;
        for(int k=0;k<56;k++)if(costs[k]>bound)mask|=uint64_t(1)<<k;
        return mask;
    }
    static unsigned fanVote(const MotionTable& table,const VkcfMePlane& src,unsigned bx,unsigned by,unsigned q,bool margin=false){
        const int x=64*int(bx)+int(q%2)*32,y=64*int(by)+int(q/2)*32;
        if(q>=4||!x||!y||!table.block(bx,by))return 0;
        const auto* origin=src.data+y*src.stride+x;
        int top[33],left[33];
        int dc=32;
        for(int t=-1;t<32;t++){
            top[t+1]=origin[t-int(src.stride)];
            left[t+1]=origin[t*int(src.stride)-1];
            if(t>=0)dc+=top[t+1]+left[t+1];
        }
        unsigned errors[9]{};
        for(int row=1;row<=32;row++)for(int col=1;col<=32;col++){
            const int sample=origin[(row-1)*src.stride+col-1];
            const int u=(row+1)/2,v=(col+1)/2;
            const int pred[]={left[row],top[col],top[std::min(32,col+row)],
                col>row?top[col-row]:left[row-col],top[std::min(32,col+u)],
                col>u?top[col-u]:left[std::max(0,row-2*col)],
                row>v?left[row-v]:top[std::max(0,col-2*row)],left[std::min(32,row+v)],dc/64};
            for(unsigned k=0;k<9;k++)errors[k]+=std::abs(sample-pred[k]);
        }
        const unsigned low=*std::min_element(errors,errors+9);
        if(margin)return std::min(255u,low/128u);
        unsigned mask=0;
        for(unsigned k=0;k<8;k++)if(errors[k]>low+low/8+128)mask|=1u<<k;
        return mask;
    }
    static unsigned stopVote(const MotionTable& table,const VkcfMePlane* planes,unsigned w,unsigned h,unsigned bx,unsigned by,unsigned q){
        const auto* words=table.block(bx,by);
        if(!words||!table.refs)return 0;
        unsigned r=0;
        for(unsigned k=1;k<table.refs;k++)
            if(MotionTable::cost(words[85*k+1+q])<MotionTable::cost(words[85*r+1+q]))r=k;
        const auto mv=MotionTable::vectorBits(words[85*r+1+q]);
        const int dx=int16_t(mv),dy=int16_t(mv>>16);
        const auto& ref=planes[r+1];
        int64_t s=0,d=0,ss=0,dd=0;
        for(int j=0;j<32;j++)for(int i=0;i<32;i++){
            const int x=int(bx*64+(q&1)*32)+i,y=int(by*64+(q>>1)*32)+j;
            const int u=std::clamp(x+dx,0,int(w)-1),v=std::clamp(y+dy,0,int(h)-1);
            const int p=planes[0].data[y*planes[0].stride+x],a=p-int(ref.data[v*ref.stride+u]);
            s+=p;d+=a;ss+=p*p;dd+=a*a;
        }
        const int64_t e=dd-d*d/1024,variance=(e+1023)/1024;
        return variance>126?0u:unsigned(variance+1)|(unsigned(2*e+2048<ss-s*s/1024)<<7);
    }
    // Scalar oracle for the sampled transform classifier. Spatial order
    // and an explicit 2-D Hadamard matrix keep this independent of GLSL.
    static uint32_t residualTree(const MotionTable& table,const VkcfMePlane* planes,unsigned w,unsigned h,
                                 unsigned x,unsigned y,unsigned profile){
        unsigned mask=0,wide=0,weak=0,first=0;
        bool merge=true;
        for(unsigned t=0;t<4;t++){
            unsigned bx=x*2+t%2,by=y*2+t/2;
            const auto* block=table.block(bx,by);
            auto pick=[&](unsigned i){
                unsigned r=0;
                for(unsigned u=1;u<table.refs;u++)
                    if(MotionTable::cost(block[85*u+i])<MotionTable::cost(block[85*r+i]))r=u;
                return (block[85*r+i]>>20)|(r<<12);
            };
            unsigned whole=0,row[2][2]{},quad=0,micro=0;
            const unsigned parent=pick(0);
            if(!t)first=parent;
            for(unsigned dy=0;dy<4;dy++)for(unsigned dx=0;dx<4;dx++){
                const unsigned band=dy/2,q=2*band+dx/2;
                const unsigned small=pick(5+4*q+2*(dy%2)+dx%2);
                const unsigned left=pick(1+band*2),right=pick(2+band*2);
                for(unsigned off:{2u,10u}){
                    auto cost=[&](unsigned id){
                        const auto& ref=planes[1+(id>>12)];
                        const int mx=int((id&63)^32)-32,my=int(((id>>6)&63)^32)-32;
                        constexpr int H[4][4]={{1,1,1,1},{1,-1,1,-1},{1,1,-1,-1},{1,-1,-1,1}};
                        int tmp[4][4]{};
                        for(int j=0;j<4;j++)for(int i=0;i<4;i++){
                            int u=int(bx*64+dx*16+off)+i,v=int(by*64+dy*16+off)+j;
                            int a=std::clamp(u+mx,0,int(w)-1),b=std::clamp(v+my,0,int(h)-1);
                            int d=int(planes[0].data[v*planes[0].stride+u])-ref.data[b*ref.stride+a];
                            for(int k=0;k<4;k++)tmp[j][k]+=H[k][i]*d;
                        }
                        unsigned sum=0;
                        for(int i=0;i<4;i++)for(int j=0;j<4;j++){
                            int v=0;
                            for(int k=0;k<4;k++)v+=tmp[k][i]*H[j][k];
                            sum+=std::abs(v);
                        }
                        return (sum+1)/2;
                    };
                    const unsigned a=cost(left),b=cost(right);
                    whole+=cost(parent);row[band][0]+=a;row[band][1]+=b;
                    quad+=dx<2?a:b;
                    if(profile>13)micro+=cost(small);
                }
            }
            unsigned fee=profile==13?96+whole/32:profile==14?48+whole/64:24+whole/128;
            unsigned halves=fee+std::min(row[0][0],row[0][1])+std::min(row[1][0],row[1][1]);
            unsigned four=quad+3*fee;
            if(profile>13)four=std::min(four,micro+7*fee);
            if(whole>std::min(halves,four)){
                mask|=1u<<t;
                if(halves<=four)wide|=1u<<t;
            }
            weak+=whole>8192;
            if(whole>2048||parent!=first)merge=false;
        }
        return 0xd4000000u|(wide<<12)|(weak<<8)|(merge&&!mask?16u:mask);
    }
    static unsigned seedTree(const MotionTable& table,const VkcfMePlane* planes,unsigned w,unsigned h,unsigned x,unsigned y,bool coarse=false,bool spatial=false,unsigned profile=0){
        if(2*x+1>=table.nx||2*y+1>=table.ny||!table.refs)return 0;
        if(spatial&&profile>=13)return residualTree(table,planes,w,h,x,y,profile);
        unsigned mask=0,weak=0,identity=0,extra=0;
        bool root=true;
        for(unsigned k=0;k<4;k++){
            const unsigned bx=2*x+k%2,by=2*y+k/2;
            const auto* b=table.block(bx,by);
            unsigned selected=0;
            for(unsigned r=1;r<table.refs;r++)
                if(MotionTable::cost(b[r*85])<MotionTable::cost(b[selected*85]))selected=r;
            const unsigned best=MotionTable::cost(b[selected*85]),token=(b[selected*85]>>20)|(selected<<12);
            if(!k)identity=token;
            unsigned sum=0,spread=0,peak=0,combined=0,detail=0;
            for(unsigned q=0;q<4;q++){
                unsigned sub=MotionTable::cost(b[1+q]);
                for(unsigned r=1;r<table.refs;r++)sub=std::min(sub,MotionTable::cost(b[r*85+1+q]));
                sum+=sub;spread=std::max(spread,sub);
                if(spatial){
                    const auto projected=bx&&by?128u*(1+fanVote(table,planes[0],bx,by,q,true)):0xfffffu;
                    const auto residual=std::min(sub,projected);
                    peak=std::max(peak,residual);
                    combined+=residual;
                    detail+=residual>(profile==2?4608u:profile==3?2560u:3328u);
                }else{
                    unsigned v=stopVote(table,planes,w,h,bx,by,q)&127u;
                    peak=std::max(peak,v?v-1:127u);
                }
            }
            if(spatial){
                const bool hard=peak>4608||spread>12288;
                weak+=hard;
                if(profile>=4){
                    const bool split=hard||peak>2560||best>sum+1024+sum/8;
                    if(split&&profile>=7){
                        unsigned costs[2]={};
                        for(unsigned axis=0;axis<2;axis++)for(unsigned i=0;i<2;i++){
                            unsigned a=1+(i<<(1-axis)),z=a+(1u<<axis);
                            unsigned left=0xfffff,right=0xfffff,pair=~0u;
                            for(unsigned r=0;r<table.refs;r++){
                                auto u=b[r*85+a],v=b[r*85+z];
                                auto l=MotionTable::cost(u),h=MotionTable::cost(v);
                                left=std::min(left,l);right=std::min(right,h);
                                auto component=[](unsigned word,int shift){return int(((word>>shift)&63u)^32u)-32;};
                                auto dist=std::abs(component(u,20)-component(v,20))+std::abs(component(u,26)-component(v,26));
                                pair=std::min(pair,l+h+std::min(4096u,384u*dist));
                            }
                            costs[axis]+=pair-left-right;
                        }
                        const unsigned gap=profile==7?256:profile==8?96:0;
                        const unsigned limit=profile==7?512:profile==8?1536:3072;
                        if(costs[0]<=limit&&costs[0]+gap<costs[1])extra|=1u<<(12+k);
                        if(profile<10&&costs[1]<=limit&&costs[1]+gap<costs[0])extra|=1u<<(16+k);
                    }else if(split&&detail>=2){
                        if(profile!=5&&combined>=12288)extra|=1u<<(12+k);
                        if(profile!=4&&peak>4608)extra|=1u<<(16+k);
                    }
                }else if(profile){
                    constexpr unsigned peaks[]={0,2304,3328,1664},limits[]={0,5632,8192,4096};
                    if(profile>3)throw std::invalid_argument("Invalid root profile");
                    const bool gain=best>sum+1536+sum/6;
                    if(detail>1||(detail&&(gain||peak>7168))||(profile==3&&peak>1792&&gain))mask|=1u<<k;
                    if(peak>peaks[profile]||combined>limits[profile])root=false;
                    continue;
                }
                if(hard||peak>2560||best>sum+1024+sum/8)mask|=1u<<k;
                if(token!=identity||best>6144||peak>1280||best>sum+384)root=false;
                continue;
            }
            weak+=peak>48||spread>6144;
            if(peak>48||spread>6144||(coarse?best>sum+2400+sum/4:peak>20||best>sum+768+sum/12))mask|=1u<<k;
            if(token!=identity||best>10240||peak>6||best>sum+512)root=false;
        }
        return 0xd4000000u|extra|(weak<<8)|(root&&!mask?16u:mask);
    }
    static unsigned contestVote(const MotionTable& table,const VkcfMePlane& src,unsigned bx,unsigned by,unsigned q,bool motion=false,bool consistent=false){
        auto block=table.block(bx,by);
        const unsigned x=bx*64+(q&1)*32,y=by*64+(q>>1)*32;
        if(!block||!x||!y)return 0;
        auto at=[&](unsigned a,unsigned b){return int(src.data[b*src.stride+a]);};
        unsigned mean=32;
        for(unsigned i=0;i<32;i++)mean+=at(x+i,y-1)+at(x-1,y+i);
        int dc=0,h=0,v=0;
        for(unsigned j=y;j<y+32;j++)for(unsigned i=x;i<x+32;i++){
            int val=at(i,j);
            dc+=std::abs(val-int(mean/64));h+=std::abs(val-at(x-1,j));v+=std::abs(val-at(i,y-1));
        }
        unsigned inter=~0u,intra=std::min({dc,h,v});
        for(unsigned r=0;r<table.refs;r++)inter=std::min(inter,block[85*r+1+q]&0xfffffu);
        if(inter>8192||inter>intra+256)return 0;
        const unsigned vote=inter>4096||4*inter+256>3*intra?1u:
                            inter<=2048&&2*inter+512<=intra?3u:2u;
        if(!motion)return vote;
        unsigned total=0,peak=0;
        for(unsigned k=0;k<4;k++){
            unsigned child=~0u;
            for(unsigned r=0;r<table.refs;r++)child=std::min(child,MotionTable::cost(block[85*r+5+4*q+k]));
            total+=child;peak=std::max(peak,child);
        }
        if(total>inter||peak>3072||inter-total>(inter+1024)/4)return vote;
        if(consistent){
            auto chosen=block;
            for(unsigned r=1;r<table.refs;r++)
                if(MotionTable::cost(block[85*r+1+q])<MotionTable::cost(chosen[1+q]))chosen=block+85*r;
            unsigned agree=0;
            for(unsigned k=5+4*q;k<9+4*q;++k){
                if(MotionTable::vectorBits(chosen[k])!=MotionTable::vectorBits(chosen[1+q]))continue;
                bool matches=true;
                for(unsigned r=0;r<table.refs;r++)
                    if(MotionTable::cost(block[85*r+k])<MotionTable::cost(chosen[k]))matches=false;
                agree+=matches;
            }
            if(agree<3)return vote;
            if(agree<4||vote==1)return vote|4u;
        }
        if(inter>5120||peak>1792||inter-total>(inter+1024)/8)return vote|4u;
        return vote|((peak<=896&&inter<=2560&&inter-total<=128)?12u:8u);
    }
    void run(compute::Search& g,unsigned offset,MotionTable& table,const VkcfMePlane* planes,
             unsigned w,unsigned h,bool check,unsigned tree,uint32_t* decisions,uint32_t* proposals,bool angular,bool probe,bool vectors,unsigned warp=0,unsigned local=0,unsigned budget=0,bool mosaic=false,unsigned fit=0,bool split=false,unsigned coherence=0,unsigned rankMode=0,unsigned txMode=0,
             uint32_t* dipVotes=nullptr,const void* matrix=nullptr,unsigned contestMode=0,unsigned angleMode=0,unsigned earlyMode=0,unsigned stopMode=0,unsigned seedMode=0,unsigned finishMode=0,bool fan=false,bool quota=false,bool response=false,bool margin=false,bool scout=false,unsigned rays=0,uint32_t* rayVotes=nullptr,unsigned rootMap=0){
        const unsigned tiles=((w+63)/64)*((h+63)/64);
        vectors=vectors && 8*tiles<=((w+15)/16)*((h+15)/16);
        const bool dualSpace=9*tiles<=((w+15)/16)*((h+15)/16);
        if(warp==10&&!dualSpace)warp=9;
        const unsigned count=((w+15)/16)*((h+15)/16);
        const bool rate=budget&&local&&tree==3&&proposals&&vectors&&warp==10&&count>9*tiles;
        mosaic=mosaic&&local&&tree==3&&proposals&&vectors&&warp==10&&count>10*tiles;
        if(budget>=13&&(!rate||mosaic||tiles<9||count<=10*tiles))
            throw std::invalid_argument("AV2 reference votes need the free mosaic slice");
        if(!proposals||!vectors||tree!=3||warp!=10||count<=11*tiles)rankMode=0;
        if(!proposals||!vectors||tree!=3||warp!=10||count<=13*tiles)txMode=0;
        if(!proposals||!vectors||tree!=3||warp!=10||count<=14*tiles)contestMode=0;
        // The TX map owns this slice when enabled.
        if(txMode||rankMode!=17||!contestMode)earlyMode=0;
        if(txMode||rankMode!=17||!contestMode||earlyMode)stopMode=0;
        if(txMode||rankMode!=17||!contestMode||earlyMode||stopMode)seedMode=0;
        if(stopMode!=9||rankMode!=17||contestMode!=5||earlyMode||txMode||seedMode)finishMode=0;
        // The optional base-layer map shares the slice used by other policies.
        margin=margin&&!response&&!quota&&stopMode==13&&angleMode==1&&contestMode==5&&!earlyMode&&!finishMode&&!txMode&&!seedMode;
        response=response&&!quota&&!fan&&stopMode==13&&contestMode==5&&!earlyMode&&!finishMode&&!txMode&&!seedMode;
        quota=quota&&stopMode==13&&contestMode==5&&!fan&&!earlyMode&&!finishMode&&!txMode&&!seedMode;
        scout=scout&&margin&&!fan&&count>15*tiles&&rankMode==17;
        if(margin && count<=15*tiles)fan=false;
        fan=fan&&stopMode==13&&angleMode==1&&contestMode==5&&!earlyMode&&!finishMode&&!seedMode&&!txMode;
        const unsigned roots=((w+127)/128)*((h+127)/128);
        if(rootMap&&(rootMap>36||!margin||rays||dipVotes||count<=15*tiles+roots||g.outputCapacity<outBytes(w,h,false,true)))
            throw std::invalid_argument("AV2 root map capacity or policy");
        if(rays&&(!rayVotes||!margin||!fan||dipVotes||rays>6||g.outputCapacity<outBytes(w,h,false,true)))
            throw std::invalid_argument("AV2 ray map capacity or policy");
        if(rate)proposals[count-1]=0;
        const unsigned size=w*h;
        auto dst=static_cast<uint8_t*>(g.input.ptr)+offset;
        auto copy=[&](uint8_t* out,const VkcfMePlane& in){
            for(unsigned j=0;j<h;j++)std::memcpy(out+j*w,in.data+j*in.stride,w);
        };
        copy(dst,planes[0]);
        uint32_t slots=0,used=0;
        for(unsigned r=0;r<table.refs;r++){
            auto& ref=planes[r+1];
            unsigned choice=cacheSize,victim=cacheSize;
            for(unsigned i=0;i<cacheSize;i++){
                auto& c=cache[i];
                if(c.stamp && c.id==ref.id && c.address==ref.data){
                    unsigned y=0;
                    while(y<h&&!std::memcmp(c.mirror.data()+y*w,ref.data+y*ref.stride,w))++y;
                    if(y==h){choice=i;++hits;break;}
                }
                if(!(used&(1u<<i))&&(victim==cacheSize||c.stamp<cache[victim].stamp))victim=i;
            }
            if(choice==cacheSize){
                if(victim>=cacheSize)throw std::logic_error("AV2 ME cache index");
                choice=victim;
                auto& slot=cache[choice];
                slot.mirror.resize(size);
                copy(slot.mirror.data(),ref);
                std::memcpy(dst+(choice+1)*size,slot.mirror.data(),size);
                slot.id=ref.id;slot.address=ref.data;++uploads;
            }
            cache[choice].stamp=++clock;
            used|=1u<<choice;
            slots|=(choice+1)<<(4*r);
        }
        struct {uint32_t base,w,h,plane,slots,refs,tree,coherence,rankMode,txMode;} pc{offset/4,w,h,size/4,slots,table.refs,0,coherence,rankMode,txMode|(contestMode?256u:0u)|(contestMode>=7?512u:0u)|(contestMode>=9?1024u:0u)|(angleMode&&contestMode?2048u:0u)|(earlyMode?4096u:0u)|(earlyMode>=3?8192u:0u)|((stopMode||seedMode)?(stopMode>=5?32768u:16384u):0u)|(stopMode>=7?65536u:0u)|(stopMode>=9?131072u:0u)|(finishMode?262144u:0u)|(finishMode>=3?524288u:0u)|(stopMode>=11?1048576u:0u)|(stopMode>=13?2097152u:0u)|(fan?4194304u:0u)|(quota?8388608u:0u)|(response?16777216u:0u)|(margin?33554432u:0u)|(scout?67108864u:0u)};
        if(dipVotes&&!matrix)throw std::invalid_argument("Missing DIP matrix");
        if(dipVotes&&!dip)dip=std::make_unique<Dip>(g,matrix);
        g.device->resetCommandPool(*g.commands);
        g.cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::OpenME);
        auto stage=vk::PipelineBindPoint::eCompute;
        g.cb.bindPipeline(stage,*pipe);
        g.cb.bindDescriptorSets(stage,*g.layout,0,1,&g.ds,0,nullptr);
        g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        g.cb.dispatch(table.nx,table.ny,table.refs);
        if(tree){
            auto cs=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            g.cb.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
            pc.tree=local&&tree==3?(local>=3?12u:11u)+(mosaic?(split?9u:4u):0u):tree;
            g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
            g.cb.dispatch((w+127)/128,(h+127)/128,1);
            if(proposals){
                // Both readers depend on the original search barrier. The
                // disjoint output slices need no dependency on each other.
                pc.tree=vectors?(warp?warp:7u):probe?6:angular?5:4;
                if(pc.tree==10 && fit)pc.tree=fit>=3?19u:18u;
                g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
                g.cb.dispatch((w+63)/64,(h+63)/64,1);
                if(seedMode){
                    // stopEstimate wrote the residuals used by the tree reducer.
                    g.cb.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
                    pc.tree=seedMode>=5?26u:25u;
                    g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
                    g.cb.dispatch((roots+31)/32,1,1);
                }
                if(rankMode>=9&&rankMode<=12){
                    g.cb.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
                    pc.tree=23;
                    g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
                    g.cb.dispatch((w+63)/64,(h+63)/64,1);
                }
                if(rate){
                    g.cb.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
                    pc.tree=budget>=5?17u:budget>=3?14u:13u;
                    pc.txMode=budget;
                    g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
                    g.cb.dispatch(1,1,1);
                }
            }
        }
        const unsigned dipBase=outBytes(w,h)/4;
        if(rootMap){
            auto cs=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            g.cb.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
            if(rootMap>=31){
                pc.tree=29;pc.rankMode=dipBase; // preserve slots for PA sampling
            }else{pc.tree=28;pc.slots=dipBase;}
            pc.txMode=rootMap<=6?0:(rootMap-5)/2;
            g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
            g.cb.dispatch(rootMap>=31?roots:(roots+31)/32,1,1);
        }
        if(rays){
            // Disjoint tail beyond the largest possible reference table.
            pc.tree=27;pc.slots=dipBase;pc.txMode=2+(rays-1)/2;
            g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
            g.cb.dispatch((w+31)/32,(h+31)/32,1);
        }
        if(dipVotes)dip->record(g,offset,w,h,offset+(cacheSize+1)*size,dipBase);
        g.finish();
        if(rootMap)std::memcpy(proposals+15*tiles,static_cast<const uint32_t*>(g.output.ptr)+dipBase,roots*4);
        if(rays)std::memcpy(rayVotes,static_cast<const uint32_t*>(g.output.ptr)+dipBase,rayWords(w,h)*4);
        if(dipVotes)std::memcpy(dipVotes,static_cast<const uint32_t*>(g.output.ptr)+dipBase,Dip::words(w,h)*4);
        if(tree){
            auto map=static_cast<const uint32_t*>(g.output.ptr)+table.words.size();
            unsigned cells=((w+15)/16)*((h+15)/16);
            std::memcpy(decisions,map,cells*4);
            if(proposals){
                std::memcpy(proposals,map+cells,tiles*(vectors?(warp==10?9:8):1)*4);
                if(rate)proposals[cells-1]=map[cells+9*tiles];
                if(rate&&budget>=13){
                    auto* bins=proposals+9*tiles;
                    std::memcpy(bins,map+cells+9*tiles+1,7*sizeof(uint32_t));
                    bins[7]=0xd6000000u|table.refs;
                    bins[8]=0;
                }
                if(contestMode)std::memcpy(proposals+13*tiles,map+cells+13*tiles+1,tiles*4);
                if((margin&&fan)||scout)std::memcpy(proposals+14*tiles,map+cells+14*tiles+1,tiles*4);
                if(seedMode)std::memcpy(proposals+11*tiles,map+cells+11*tiles+1,roots*4);
                if(stopMode)std::memcpy(proposals+12*tiles,map+cells+12*tiles+1,tiles*4);
                if(earlyMode||finishMode||fan||quota||response||margin)std::memcpy(proposals+11*tiles,map+cells+11*tiles+1,tiles*4);
                if(txMode)std::memcpy(proposals+11*tiles,map+cells+11*tiles+1,tiles*8);
                if(rankMode)std::memcpy(proposals+10*tiles,map+cells+10*tiles+1,tiles*4);
                if(mosaic)std::memcpy(proposals+9*tiles,map+cells+9*tiles+1,tiles*4);
                // A recycled picture must not expose another profile's masks.
                if(vectors&&dualSpace&&warp!=10)proposals[8*tiles]=0;
                if(vectors)anchors+=uint64_t(table.nx)*table.ny*table.refs;
                if(probe)probeCosts+=uint64_t(table.nx)*table.ny*9*table.refs;
                else if(angular)dirCosts+=uint64_t(table.nx)*table.ny*8;
                else compoundCount+=uint64_t(table.nx)*table.ny*table.refs*(table.refs-1)/2;
            }
        }
        tableBytes+=table.words.size()*4;
        std::memcpy(table.words.data(),g.output.ptr,table.words.size()*4);
        if(check){
            audit(table,planes,int(w),int(h));
            if(tree)auditTree(table,decisions,w,h,tree,planes[0],coherence);
            if(probe)auditPrecision(table,planes,proposals,w,h,vectors);
            else if(angular)auditDirections(planes[0],proposals,w,h);
            else if(proposals)auditPairs(table,planes,proposals,w,h);
        }
    }
};
}
