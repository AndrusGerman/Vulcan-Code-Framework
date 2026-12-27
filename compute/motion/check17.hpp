// Independent scalar reference for the selected GPU candidate, using
// Walsh signs instead of the shader's butterfly. Included inside multi13.
bool check17(const Job& j,int r,unsigned id,Result out,Result costs){
    const int w=j.org->w,x=int(id%(w/16))*16,y=int(id/(w/16))*16;
    int dx=int(out.xy&63)-32,dy=int((out.xy>>6)&63)-32;
    if(x+dx<0||x+dx+16>w||y+dy<0||y+dy+16>j.org->h)return false;
    unsigned satd=0,skip=0,quant=0,rate=0,sad=0;
    const int step=int(quant17);
    auto sign=[](int k,int p){int a=k&p;return a==1||a==2?-1:1;};
    for(int ty=0;ty<16;ty+=4)for(int tx=0;tx<16;tx+=4){
        int diff[4][4];
        for(int v=0;v<4;v++)for(int u=0;u<4;u++){
            int i=(y+ty+v)*w+x+tx+u;
            int d=j.org->data[i]-j.refs[r]->data[i+dy*w+dx];
            diff[v][u]=d;
            skip+=d*d;
            if(!(v&1))sad+=std::abs(d);
        }
        unsigned s=0,q=0;
        for(int l=0;l<4;l++)for(int k=0;k<4;k++){
            int c=0;
            for(int v=0;v<4;v++)for(int u=0;u<4;u++)c+=diff[v][u]*sign(l,v)*sign(k,u);
            s+=std::abs(c);
            int level=(std::abs(c)+step/2)/step,err=std::abs(c)-level*step;
            q+=err*err;
            ++rate;
            for(int a=2*level;a>1;a>>=1)rate+=2;
        }
        satd+=(s+1)/2;quant+=(q+8)/16;
    }
    unsigned lambda=std::max(1,step*step/32);
    unsigned rd=std::min(skip,quant+lambda*rate)+lambda*(3+2*(std::abs(dx)+std::abs(dy)));
    return satd==costs.xy&&rd==costs.score&&sad==out.score;
}
