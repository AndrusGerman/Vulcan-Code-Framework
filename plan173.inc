  // Plan only full-size blocks of the last reference. Integer starts read
  // exclusively from the preceding pyramid level. No above/left reads here.
  if(produce173){
    auto& p=*plan173;
    const int w=blockSize,taps=m_lowResFltSearch?4:6;
    const int radius=m_searchPttrn?6:12,delta=m_searchPttrn==2?6:4;
    const int side=2*radius/delta+1,first=side*side-(side&1);
    const int pitch=w+taps+1,record=(4+w*w+pitch*pitch+1)&~1;
    const bool check=::filters::audit;
    std::vector<int16_t> data{int16_t(w),int16_t(w),int16_t(taps),int16_t(radius),
      int16_t(delta),int16_t(first),int16_t(record),int16_t(check)};
    data.reserve(8+16*taps+record*p.count);
    for(int phase=0;phase<16;++phase){
      auto* f=m_lowResFltSearch?m_interpolationFilter4[phase]:m_interpolationFilter8[phase]+1;
      data.insert(data.end(),f,f+taps);
    }
    const CPelBuf ref=buffer.Y(),src=orig.Y();
    for(unsigned b=0;b<p.count;++b){
      int bx=int((p.first+b)%p.cols)*w;
      blockY=int((p.first+b)/p.cols)*w;
      Start s;
      integerStart(bx,0,1,s);
      const auto& v=s.best;
      p.cells[b]={s.cx,s.cy,v.x,v.y,v.error};
      data.push_back(int16_t(v.x&15));data.push_back(int16_t(v.y&15));
      data.push_back(int16_t(v.error&65535));data.push_back(int16_t(v.error>>16));
      ::filters::pack(data,src.bufAt(bx,blockY),src.stride,w,w);
      int rx=bx+(v.x>>4)-taps/2,ry=blockY+(v.y>>4)-taps/2;
      if(rx>=0&&ry>=0&&rx+pitch<=int(ref.width)&&ry+pitch<=int(ref.height))
        ::filters::pack(data,ref.bufAt(rx,ry),ref.stride,pitch,pitch);
      else for(int j=0;j<pitch;++j){
        auto* row=ref.buf+std::clamp(ry+j,0,int(ref.height)-1)*ref.stride;
        for(int i=0;i<pitch;++i)data.push_back(row[std::clamp(rx+i,0,int(ref.width)-1)]);
      }
      if(data.size()%2)data.push_back(0);
    }
    std::vector<int> result;
    if(!::filters::refine(data,p.count,result))return false;
    for(unsigned b=0;b<p.count;++b){
      auto& v=p.cells[b];
      const int* r=result.data()+b*(check?67:3);
      int vx=(v.x&~15)+r[0],vy=(v.y&~15)+r[1];
      if(check){
        int bx=int((p.first+b)%p.cols)*w,by=int((p.first+b)/p.cols)*w;
        int idx=3;
        for(int level=0;level<3;++level){
          const int rad=level?3-level:radius,step=level?rad:delta;
          const int cx=v.x,cy=v.y;
          for(int j=-rad;j<=rad;j+=step)for(int i=-rad;i<=rad;i+=step)if(i||j){
            int cost=motionErrorLuma(orig,buffer,refMargin,bx,by,cx+i,cy+j,w,MAX_INT);
            if(cost!=r[idx++])++::filters::stripeErrors;
            if(cost<v.error){v.x=cx+i;v.y=cy+j;v.error=cost;}
          }
        }
        ::filters::stripeChecked+=idx-3;
        if(v.x!=vx||v.y!=vy||v.error!=r[2])++::filters::stripeErrors;
      }
      v.x=vx;v.y=vy;v.error=r[2];
    }
    return true;
  }
  bool joined173=false;
  unsigned used173=0;
  struct Used173 {
    unsigned& n;
    ~Used173(){if(n)::lotes173::consumed+=n;}
  } report173{used173};
