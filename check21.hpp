// Scalar reference, only used by --auditar21. Independent spatial traversal.
namespace oracle21 {
template<int N,class Matrix>
uint32_t node(const Plane& orig,const Plane& ref,int x,int y,int qp,const Matrix& mat){
    constexpr int log=N==8?3:N==16?4:5;
    constexpr int q[]={26214,23302,20560,18396,16384,14564},iq[]={40,45,51,57,64,72};
    const unsigned lambda=1u<<std::clamp((qp-24)/3,0,13);
    const int shift=log+1-qp/6,bits=19-log+qp/6;
    int tmp[N][N],deq[N][N];
    for(int j=0;j<N;j++)for(int u=0;u<N;u++){
        int sum=1<<log;
        for(int i=0;i<N;i++)sum+=mat[u][i]*(orig.p[(j+y)*orig.pitch+i+x]-ref.p[(j+y)*ref.pitch+i+x]);
        tmp[j][u]=sum>>(log+1);
    }
    unsigned cost=3*lambda;
    for(int v=0;v<N;v++)for(int u=0;u<N;u++){
        int sum=1<<(log+5);
        for(int j=0;j<N;j++)sum+=mat[v][j]*tmp[j][u];
        const int raw=std::clamp(sum>>(log+6),-32768,32767);
        const int coeff=std::abs(raw);
        int level=int((int64_t(coeff)*q[qp%6]+(int64_t(171)<<(bits-9)))>>bits);
        int r=level*iq[qp%6];
        int err=coeff-(shift>0?(r+(1<<(shift-1)))>>shift:r<<-shift);
        if(rd27)deq[v][u]=std::clamp((raw<0?-1:1)*(coeff-err),-32768,32767);
        else cost+=unsigned(err*err)>>(2*(5-log));
        for(;level;level>>=1)cost+=lambda*2;
    }
    if(rd27){
        for(int j=0;j<N;++j)for(int u=0;u<N;++u){
            int val=64;
            for(int v=0;v<N;++v)val+=mat[v][j]*deq[v][u];
            tmp[j][u]=std::clamp(val>>7,-32768,32767);
        }
        for(int j=0;j<N;++j)for(int i=0;i<N;++i){
            int val=512;
            for(int u=0;u<N;++u)val+=mat[u][i]*tmp[j][u];
            const int sample=std::clamp(ref.p[(j+y)*ref.pitch+i+x]+(val>>10),0,1023);
            int d=orig.p[(j+y)*orig.pitch+i+x]-sample;
            cost+=unsigned(d*d);
        }
    }
    return cost;
}
bool tree(const Map& m,const Plane& org,int qp,int i){
    const auto& r=m.refs[0].c[0];
    int x=i%(org.w/32)*32,y=i/(org.w/32)*32;
    const unsigned lambda=1u<<std::clamp((qp-24)/3,0,13);
    uint32_t mask=0,root=lambda;
    for(int k=0;k<4;k++){
        int u=x+(k%2)*16,v=y+k/2*16;
        uint32_t split=lambda;
        for(int t=0;t<4;t++)split+=node<8>(org,r,u+t%2*8,v+t/2*8,qp,vvenc::g_trCoreDCT2P8[0]);
        uint32_t leaf=node<16>(org,r,u,v,qp,vvenc::g_trCoreDCT2P16[0]);
        if(split<leaf)mask|=1u<<k;
        root+=std::min(leaf,split);
    }
    uint32_t whole=node<32>(org,r,x,y,qp,vvenc::g_trCoreDCT2P32[0]);
    if(root<whole)mask|=16;
    auto* scores=m.scores.data()+(v22?3*(m.cols*m.rows+(m.cols/2)*(m.rows/2)):57*m.cols*m.rows)+2*i;
    return scores[0]==mask&&scores[1]==std::min(root,whole);
}
bool score(const Map& m,const Planes& org,int mode,int idx){
    for(int c=0;c<3;c++){
        auto& p=org.c[c];
        int n=c?8:16;
        uint32_t s=0;
        for(int y=idx/m.cols*n;y<idx/m.cols*n+n;y++)for(int x=idx%m.cols*n;x<idx%m.cols*n+n;x++){
            int d=p.p[y*p.pitch+x]-oracle20::pred(m,mode,c,x,y);s+=d*d;
        }
        if(s!=m.scores[3*(mode*m.cols*m.rows+idx)+c])return false;
    }
    return true;
}
}
