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
// 0 leaf, 1 QT, 2 vertical BT, 3 horizontal BT, 4 vertical TT, 5 horizontal TT.
int part7(int m,int x,int y){
    int a=(m==2||m==4)?x:y;
    return m==0?0:m==1?((x>>2)+2*(y>>2)):m<=3?a>>2:a<2?0:a<6?1:2;
}
void splitSearch7(uint id,int lambda){
    int m=int(id),cost=0;
    if(m<6){
        int sum[4]=int[4](0,0,0,0);
        for(int j=0;j<64;j++)sum[part7(m,j&7,j>>3)]+=residual7[j];
        for(int j=0;j<64;j++){
            int k=part7(m,j&7,j>>3);
            int n=m==0?64:m==1?16:m<4||k==1?32:16;
            cost+=abs(residual7[j]-sum[k]/n);
        }
        cost+=lambda*(m==0?1:m==1?13:m<4?5:9);
    }
    uint win=best7(id,m<6?cost:1000000);
    if(id==0u)split7=int(win&63u);
    barrier();
}
shared int mode7;
void choose7(uint id,int lambda){
    int mvBits=2+2*(findMSB(2*abs(anchor7.x)+1)+findMSB(2*abs(anchor7.y)+1));
    int score=id==0u?still+lambda:id==1u?grid7+lambda*mvBits:
        id==2u?frac7+lambda*(mvBits+4):id==3u?intra7+4*lambda:1000000;
    uint win=best7(id,score);
    if(id==0u)mode7=int(win&63u);
    barrier();
}
// Separable 4x4 Walsh-Hadamard transform, quantized before leaving shared memory.
shared int horizontal7[64],nonzero7[64];
int sign7(int i,int j){return (bitCount(i&j)&1)==0?1:-1;}
void transform7(uint id,int q){
    int i=int(id),u=i&3,v=(i>>3)&3,a=0,b=0;
    for(int j=0;j<4;j++)a+=residual7[i-u+j]*sign7(j,u);
    horizontal7[i]=a;
    barrier();
    for(int j=0;j<4;j++)b+=horizontal7[i-8*v+8*j]*sign7(j,v);
    nonzero7[i]=(abs(b)+q/2)/q;
    barrier();
    if(id==0u){
        tx7=0;
        for(int j=0;j<64;j++)tx7+=int(nonzero7[j]!=0);
    }
    barrier();
}
// Estimate edge-offset and filter benefit on predicted luma. Chroma entries
// are signed differences of co-located original and reference samples.
shared int filter7;
void filterStats7(uint id,uint tileIndex){
    if(id==0u){
        int count[5]=int[5](0,0,0,0,0),sum[5]=int[5](0,0,0,0,0);
        int energy=0,cov=0,cb=0,cr=0;
        for(int i=0;i<64;i++){
            int a=max(i-1,i&~7),b=min(i+1,i|7);
            int x=samples[i]-residual7[i];
            int l=samples[a]-residual7[a],r=samples[b]-residual7[b];
            int edge=2+sign(x-l)+sign(x-r);
            sum[edge]+=residual7[i];count[edge]++;
            int g=clamp(l+r-2*x,-64,64);
            energy+=g*g;cov+=g*residual7[i];
            if((i&9)==0){
                int c=int(src[33100000u+16u*tileIndex+uint((i>>4)*4+((i&7)>>1))]);
                cb+=g*bitfieldExtract(c,0,16);cr+=g*bitfieldExtract(c,16,16);
            }
        }
        int gain=0;
        for(int i=0;i<5;i++)gain+=abs(sum[i]/max(1,count[i]))*count[i];
        filter7=int(gain>640)|(int(abs(cov)>energy/2+4096)<<1)|(int(abs(cb)+abs(cr)>8192)<<2);
    }
    barrier();
}
void plan7(uint id,uint org,uint ref,ivec2 base,uint idx){
    // Uniform per workgroup. Avoid the full cascade on reliable flat tiles.
    if(still<=704&&textureSum<=16*112&&(scores[0]>>7)<=512u){
        if(id==0u)outMV[50000u+idx]=ivec4(0,0,sad7(ref,base,ivec2(0)),1|(1<<24));
        return;
    }
    int qp=int((p.slots>>25u)&31u)*2;
    int lambda=1<<clamp((qp-12)/6,0,7);
    gridSearch7(id,ref,base);
    rings7(id,ref,base);
    refine7(id,ref,base);
    bilateral7(id,ref,(p.slots>>8)&15u,base,(p.slots&0x40000000u)!=0u);
    intraSearch7(id,org,base);
    int i=int(id);
    residual7[i]=samples[i]-readPel(ref,base+2+4*ivec2(i&7,i>>3)+anchor7);
    barrier();
    splitSearch7(id,lambda);
    choose7(id,lambda);
    transform7(id,max(4,lambda*8));
    filterStats7(id,idx);
    if(id==0u){
        bool unstable=filter7!=0||dm7<1000000&&dm7>1536;
        bool protect=unstable||grid7>1280||(mode7==3&&intra7+128<frac7)||tx7>48;
        bool prune=!protect&&split7==0&&tx7<=20&&grid7<=768;
        int action=protect?0:prune?1:split7>=2?split7:6;
        int flags=action|(mode7<<4)|(filter7<<8)|(tx7<<12)|(split7<<20);
        outMV[50000u+idx]=ivec4(anchor7,grid7,flags);
    }
}
