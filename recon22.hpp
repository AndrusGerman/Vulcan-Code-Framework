// Included by recon19.cpp after the device and per-picture map definitions.
// All GPU writes are serialized, but an exact lookup never waits for a map.
Counts22 s22;
static trace::Vulkan residualTime;
bool candidate22(const Map& m){
    if(!m.done.load(std::memory_order_acquire)){
        if(!m.started.exchange(true,std::memory_order_relaxed))++s22.overlap;
        return false;
    }
    return true;
}
bool claim22(Map& m){
    return !m.claimed.load(std::memory_order_relaxed) && m.done.load(std::memory_order_acquire) &&
           !m.claimed.exchange(true,std::memory_order_relaxed);
}
bool reconstruct22(const Plane22 planes[3],unsigned side,uint32_t* dist){
    // The separate per-picture trial is bounded to one single-TU CU. Do not
    // queue behind analysis. Slot zero is scratch; slots 1..N remain immutable.
    std::unique_lock<std::mutex> guard(dispatchLock,std::try_to_lock);
    if(!guard || !gpu || !gpu->residual22 || (side!=16&&side!=32))return false;
    // A single tiny TU is cheaper locally than a synchronous round trip
    // on a queue shared with UHD picture analysis.
    if(storedW*storedH>=6000000||storedW*storedH<4608)return false;
    auto begin=trace::Clock::now();
    auto* input=static_cast<int16_t*>(gpu->input.ptr);
    const unsigned count=side*side*3/2;
    unsigned idx=0;
    for(int c=0;c<3;c++){
        const auto& b=planes[c];
        const unsigned n=c?side/2:side;
        for(unsigned j=0;j<n;j++,idx+=n){
            std::memcpy(input+idx,b.p+j*b.pp,n*2);
            if(b.r)std::memcpy(input+count+idx,b.r+j*b.rp,n*2);
            else std::memset(input+count+idx,0,n*2);
            std::memcpy(input+2*count+idx,b.o+j*b.op,n*2);
        }
    }
    _mm_sfence();
    try{
        gpu->dispatch(1,1,1,{side,count,65527,0},residualTime,0,12+count*2);
    }catch(const std::exception& e){
        ++stats.errors;std::fprintf(stderr,"[recon22] %s\n",e.what());return false;
    }
    const auto* scores=static_cast<const uint32_t*>(gpu->stageOutput.ptr);
    const auto* pixels=reinterpret_cast<const int16_t*>(scores+3);
    idx=0;
    for(int c=0;c<3;c++){
        const auto& b=planes[c];
        const unsigned n=c?side/2:side;
        uint32_t sum=0;
        for(unsigned j=0;j<n;j++,idx+=n){
            if(audit)for(unsigned i=0;i<n;i++){
                int v=std::clamp(b.p[j*b.pp+i]+(b.r?b.r[j*b.rp+i]:0),0,1023);
                int d=v-b.o[j*b.op+i];sum+=d*d;
                if(v!=pixels[idx+i])++stats.errors;
            }
            std::memcpy(b.dst+j*b.dp,pixels+idx,n*2);
        }
        dist[c]=scores[c];
        if(audit&&scores[c]!=sum)++stats.errors;
    }
    ++s22.tus;s22.samples+=count;if(audit)s22.verified+=count;
    s22.residualMs+=trace::elapsed(begin);
    stats.upload+=count*6;stats.download+=12+count*2;
    return true;
}
static bool checkWinner22(const Map& m,const Planes& org,int i0,bool parentBlock){
    const int cols=parentBlock?m.cols/2:m.cols;
    uint32_t best=UINT32_MAX,mode=0,expected[3]{};
    for(int k=0;k<19;k++){
        uint32_t s[3]{};
        for(int c=0;c<3;c++){
            auto& p=org.c[c];int n=(c?8:16)*(parentBlock?2:1);
            for(int j=0;j<n;j++)for(int i=0;i<n;i++){
                int x=(i0%cols)*n+i,y=(i0/cols)*n+j;
                int d=p.p[y*p.pitch+x]-oracle20::pred(m,k,c,x,y);s[c]+=d*d;
            }
        }
        unsigned cost=s[0]+s[1]+s[2];
        if(cost<best){best=cost;mode=k;std::copy_n(s,3,expected);}
    }
    ++s22.checked;
    const auto* q=m.scores.data()+3*(i0+(parentBlock?m.cols*m.rows:0));
    return q[0]==(expected[0]|((mode>>4)<<30))&&q[1]==(expected[1]|(mode<<28))&&q[2]==expected[2];
}
