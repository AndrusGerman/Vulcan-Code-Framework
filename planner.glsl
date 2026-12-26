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
