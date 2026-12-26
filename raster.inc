  // Only fixed rectangular scans may be parallelized. The diamond and star
  // refinements still depend on the best candidate of the previous round.
  auto tryRaster = [&](const SearchRange& range, int spacing) {
    if(!::raster::active || !m_cDistParam.sadFourPositions || m_tzQueued ||
       range.right<range.left || range.bottom<range.top || spacing<=0) return false;
    const auto& org=m_cDistParam.org;
    unsigned cols=unsigned((range.right-range.left)/spacing+1);
    unsigned rows=unsigned((range.bottom-range.top)/spacing+1);
    ::raster::Grid job{org.buf, cStruct.piRefY+ptrdiff_t(range.top)*cStruct.iRefStride+range.left,
      org.stride,cStruct.iRefStride,unsigned(org.width),unsigned(org.height),cols,rows,
      unsigned(spacing),unsigned(m_cDistParam.subShift),unsigned(DISTORTION_PRECISION_ADJUSTMENT(m_cDistParam.bitDepth))};
    if(!::raster::eligible(cols*rows) || cols>768 || rows>768)return false;
    for(unsigned x=0;x<cols;x++)job.xb[x]=m_pcRdCost->getBitsOfVectorHor(range.left+int(x)*spacing,cStruct.imvShift);
    for(unsigned y=0;y<rows;y++)job.yb[y]=m_pcRdCost->getBitsOfVectorVer(range.top+int(y)*spacing,cStruct.imvShift);
    for(unsigned i=0;i<=128;i++)job.price[i]=uint32_t(m_pcRdCost->getCost(i));
    ::raster::Answer answer;
    auto& costs=answer.costs;
    {
      VV_TRACE(P_GPU_HOST);
      if(!::raster::evaluate(job,answer))return false;
    }
    if(::raster::audit){
      unsigned bad=0;
      // SIMD normally exits once all four candidates have lost. During audit
      // compute complete costs in an isolated copy, leaving live bounds intact.
      auto full=m_cDistParam;
      full.maximumDistortionForEarlyExit=MAX_DISTORTION;
      for(unsigned i=0;i<costs.size();i+=4){
        const Pel* refs[4];Distortion sad[4];
        for(unsigned k=0;k<4;k++){
          size_t ix=std::min<size_t>(i+k,costs.size()-1);
          refs[k]=job.ref+(ix/cols)*spacing*job.refPitch+(ix%cols)*spacing;
        }
        full.sadFourPositions(full,refs,sad);
        for(unsigned k=0;k<4&&i+k<costs.size();++k){
          if(::raster::hierarchical && costs[i+k]==UINT32_MAX)costs[i+k]=uint32_t(sad[k]);
          else bad+=sad[k]!=costs[i+k];
        }
      }
      uint64_t best=UINT64_MAX;
      unsigned winner=0;
      for(unsigned k=0;k<costs.size();k++){
        int x=range.left+int(k%cols)*spacing,y=range.top+int(k/cols)*spacing;
        uint64_t total=uint64_t(costs[k])+m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift);
        if(total<best){best=total;winner=k;}
      }
      bad+=winner!=answer.index || costs[winner]!=answer.sad;
      ::raster::checked(unsigned(costs.size()),bad);
      if(bad)return false;
    }
    {
      unsigned k=answer.index;
      int x=range.left+int(k%cols)*spacing,y=range.top+int(k/cols)*spacing;
      auto mv=m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift);
      if(mv<cStruct.uiBestSad)
        xTZAcceptIfBetter(cStruct,TZCandidate{x,y,mv,uint32_t(spacing),0},answer.sad);
    }
    return true;
  };
