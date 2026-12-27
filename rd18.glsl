// 64 invocations = 4 independent modes x 16 tiles on the chosen predictor.
// Reconstructed samples are clipped before SSE. R estimates significance
// and signed levels, while the actual CABAC state remains in VVenC.
shared ivec4 residual18[64];
shared ivec4 pred18[64];
shared uint scores18[64];
const ivec4 basis18[12]=ivec4[](
    ivec4(64),ivec4(83,36,-36,-83),ivec4(64,-64,-64,64),ivec4(36,-83,83,-36),
    ivec4(29,55,74,84),ivec4(74,74,0,-74),ivec4(84,-29,-74,55),ivec4(55,-84,74,-29),
    ivec4(84,74,55,29),ivec4(74,0,-74,-74),ivec4(55,-74,-29,84),ivec4(29,-74,84,-55));
int dot18(ivec4 x,ivec4 y){
    ivec4 t=x*y;return (t.x+t.y)+(t.z+t.w);
}
ivec4 forward18(ivec4 x,int m,int sh){
    ivec4 v;
    for(int i=0;i<4;i++)v[i]=dot18(x,basis18[m+i]);
    return (v+(1<<(sh-1)))>>sh;
}
ivec4 inverse18(ivec4 x,int m,int sh){
    ivec4 v=ivec4(1<<(sh-1));
    for(int i=0;i<4;i++)v+=x[i]*basis18[m+i];
    return clamp(v>>sh,ivec4(-32768),ivec4(32767));
}
#ifdef RD26
#include "rd26.glsl"
#endif
void score18(uint id){
    if(id>=a[1])return;
    uint lane=gl_LocalInvocationID.x,tile=lane%16u,mode=lane/16u;
    uint cols=p.w/16u,xy=maps[id].x;
    ivec2 origin=ivec2(id%cols,id/cols)*16;
    ivec2 mv=ivec2(xy&63u,(xy>>6u)&63u)-32;
    uint b=base(a[4]);
    // Fetch each sample once and broadcast the tile to all four modes.
    ivec2 o=origin+ivec2(lane/4u%4u,lane/16u)*4+ivec2(0,lane%4u);
    ivec4 org,pred;
#ifdef RD26
    // Integer plus four half-sample alternatives for ambiguous motion.
    // Compare full reconstructed costs with a two-bit fractional penalty.
    uint variants=maps[id].y>=128u&&maps[id].y<=8192u?(a[52]>=5u?9u:5u):1u;
    load26(lane,b,origin+mv);
    uint bestCost=0xffffffffu,bestDir=0u;
    uvec4 bestSet=uvec4(0);
    for(int x=0;x<4;x++)org[x]=int(pel(64u,pos(o)+x));
    for(uint dir=0u;dir<variants;dir++){
        int addr=(o.y-origin.y+4)*24+(o.x-origin.x+4);
        for(int x=0;x<4;x++)pred[x]=predict26(addr+x,dir);
#else
    for(int x=0;x<4;x++){
        org[x]=int(pel(64u,pos(o)+x));
        pred[x]=int(pel(b,pos(o+mv)+x));
    }
#endif
    residual18[lane]=org-pred;pred18[lane]=pred;
    barrier();
    ivec4 rows[4];
    uint rate=0u,dist=0u;
    int m=4*(int(mode)-1);
    if(mode>0u){
        for(int y=0;y<4;y++)rows[y]=forward18(residual18[4u*tile+y],m,3);
        int per=int(a[37]),bits=17+per;
        bool coded=false;
        for(int x=0;x<4;x++){
            ivec4 c=forward18(ivec4(rows[0][x],rows[1][x],rows[2][x],rows[3][x]),m,8);
            ivec4 levels=(abs(c)*int(a[38])+(171<<(bits-9)))>>bits;
            for(int k=0;k<4;k++)if(levels[k]!=0){
                coded=true;
                rate+=2u+2u*uint(findMSB(levels[k]));
            }
            ivec4 v=sign(c)*levels*int(a[39]);
            if(per<3)v=(v+(1<<(2-per)))>>(3-per);
            else v*=1<<(per-3);
            v=inverse18(clamp(v,ivec4(-32768),ivec4(32767)),m,7);
            for(int k=0;k<4;k++)rows[k][x]=v[k];
        }
        rate+=coded?5u:1u;
    }
    for(int y=0;y<4;y++){
        uint j=tile*4u+y;
        ivec4 d=residual18[j];
        if(mode>0u){
            ivec4 r=pred18[j];
            d+=r-clamp(r+inverse18(rows[y],m,10),ivec4(0),ivec4(1023));
        }
        dist+=uint(dot18(d,d));
    }
    uint lambda=max(1u,a[31]*a[31]/512u);
    scores18[lane]=dist+lambda*rate;
    barrier();
    for(uint s=8u;s>0u;s>>=1u){
        if(tile<s)scores18[lane]+=scores18[lane+s];
        barrier();
    }
#ifdef RD26
    if(lane==0u){
        uvec4 totals=uvec4(scores18[0],scores18[16],scores18[32],scores18[48])+lambda*uvec4(1,3,3,3);
        uint rd=min(min(totals.x,totals.y),min(totals.z,totals.w))+(dir==0u?0u:2u*lambda);
        if(rd<bestCost){bestCost=rd;bestSet=totals;bestDir=dir;}
    }
    barrier();
    }
    if(lane==0u){
        uint k=a[36]+2u*id;
        maps[k]=bestSet.xy;
        maps[k+1u]=bestSet.zw;
        maps[id].x=xy|(bestDir<<12u);
        if(variants>1u)atomicAdd(a[45],1u);
        atomicAdd(a[(bestDir<5u?46u:48u)+bestDir],1u);
    }
#else
    if(lane==0u){
        uint k=a[36]+2u*id;
        maps[k]=uvec2(scores18[0]+lambda,scores18[16]+3u*lambda);
        maps[k+1]=uvec2(scores18[32],scores18[48])+3u*lambda;
    }
#endif
}
uint winner18(uint i){
    uint offset=a[36]+i*2u;
    uvec4 x=uvec4(maps[offset],maps[offset+1]);
    uint best=0u;
    for(uint k=1u;k<4u;k++)if(x[k]<x[best])best=k;
    return best;
}
