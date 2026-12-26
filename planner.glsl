// Planning proxies on the 8x8 sampled luma lattice of each 32x32 tile.
// All lanes participate in every reduction. Smaller lane id breaks ties.
shared uint costs7[64];
shared ivec2 anchor7;
shared int grid7,frac7,dm7,intra7,split7,tx7;
shared int residual7[64];
uint best7(uint id,int cost){
    costs7[id]=(uint(min(cost,0x1ffffff))<<6)|id;
    barrier();
    for(uint span=32u;span!=0u;span>>=1u){
        if(id<span)costs7[id]=min(costs7[id],costs7[id+span]);
        barrier();
    }
    uint result=costs7[0];
    barrier();
    return result;
}
int sad7(uint ref,ivec2 base,ivec2 mv){
    int d=0;
    for(int j=0;j<64;j+=2){
        int i=j+((j>>3)&1);
        d+=abs(samples[i]-readPel(ref,base+2+4*ivec2(i&7,i>>3)+mv));
    }
    return d*2;
}
void gridSearch7(uint id,uint ref,ivec2 base){
    int i=int(id);
    ivec2 off=ivec2(i%7-3,i/7-3)*3;
    int score=id<49u?sad7(ref,base,center+off):1000000;
    uint win=best7(id,score);
    if(id==0u){
        int k=int(win&63u);
        grid7=int(win>>6);anchor7=center+ivec2(k%7-3,k/7-3)*3;
    }
    barrier();
}
// Fractional costs are bilinear estimates, never reconstructed VVC samples.
int bilinear7(uint slot,ivec2 q){
    ivec2 a=q>>2,b=q&3;
    int top=(4-b.x)*readPel(slot,a)+b.x*readPel(slot,a+ivec2(1,0));
    int bot=(4-b.x)*readPel(slot,a+ivec2(0,1))+b.x*readPel(slot,a+1);
    return ((4-b.y)*top+b.y*bot+8)>>4;
}
shared ivec2 quarter7;
void refine7(uint id,uint ref,ivec2 base){
    if(id==0u)quarter7=4*anchor7;
    barrier();
    for(int stepSize=2;stepSize>0;stepSize>>=1){
        int i=int(id),cost=0;
        ivec2 q=quarter7+ivec2(i%3-1,i/3-1)*stepSize;
        if(i<9)for(int j=0;j<64;j+=2){
            int k=j+((j>>3)&1);
            cost+=abs(samples[k]-bilinear7(ref,4*(base+2+4*ivec2(k&7,k>>3))+q));
        }
        uint win=best7(id,i<9?2*cost:1000000);
        if(id==0u){
            int k=int(win&63u);
            quarter7+=ivec2(k%3-1,k/3-1)*stepSize;
            frac7=int(win>>6);
        }
        barrier();
    }
}
void bilateral7(uint id,uint ref,uint other,ivec2 base,bool paired){
    int i=int(id),cost=0;
    if(paired&&i<25){
        ivec2 mv=anchor7+ivec2(i%5-2,i/5-2);
        for(int j=0;j<16;j++){
            ivec2 pt=base+2+8*ivec2(j&3,j>>2);
            cost+=abs(readPel(ref,pt+mv)-readPel(other,pt-mv));
        }
    }
    uint win=best7(id,paired&&i<25?cost*4:1000000);
    if(id==0u)dm7=int(win>>6);
    barrier();
}
void intraSearch7(uint id,uint org,ivec2 base){
    int i=int(id),cost=0;
    if(i<8){
        int dc=0;
        for(int t=0;t<8;t++)dc+=readPel(org,base+ivec2(-1,t*4+2))+readPel(org,base+ivec2(t*4+2,-1));
        for(int j=0;j<64;j++){
            int x=(j&7)*4+2,y=(j>>3)*4+2;
            int l=readPel(org,base+ivec2(-1,y+(i==4?x:i==5?-x:0)));
            int t=readPel(org,base+ivec2(x+(i==6?y:i==7?-y:0),-1));
            int v=i==0?(dc+8)/16:i==1?(l+t+1)/2:(i==2||i==4||i==5)?l:t;
            cost+=abs(samples[j]-v);
        }
    }
    uint win=best7(id,i<8?cost:1000000);
    if(id==0u)intra7=int(win>>6);
    barrier();
}
void rings7(uint id,uint ref,ivec2 base){
    // Four axial points at r=1 and two eight-point stars at r=2 and 4.
    int i=int(id)-1;
    const ivec2 ring[8]=ivec2[8](ivec2(1,0),ivec2(0,1),ivec2(-1,0),ivec2(0,-1),ivec2(1,1),ivec2(-1,1),ivec2(-1,-1),ivec2(1,-1));
    int score=grid7;
    if(i>=0&&i<20)score=sad7(ref,base,anchor7+ring[i<4?i:(i-4)%8]*(i<4?1:i<12?2:4));
    uint win=best7(id,score);
    if(id==0u){
        int k=int(win&63u)-1;
        if(k>=0)anchor7+=ring[k<4?k:(k-4)%8]*(k<4?1:k<12?2:4);
        grid7=int(win>>6);
    }
    barrier();
}
// Fractional costs are bilinear estimates, never reconstructed VVC samples.
int bilinear7(uint slot,ivec2 q){
    ivec2 a=q>>2,b=q&3;
    int top=(4-b.x)*readPel(slot,a)+b.x*readPel(slot,a+ivec2(1,0));
    int bot=(4-b.x)*readPel(slot,a+ivec2(0,1))+b.x*readPel(slot,a+1);
    return ((4-b.y)*top+b.y*bot+8)>>4;
}
shared ivec2 quarter7;
void refine7(uint id,uint ref,ivec2 base){
    if(id==0u)quarter7=4*anchor7;
    barrier();
    for(int stepSize=2;stepSize>0;stepSize>>=1){
        int i=int(id),cost=0;
        ivec2 q=quarter7+ivec2(i%3-1,i/3-1)*stepSize;
        if(i<9)for(int j=0;j<64;j+=2){
            int k=j+((j>>3)&1);
            cost+=abs(samples[k]-bilinear7(ref,4*(base+2+4*ivec2(k&7,k>>3))+q));
        }
        uint win=best7(id,i<9?2*cost:1000000);
        if(id==0u){
            int k=int(win&63u);
            quarter7+=ivec2(k%3-1,k/3-1)*stepSize;
            frac7=int(win>>6);
        }
        barrier();
    }
}
void bilateral7(uint id,uint ref,uint other,ivec2 base,bool paired){
    int i=int(id),cost=0;
    if(paired&&i<25){
        ivec2 mv=anchor7+ivec2(i%5-2,i/5-2);
        for(int j=0;j<16;j++){
            ivec2 pt=base+2+8*ivec2(j&3,j>>2);
            cost+=abs(readPel(ref,pt+mv)-readPel(other,pt-mv));
        }
    }
    uint win=best7(id,paired&&i<25?cost*4:1000000);
    if(id==0u)dm7=int(win>>6);
    barrier();
}
void intraSearch7(uint id,uint org,ivec2 base){
    int i=int(id),cost=0;
    if(i<8){
        int dc=0;
        for(int t=0;t<8;t++)dc+=readPel(org,base+ivec2(-1,t*4+2))+readPel(org,base+ivec2(t*4+2,-1));
        for(int j=0;j<64;j++){
            int x=(j&7)*4+2,y=(j>>3)*4+2;
            int l=readPel(org,base+ivec2(-1,y+(i==4?x:i==5?-x:0)));
            int t=readPel(org,base+ivec2(x+(i==6?y:i==7?-y:0),-1));
            int v=i==0?(dc+8)/16:i==1?(l+t+1)/2:(i==2||i==4||i==5)?l:t;
            cost+=abs(samples[j]-v);
        }
    }
    uint win=best7(id,i<8?cost:1000000);
    if(id==0u)intra7=int(win>>6);
    barrier();
}
