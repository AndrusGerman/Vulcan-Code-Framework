  ::filters::Probe vkProbe;
  auto& vkMeter=::filters::meters[::filters::Subpel];
  if(w>0 && h>0 && w<=32 && h<=32 && num>0 && m_encCfg->m_internalBitDepth[CH_L]==10 && vkProbe.take(vkMeter)){
    const int taps=m_lowResFltSearch?4:6,margin=taps/2-1;
    std::vector<int16_t> data{int16_t(taps),int16_t(num)};
    data.reserve(2+w*h+num*(2*taps+(w+taps-1)*(h+taps-1)));
    ::filters::pack(data,orig.Y().buf+x+y*orig.Y().stride,orig.Y().stride,w,h);
    for(int i=0;i<num;i++){
      for(int phase:{dx[i]&15,dy[i]&15}){
        auto* f=m_lowResFltSearch?m_interpolationFilter4[phase]:m_interpolationFilter8[phase]+1;
        data.insert(data.end(),f,f+taps);
      }
      ptrdiff_t stride=0;
      auto p=getRefBlock(buffer.Y(),refMargin,x+(dx[i]>>4),y+(dy[i]>>4),w,h,stride);
      ::filters::pack(data,p-margin*(stride+1),stride,w+taps-1,h+taps-1);
    }
    std::vector<int> costs(num);
    if(::filters::run(::filters::Subpel,data,w,h,num,costs)){
      vkProbe.finish();
      if(vkProbe.compare()){
        ::filters::CpuTime timer(vkProbe);
        for(int i=0;i<num;i++)
          vkMeter.check(costs[i],motionErrorLuma(orig,buffer,refMargin,x,y,dx[i],dy[i],bs,MAX_INT));
      }
      for(int i=0;i<num;i++)if(costs[i]<best.error)best.set(dx[i],dy[i],costs[i]);
      return;
    }
  }
