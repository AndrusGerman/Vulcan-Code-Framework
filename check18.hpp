// Scalar reference for the 10-bit 4x4 luma pre-analysis. Included inside
// multi13 where the immutable source and the matching reference are alive.
namespace oracle18 {
constexpr int mat[3][4][4]={
 {{64,64,64,64},{83,36,-36,-83},{64,-64,-64,64},{36,-83,83,-36}},
 {{29,55,74,84},{74,74,0,-74},{84,-29,-74,55},{55,-84,74,-29}},
 {{84,74,55,29},{74,0,-74,-74},{55,-74,-29,84},{29,-74,84,-55}}
};
using Tile=std::array<int,16>;
struct Block { Tile source[16],prediction[16]; };
Block prepare(const Job& j,unsigned id,unsigned xy){
    const int w=j.org->w,x=int(id%(w/16))*16,y=int(id/(w/16))*16;
    const int dx=int(xy&63)-32,dy=int((xy>>6)&63)-32;
    Block b{};
    for(int i=0;i<256;i++){
        const int p=(y+i/16)*w+x+i%16,t=i/64*4+i%16/4,k=(i/16%4)*4+i%4;
        b.source[t][k]=j.org->data[p];
        b.prediction[t][k]=j.refs[0]->data[p+dy*w+dx];
    }
    return b;
}
// Dot products in scalar, separable order. The shader uses packed ivec4.
Tile pass(const Tile& in,int mode,bool vertical,bool inverse,int shift){
    Tile out;
    for(int i=0;i<16;i++){
        int v=1<<(shift-1),k=vertical?i/4:i%4;
        for(int t=0;t<4;t++)
            v+=in[vertical?t*4+i%4:i/4*4+t]*mat[mode][inverse?t:k][inverse?k:t];
        out[i]=inverse?std::clamp(v>>shift,-32768,32767):v>>shift;
    }
    return out;
}
unsigned score(const Block& b,int option){
    static constexpr int scale[]={26214,23302,20560,18396,16384,14564};
    static constexpr int inv[]={40,45,51,57,64,72};
    int per=int(rd18::qp/6),rem=int(rd18::qp%6),bits=17+per;
    unsigned d=0,r=option?3:1;
    for(int t=0;t<16;++t){
        Tile a{};
        if(option){
            for(int i=0;i<16;i++)a[i]=b.source[t][i]-b.prediction[t][i];
            a=pass(pass(a,option-1,false,false,3),option-1,true,false,8);
            bool nz=false;
            for(auto& c:a){
                int level=int((int64_t(std::abs(c))*scale[rem]+(int64_t(171)<<(bits-9)))>>bits);
                if(level){
                    nz=true;r+=2;
                    for(int v=level;v>1;v>>=1)r+=2;
                }
                int val=(c<0?-level:level)*inv[rem];
                int dq=per<3?(val+(1<<(2-per)))>>(3-per):val*(1<<(per-3));
                c=std::clamp(dq,-32768,32767);
            }
            r+=nz?5:1;
            a=pass(pass(a,option-1,true,true,7),option-1,false,true,10);
        }
        for(int i=0;i<16;i++){
            int e=b.source[t][i]-std::clamp(b.prediction[t][i]+a[i],0,1023);
            d+=unsigned(e*e);
        }
    }
    return d+std::max(1u,quant17*quant17/512u)*r;
}
unsigned winner(const Result* p){
    const unsigned c[]={p[0].xy,p[0].score,p[1].xy,p[1].score};
    return unsigned(std::min_element(c,c+4)-c);
}
bool check26(const Job& j,unsigned id,unsigned xy,unsigned sad,const Result* scores){
    constexpr int quarter[8]={-1,4,-10,58,17,-5,1,0};
    constexpr int taps[8]={-1,4,-11,40,40,-11,4,-1};
    const int w=j.org->w,h=j.org->h;
    const int ox=int(id%(w/16))*16+int(xy&63)-32,oy=int(id/(w/16))*16+int((xy>>6)&63)-32;
    if(ox<0||oy<0||ox+16>w||oy+16>h)return false;
    auto b=prepare(j,id,xy);
    const unsigned lambda=std::max(1u,quant17*quant17/512u);
    const unsigned n=sad>=128&&sad<=8192?(policy26>=5?9u:5u):1u;
    unsigned best=UINT32_MAX,dir=0;
    std::array<unsigned,4> win{};
    for(unsigned d=0;d<n;d++){
        if(d)for(int y=0;y<16;y++)for(int x=0;x<16;x++){
            int val=32;
            for(int k=0;k<8;k++){
                int offset=k-(d%2?4:3);
                int px=std::clamp(ox+x+((d-1)%4<2?offset:0),0,w-1);
                int py=std::clamp(oy+y+((d-1)%4>=2?offset:0),0,h-1);
                val+=(d<5?taps[k]:quarter[d%2?7-k:k])*j.refs[0]->data[py*w+px];
            }
            b.prediction[y/4*4+x/4][y%4*4+x%4]=std::clamp(val>>6,0,1023);
        }
        std::array<unsigned,4> opts{};
        for(int i=0;i<4;i++)opts[i]=score(b,i);
        unsigned cost=*std::min_element(opts.begin(),opts.end())+(d?2*lambda:0);
        if(cost<best){best=cost;dir=d;win=opts;}
    }
    return dir==((xy>>12)&15)&&win[0]==scores[0].xy&&win[1]==scores[0].score&&
           win[2]==scores[1].xy&&win[3]==scores[1].score;
}
bool check(const Job& j,unsigned id,unsigned xy,const Result* p){
    int x=int(id%(j.org->w/16))*16+int(xy&63)-32,y=int(id/(j.org->w/16))*16+int((xy>>6)&63)-32;
    if(x<0||y<0||x+16>j.org->w||y+16>j.org->h)return false;
    auto b=prepare(j,id,xy);
    return score(b,0)==p[0].xy&&score(b,1)==p[0].score&&score(b,2)==p[1].xy&&score(b,3)==p[1].score;
}
}
