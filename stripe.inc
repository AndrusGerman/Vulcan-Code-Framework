  // Integer starts only depend on the previous resolution. The above and
  // left tests still consume the refined vectors on the original wavefront.
  struct Start { MotionVector best; int cx=0,cy=0; };
  auto integerStart=[&](int blockX,int range,int d,Start& start){
@INTEGER@
    start.cx=centerX;start.cy=centerY;
    start.best.set(best.x,best.y,best.error);
  };
  Start planned[32];
  int next=0,available=0;
  auto prepareStripe=[&](int x0)->int {
    const unsigned limit=::filters::stripeLimit.load(std::memory_order_relaxed);
    if(!limit || !previous || !doubleRes || bitDepth!=10 || blockSize>32 || blockSize%8 ||
       ::filters::stripeIssued.load(std::memory_order_relaxed)>=limit)return 0;
    int count=std::min(32,(origWidth-x0)/blockSize);
    if(prevLineX)count=std::min(count,(prevLineX->load()-x0+blockSize-1)/blockSize);
    if(count<8)return 0;
    const int w=blockSize,h=std::min<int>(blockSize,orig.Y().height-blockY)&~7;
    auto& policy=::filters::stripePolicy;
    const bool adapt=::filters::dynamicMode&&!::filters::audit;
    if(adapt){
      thread_local unsigned tick=0;
      if(++tick%policy.stride.load(std::memory_order_relaxed))return 0;
      if(policy.pending.load(std::memory_order_relaxed)>=2){++policy.busy;return 0;}
    }
    if(!h||::filters::stripeIssued.fetch_add(1)>=limit)return 0;
    struct Load { Load(){++::filters::stripePolicy.pending;} ~Load(){--::filters::stripePolicy.pending;} } load;
    const auto begin=::trace::Clock::now();
    double integerMs=0;
    const int taps=m_lowResFltSearch?4:6;
    const int radius=m_searchPttrn?6:12,delta=m_searchPttrn==2?6:4;
    const int side=2*radius/delta+1,first=side*side-(side&1);
    const int stride=w+taps+1,rows=h+taps+1;
    const int record=(4+w*h+stride*rows+1)&~1;
    const bool check=::filters::audit;
    std::vector<int16_t> data{int16_t(w),int16_t(h),int16_t(taps),int16_t(radius),
      int16_t(delta),int16_t(first),int16_t(record),int16_t(check)};
    data.reserve(8+16*taps+record*count);
    for(int phase=0;phase<16;++phase){
      auto* f=m_lowResFltSearch?m_interpolationFilter4[phase]:m_interpolationFilter8[phase]+1;
      data.insert(data.end(),f,f+taps);
    }
    const CPelBuf ref=buffer.Y();
    for(int b=0;b<count;++b){
      int bx=x0+b*blockSize;
      auto before=::trace::Clock::now();
      integerStart(bx,0,1,planned[b]);
      integerMs+=::trace::elapsed(before);
      const auto& v=planned[b].best;
      data.push_back(int16_t(v.x&15));data.push_back(int16_t(v.y&15));
      data.push_back(int16_t(v.error&65535));data.push_back(int16_t(v.error>>16));
      ::filters::pack(data,orig.Y().bufAt(bx,blockY),orig.Y().stride,w,h);
      const int rx=bx+(v.x>>4)-taps/2,ry=blockY+(v.y>>4)-taps/2;
      for(int j=0;j<rows;++j){
        const Pel* row=ref.buf+std::clamp(ry+j,0,int(ref.height)-1)*ref.stride;
        if(rx>=0&&rx+stride<=int(ref.width))data.insert(data.end(),row+rx,row+rx+stride);
        else for(int i=0;i<stride;++i)data.push_back(row[std::clamp(rx+i,0,int(ref.width)-1)]);
      }
      if(data.size()%2)data.push_back(0);
    }
    std::vector<int> result;
    if(!::filters::refine(data,unsigned(count),result))return 0;
    double deviceMs=::trace::elapsed(begin)-integerMs;
    if(adapt){
      auto start=::trace::Clock::now();
      for(int b=0;b<count;++b){
        auto& v=planned[b].best;
        MotionVector oracle;
        oracle.set(v.x,v.y,v.error);
        FilteredColumns columns;
        for(int l=0;l<3;l++){
          MotionVector center;
          center.set(oracle.x,oracle.y,oracle.error);
          testSubpelLattice(orig,buffer,refMargin,x0+b*blockSize,blockY,blockSize,center,l?3-l:radius,l?3-l:delta,columns,oracle);
        }
        auto* r=result.data()+b*3;
        if(oracle.x!=(v.x&~15)+r[0]||oracle.y!=(v.y&~15)+r[1]||oracle.error!=r[2])++::filters::stripeErrors;
      }
      policy.observe(::trace::elapsed(start)/count,deviceMs/count);
    }
    for(int b=0;b<count;++b){
      auto& v=planned[b].best;
      const int* r=result.data()+b*(check?67:3);
      const int vx=(v.x&~15)+r[0],vy=(v.y&~15)+r[1];
      if(check){
        int idx=3;
        for(int level=0;level<3;++level){
          const int rad=level?3-level:radius,step=level?rad:delta;
          const int cx=v.x,cy=v.y;
          for(int j=-rad;j<=rad;j+=step)for(int i=-rad;i<=rad;i+=step)if(i||j){
            int cost=motionErrorLuma(orig,buffer,refMargin,x0+b*blockSize,blockY,cx+i,cy+j,blockSize,MAX_INT);
            if(cost!=r[idx++])++::filters::stripeErrors;
            if(cost<v.error)v.set(cx+i,cy+j,cost);
          }
        }
        ::filters::stripeChecked+=idx-3;
        if(v.x!=vx||v.y!=vy||v.error!=r[2])++::filters::stripeErrors;
      }
      v.set(vx,vy,r[2]);
    }
    return count;
  };
