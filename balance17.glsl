// 4 motion predictions x 16 transform tiles, one invocation per tile.
// D is SSE in the pixel domain (Parseval). R is a signed-level model,
// not VVC CABAC. Also score the complete no-residual option for each MV.
shared uvec4 tiles17[64];
shared uint satd17;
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
    if(valid){
        ivec4 rows[4];
        ivec2 offset=4*ivec2(tile%4u,tile/4u);
        for(int y=0;y<4;y++){
            ivec4 v;
            for(int x=0;x<4;x++){
                ivec2 d=offset+ivec2(x,y);
                v[x]=int(pel(64u,pos(org+d)))-int(pel(b,pos(q+d)));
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
    tiles17[lane]=z;
    barrier();
    for(uint stride=8u;stride!=0u;stride>>=1u){
        if(tile<stride)tiles17[lane]+=tiles17[lane+stride];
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
            if(cost<bestCost){vector=d;bestCost=cost;satd17=h.x;}
        }
        if(rejected!=0u)atomicAdd(a[33],rejected);
        maps[a[32]+index]=uvec2(satd17,bestCost);
    }
    barrier();
}
