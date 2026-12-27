// One 32x32 region per group. Four 16x16 winners and an independent
// 32x32 winner; require no agreement between the four children.
// Pack the mode into bits left unused by 30-bit Y and 28-bit Cb SSE.
shared uvec3 parts[4*19*8];
shared uvec3 scores[76];
#ifdef RD27
shared uint chosen27;
#endif
void main(){
    uint t=gl_LocalInvocationIndex,k=t/8,lane=t%8;
    uint gx=gl_WorkGroupID.x,gy=gl_WorkGroupID.y+tableOffset;
    uint stride=w*h*3/2,l=(config&255u)*stride,r=((config>>8)&255u)*stride;
    uint cols=w/16,rows=h/16;
    for(uint b=0;b<4;b++){
        uint col=2*gx+b%2,row=2*gy+b/2;
        uvec3 result=uvec3(0);
        if(col<cols&&row<rows){
            for(int c=0;c<3;c++){
                uint side=c==0?16:8,ww=c==0?w:w/2;
                for(uint j=lane;j<side*side;j+=8){
                    uint x=col*side+j%side,y=row*side+j/side;
                    uint idx=y*ww+x+(c==0?0:w*h+uint(c-1)*w*h/4);
                    int d=at(idx)-predict(l,r,idx,int(x),int(y),int(ww),int(c==0?h:h/2),c,int(k));
                    result[c]+=uint(d*d);
                }
            }
        }
        parts[152*b+t]=result;
    }
    barrier();
    if(t<76){
        uvec3 sum=uvec3(0);
        for(uint i=0;i<8;i++)sum+=parts[8*t+i];
        scores[t]=sum;
    }
    barrier();
    if(t<5){
        uint col=2*gx+t%2,row=2*gy+t/2;
#ifdef RD27
        bool valid=t==4?(gx<cols/2&&gy<rows/2):(col<cols&&row<rows);
        if(valid){
#else
        if(t<4 && (col>=cols||row>=rows))return;
        if(t==4 && (gx>=cols/2||gy>=rows/2))return;
 #endif
        uint best=0xffffffffu,mode=0;
        uvec3 win=uvec3(0);
        for(uint m=0;m<19;m++){
            uvec3 e;
            if(t<4)e=scores[t*19+m];
            else e=scores[m]+scores[19+m]+scores[38+m]+scores[57+m];
            uint cost=e.x+e.y+e.z;
            if(cost<best){best=cost;mode=m;win=e;}
        }
        uint i=3*(t==4?cols*rows+gy*(cols/2)+gx:row*cols+col);
        outv[i]=win.x|((mode>>4)<<30);
        outv[i+1]=win.y|(mode<<28);
        outv[i+2]=win.z;
#ifdef RD27
        if(t==((gx+gy)&3u))chosen27=mode;
        }
#endif
    }
#ifdef RD27
    // Cache a rotating quadrant per complete parent. No payload for partial
    // parents. The other winners retain exact YUV costs without extra pixels.
    barrier();
    if(gx>=cols/2||gy>=rows/2)return;
    uint b=(gx+gy)&3u, start=3*cols*rows+5*(cols/2)*(rows/2)+192*(gy*(cols/2)+gx);
    for(uint j=t;j<192u;j+=152u){
        int c=j<128u?0:(j<160u?1:2);
        uint side=c==0?16:8,ww=c==0?w:w/2,off=c==0?j*2:(j%32)*2;
        uint x=(2*gx+b%2)*side+off%side,y=(2*gy+b/2)*side+off/side;
        uint idx=y*ww+x+(c==0?0:w*h+uint(c-1)*w*h/4);
        uint pixels=0;
        for(int z=0;z<2;++z)
            pixels|=uint(predict(l,r,idx+z,int(x)+z,int(y),int(ww),int(c==0?h:h/2),c,int(chosen27)))<<(16*z);
        outv[start+j]=pixels;
    }
#endif
}
