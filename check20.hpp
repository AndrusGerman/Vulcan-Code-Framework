// Reference implementation for RD20. CPU verification is opt-in.
namespace oracle20 {
inline int pred(const Map& m,int mode,int c,int x,int y){
    const auto& a=m.refs[(mode==1||(mode>=3&&((mode-3)&4)))?1:0].c[c];
    if(mode<2)return a.p[y*a.pitch+x];
    if(mode==2){
        const auto& b=m.refs[1].c[c];
        return (a.p[y*a.pitch+x]+b.p[y*b.pitch+x]+1)/2;
    }
    static constexpr int luma[8]={-1,4,-11,40,40,-11,4,-1};
    static constexpr int chroma[2][4]={{-4,54,16,-2},{-2,16,54,-4}};
    static constexpr int qY[8]={-1,4,-10,58,17,-5,1,0};
    static constexpr int qC[4]={-2,58,10,-2};
    const int axis=(mode-3)%4,negative=axis%2;
    const int n=c?4:8;
    int value=32;
    for(int k=0;k<n;k++){
        int d=k-n/2+1-negative;
        int u=std::clamp(x+(axis<2?d:0),0,a.w-1);
        int v=std::clamp(y+(axis>=2?d:0),0,a.h-1);
        int index=negative?n-k-1:k;
        value+=(mode>=11?(c?qC[index]:qY[index]):(c?chroma[negative][k]:luma[k]))*a.p[v*a.pitch+u];
    }
    return std::clamp(value>>6,0,1023);
}
using Tile=std::array<int,16>;
Tile pass(const Tile& in,bool vertical,bool inverse,int shift){
    const int t[4][4]={{64,64,64,64},{83,36,-36,-83},{64,-64,-64,64},{36,-83,83,-36}};
    Tile out;
    for(int i=0;i<16;i++){
        int v=1<<(shift-1),k=vertical?i/4:i%4;
        for(int j=0;j<4;j++)v+=in[vertical?4*j+i%4:(i/4)*4+j]*(inverse?t[j][k]:t[k][j]);
        out[i]=inverse?std::clamp(v>>shift,-32768,32767):v>>shift;
    }
    return out;
}
bool check(const Map& m,const Planes& src,int qp,int mode,int idx){
    static constexpr int scale[]={26214,23302,20560,18396,16384,14564};
    static constexpr int inv[]={40,45,51,57,64,72};
    const int per=qp/6,bits=17+per;
    const auto* gpuCost=m.scores.data()+4*(mode*m.cols*m.rows+idx);
    uint32_t coded=0,rate=0;
    for(int c=0;c<3;c++){
        const auto& plane=src.c[c];
        uint32_t sse=0;
        for(int t=0;t<(c?1:4);t++){
            Tile org{},prediction{},co{};
            for(int i=0;i<16;i++){
                int x=(idx%m.cols)*(c?4:8)+4*(t%2)+i%4,y=(idx/m.cols)*(c?4:8)+4*(t/2)+i/4;
                org[i]=plane.p[y*plane.pitch+x];prediction[i]=pred(m,mode,c,x,y);
                co[i]=org[i]-prediction[i];sse+=co[i]*co[i];
            }
            co=pass(pass(co,false,false,3),true,false,8);
            bool nz=false;
            for(int& v:co){
                int level=int((int64_t(std::abs(v))*scale[qp%6]+(int64_t(171)<<(bits-9)))>>bits);
                if(level){nz=true;for(int l=level;l;l>>=1)rate+=2;}
                int a=(v<0?-level:level)*inv[qp%6];
                v=std::clamp(per<3?(a+(1<<(2-per)))>>(3-per):a*(1<<(per-3)),-32768,32767);
            }
            rate+=nz?5:1;
            co=pass(pass(co,true,true,7),false,true,10);
            for(int i=0;i<16;i++){
                int d=org[i]-std::clamp(prediction[i]+co[i],0,1023);coded+=d*d;
            }
        }
        if(sse!=gpuCost[c])return false;
    }
    return coded+(rate<<std::clamp((qp-24)/3,0,13))==gpuCost[3];
}
}
