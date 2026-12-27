// One 16x16 luma block, including the four-pixel half-sample filter halo.
// Shared by all predictors and transform modes. Edges replicate the border.
shared int window26[24*24];
const int half26[8]=int[](-1,4,-11,40,40,-11,4,-1);
void load26(uint lane,uint b,ivec2 center){
    for(uint i=lane;i<576u;i+=64u){
        ivec2 q=center+ivec2(i%24u,i/24u)-4;
        window26[i]=int(pel(b,pos(clamp(q,ivec2(0),ivec2(p.w,p.h)-1))));
    }
    barrier();
}
int predict26(int idx,uint dir){
    if(dir==0u)return window26[idx];
    int stepPx=dir<=2u?1:24;
    int first=idx-((dir&1u)==1u?4:3)*stepPx;
    int sum=32;
    for(int i=0;i<8;i++)sum+=half26[i]*window26[first+i*stepPx];
    return clamp(sum>>6,0,1023);
}
