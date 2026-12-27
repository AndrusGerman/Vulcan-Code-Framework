// 4 motion predictions x 16 transform tiles, one invocation per tile.
// D is SSE in the pixel domain (Parseval). R is a signed-level model,
// not VVC CABAC. Also score the complete no-residual option for each MV.
shared uvec4 tiles17[64];
shared uint satd17,even17;
// The second dispatch sees both completed references. A packed word holds
// signed-biased x,y (6 bits each) and a three-bit work class.
uint hint17(uint i){
    if(i>=a[1])return 0u;
    uint first=maps[i].x,level=first>>16;
    if(a[32]>a[1]&&level>=3u&&(maps[a[1]+i].x>>16)==0u){
        level=1u;
        atomicAdd(a[35],1u);
    }
    #ifdef RD18
    uint mode=winner18(i);
    atomicAdd(a[40+mode],1u);
    // Strong evidence of coded detail vetoes aggressive shortcuts. Favor
    // the fast search only on low-error, consistent zero-residual blocks.
    uint before=level;
    if(mode!=0u && level>=3u)level=2u;
    if(mode==0u && level==2u && maps[i].y<=2304u &&
       (a[32]==a[1] || (maps[a[1]+i].x>>16)>=2u))level=3u;
#ifdef RD26
    // Reserve 5 and 6 for reconstructed zero-residual winners, with
    // independent confidence gates on the integer reference field.
    // Restore full search for strong residuals, fast fractional motion or an
    // unstable temporal match. The same flag also vetoes merge-only pruning.
    if(a[52]>=5u && (maps[i].y>3072u || (mode!=0u && maps[i].y>768u) ||
       ((first&0xf000u)!=0u && maps[i].y>1536u))){
        level=0u;atomicAdd(a[57],1u);
    }
    if(mode==0u&&level>=3u){
        uint err=maps[a[36]+2u*i].x;
        if(err<=16384u){level=err<=4096u?(a[52]>=4u&&(first&0xf000u)==0u?7u:6u):5u;atomicAdd(a[51],1u);}
    }
#endif
    if(before!=level){atomicAdd(a[44],1u);level|=8u;}
#endif
    return (first&4095u)|(level<<12);
}
void pack17(){
    uint i=4u*gl_GlobalInvocationID.x;
    if(i>=a[1]||gl_WorkGroupID.z!=0u)return;
    maps[a[34]+i/4u]=uvec2(hint17(i)|(hint17(i+1u)<<16),
                           hint17(i+2u)|(hint17(i+3u)<<16));
}
ivec4 had17(ivec4 x){
    ivec2 sum=x.xy+x.zw,diff=x.xy-x.zw;
    return ivec4(sum.x+sum.y,sum.x-sum.y,diff.x+diff.y,diff.x-diff.y);
}
ivec2 move17(uint k,ivec2 center){
    ivec2 axis=abs(center.x)>=abs(center.y)?ivec2(1,0):ivec2(0,1);
    return k==0u?center:k==1u?ivec2(0):k==2u?center+axis:center-axis;
}
void refine17(uint lane,ivec2 org,uint b,uint index){
    uint c=lane/16u, tile=lane%16u,stepQ=a[31];
    ivec2 center=vector;
    ivec2 mv=move17(c,center);
    ivec2 q=org+mv;
    bool valid=all(greaterThanEqual(q,ivec2(0)))&&all(lessThanEqual(q+16,ivec2(p.w,p.h)));
    uvec4 z=uvec4(0);
    uint evenRows=0u;
    if(valid){
        ivec4 rows[4];
        ivec2 offset=4*ivec2(tile%4u,tile/4u);
        for(int y=0;y<4;y++){
            ivec4 v;
            for(int x=0;x<4;x++){
                ivec2 d=offset+ivec2(x,y);
                v[x]=int(pel(64u,pos(org+d)))-int(pel(b,pos(q+d)));
            }
            if((y&1)==0){
                ivec4 av=abs(v);
                evenRows+=uint(av.x+av.y+av.z+av.w);
            }
            rows[y]=had17(v);
        }
        for(int x=0;x<4;x++){
            uvec4 t=uvec4(abs(had17(ivec4(rows[0][x],rows[1][x],rows[2][x],rows[3][x]))));
            for(int y=0;y<4;y++){
                uint a0=t[y],l=(a0+stepQ/2u)/stepQ;
                int e=int(a0)-int(l*stepQ);
                z+=uvec4(a0,a0*a0,uint(e*e),l==0u?1u:2u*uint(findMSB(2u*l))+1u);
            }
        }
        z.xyz=(z.xyz+uvec3(1,8,8))>>uvec3(1,4,4);
    }
    costs[lane]=evenRows;
    tiles17[lane]=z;
    barrier();
    for(uint stride=8u;stride!=0u;stride>>=1u){
        if(tile<stride){
            tiles17[lane]+=tiles17[lane+stride];
            costs[lane]+=costs[lane+stride];
        }
        barrier();
    }
    if(lane==0u){
        uint rejected=0u;
        uint lambda=max(1u,stepQ*stepQ/32u),bestCost=0xffffffffu;
        for(uint k=0u;k<4u;k++){
            ivec2 d=move17(k,center),v=org+d;
            if(any(lessThan(v,ivec2(0)))||any(greaterThan(v+16,ivec2(p.w,p.h)))){++rejected;continue;}
            uvec4 h=tiles17[k*16u];
            uint cost=min(h.y,h.z+lambda*h.w)+lambda*uint(3+2*(abs(d.x)+abs(d.y)));
            if(cost<bestCost){vector=d;bestCost=cost;satd17=h.x;even17=costs[k*16u];}
        }
        if(rejected!=0u)atomicAdd(a[33],rejected);
        if(a[36]!=a[32])maps[a[32]+index]=uvec2(satd17,bestCost);
    }
    barrier();
}
