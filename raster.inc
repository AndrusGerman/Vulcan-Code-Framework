  // Only fixed rectangular scans may be parallelized. The diamond and star
  // refinements still depend on the best candidate of the previous round.
  // Shadow probe only. Compare the four axial predictions with the actual
  // VVenC winner after radius one. Never modify the live search or its bound.
  auto crossProbe=[&](int cx,int cy,int& x,int& y){
    if(!m_cDistParam.sadFourPositions || cx<=sr.left || cx>=sr.right ||
       cy<=sr.top || cy>=sr.bottom)return false;
    auto full=m_cDistParam;
    full.maximumDistortionForEarlyExit=MAX_DISTORTION;
    const auto stride=cStruct.iRefStride;
    const auto* p=cStruct.piRefY+ptrdiff_t(cy)*stride+cx;
    const Pel* refs[4]={p-stride,p-1,p+1,p+stride};
    const int dx[4]={0,-1,1,0},dy[4]={-1,0,0,1};
    Distortion sad[4],best=cStruct.uiBestSad;
    full.sadFourPositions(full,refs,sad);
    x=cx;y=cy;
    for(int j=0;j<4;++j){
      const int a=cx+dx[j],b=cy+dy[j];
      auto cost=sad[j]+m_pcRdCost->getCostOfVectorWithPredictor(a,b,cStruct.imvShift);
      if(cost<best){best=cost;x=a;y=b;}
    }
    return true;
  };
  Distortion gpuTotal16=MAX_DISTORTION,gpuSad16=0;
  int winX16=0,winY16=0;
  SearchRange predictedRange{};
  int predictedStep=0;
  std::unique_ptr<::raster::Plan> prepared;
  auto tryRaster = [&](const SearchRange& range, int spacing, bool ahead=false) {
    if((!::raster::active && !::raster::fastRaster) || !m_cDistParam.sadFourPositions || m_tzQueued ||
       range.right<range.left || range.bottom<range.top || spacing<=0) return false;
    const auto& org=m_cDistParam.org;
    unsigned cols=unsigned((range.right-range.left)/spacing+1);
    unsigned rows=unsigned((range.bottom-range.top)/spacing+1);
    if(cols>768 || rows>768)return false;
    // Dispatch large grids only. Preserve the SIMD path for every skipped grid.
    auto scanCPU=[&](int lastRow){
      // The bit price is separable before applying lambda. Keep the original
      // row-major order, including candidates tied across row boundaries.
      if(cols<8 || rows<4)return false;
#include "region-scan.inc"
      // A coarse field is only a hint. Re-price four legal grid points on
      // the actual VVenC buffers (including weighting and subsampling).
      Distortion ceiling=cStruct.uiBestSad;
      if(::field::enabled && (!::coop::enabled || cols*rows>=512) && (!::field::adaptive||::field::policy(cu.slice->poc)!=2)){
        auto pos=cu.lumaPos();
        const auto* mv=::field::lookup(cu.slice->poc,cu.slice->getRefPic(refPicList,iRefIdxPred)->poc,
          pos.x+int(org.width)/2,pos.y+int(org.height)/2);
        if(!mv||mv->action==0)++::field::fallback;
        else{
          ++::field::seeds;
          const int ix=std::clamp((mv->x-range.left)/spacing,0,int(cols)-2);
          const int iy=std::clamp((mv->y-range.top)/spacing,0,int(rows)-2);
          const Pel* four[4];
          TZCandidate nearMV[4];
          for(int k=0;k<4;k++){
            int x=range.left+(ix+(k&1))*spacing,y=range.top+(iy+(k>>1))*spacing;
            four[k]=cStruct.piRefY+ptrdiff_t(y)*cStruct.iRefStride+x;
            nearMV[k]={x,y,m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift),unsigned(spacing),0};
          }
          auto full=m_cDistParam;full.maximumDistortionForEarlyExit=MAX_DISTORTION;
          Distortion sad[4];full.sadFourPositions(full,four,sad);
          for(int k=0;k<4;k++)ceiling=std::min(ceiling,sad[k]+nearMV[k].mvCost);
          const auto kind=mv->category();
          if(::field::adaptive && ::field::policy(cu.slice->poc)==0 && kind<=1){
            for(int k=0;k<4;k++)xTZAcceptIfBetter(cStruct,nearMV[k],sad[k]);
            ++::field::reduced;return true;
          }
          if(::field::turbo && (kind==0 || kind==1 ||
             (kind==2 && mv->sad<=384 && mv->sad*2<mv->still) ||
             (kind==3 && mv->sad<=768)) && org.width<=32 && org.height<=32){
            for(int k=0;k<4;k++)xTZAcceptIfBetter(cStruct,nearMV[k],sad[k]);
            ++::field::reduced;return true;
          }
          if(ceiling<cStruct.uiBestSad){
            ++::field::tightened;
            m_cDistParam.maximumDistortionForEarlyExit=ceiling+1;
          }
        }
      }
      unsigned xb[768];
      for(unsigned i=0;i<cols;++i)
        xb[i]=m_pcRdCost->getBitsOfVectorHor(range.left+int(i)*spacing,cStruct.imvShift);
      const Pel* refs[4];
      TZCandidate pending[4];
      unsigned len=0;
      Distortion best=cStruct.uiBestSad,bestSad=0;
      TZCandidate winner{};
      for(int y=range.top;y<=lastRow;y+=spacing){
        const auto yb=m_pcRdCost->getBitsOfVectorVer(y,cStruct.imvShift);
        const Pel* row=cStruct.piRefY+ptrdiff_t(y)*cStruct.iRefStride;
        for(unsigned i=0;i<cols;++i){
          // Contiguous quartet. Feed the native AVX2 SAD kernel directly
          // and add the MV prices in two 64-bit lanes without truncation.
          if(::raster::inter && !::raster::dense && !len && i+4<=cols){
            const int x=range.left+int(i)*spacing;
            Distortion price[4],sad[4],total[4];
            for(unsigned j=0;j<4;++j){
              refs[j]=row+x+int(j)*spacing;
              price[j]=m_pcRdCost->getCost(xb[i+j]+yb);
            }
            ::trace::sad(true);
            m_cDistParam.sadFourPositions(m_cDistParam,refs,sad);
            for(int j=0;j<4;j+=2){
              auto a=_mm_loadu_si128(reinterpret_cast<const __m128i*>(price+j));
              auto b=_mm_loadu_si128(reinterpret_cast<const __m128i*>(sad+j));
              _mm_storeu_si128(reinterpret_cast<__m128i*>(total+j),_mm_add_epi64(a,b));
            }
            for(int j=0;j<4;++j)if(total[j]<best){
              best=total[j];bestSad=sad[j];
              winner={x+j*spacing,y,price[j],unsigned(spacing),0};
              m_cDistParam.maximumDistortionForEarlyExit=best;
            }
            i+=3;continue;
          }
          const auto price=m_pcRdCost->getCost(xb[i]+yb);
          if(price>=best||price>ceiling)continue;
          int x=range.left+int(i)*spacing;
          pending[len]={x,y,price,unsigned(spacing),0};
          refs[len++]=row+x;
          if(len==4){
            Distortion sad[4];
            ::trace::sad(true);
            m_cDistParam.sadFourPositions(m_cDistParam,refs,sad);
            for(int j=0;j<4;++j){
              auto cost=sad[j]+pending[j].mvCost;
              if(cost<=ceiling&&cost<best){
                best=cost;bestSad=sad[j];winner=pending[j];
                m_cDistParam.maximumDistortionForEarlyExit=best;
              }
            }
            len=0;
          }
        }
      }
      if(::field::enabled)m_cDistParam.maximumDistortionForEarlyExit=best;
      if(best<cStruct.uiBestSad)xTZAcceptIfBetter(cStruct,winner,bestSad);
      for(unsigned j=0;j<len;++j)m_tzQueue[j]=pending[j];
      m_tzQueued=int(len);
      xTZSearchFlush(cStruct);
      return true;
    };
    const bool reuse=prepared && !ahead && spacing==predictedStep &&
      range.left==predictedRange.left && range.top==predictedRange.top && range.bottom==predictedRange.bottom && range.right==predictedRange.right;
    const bool timed=::multi13::shared15&&cols*rows>=1024;
    const unsigned bucket=::raster::band(uint64_t(cols)*rows*org.width*(org.height>>m_cDistParam.subShift));
    if(!reuse && (!::raster::active || (::raster::overlap && (cols<8 || rows<8 || uint64_t(cols)*rows*org.width*(org.height>>m_cDistParam.subShift)<131072)) ||
        (timed&&!::raster::chooseDevice(bucket,cu.slice->poc)) || !::raster::eligible(cols*rows,cu.slice->poc))){
      if(ahead)return false;
      thread_local unsigned sample=0;
      if(timed&&!::raster::audit&&((++sample&63)==1)){
        auto t=::regional::Clock::now();
        bool ok=scanCPU(range.bottom);
        if(ok){
          auto& h=::raster::latency[bucket];
          ::raster::History::update(h.cpu,::regional::ns(t));++h.sampled;
        }
        return ok;
      }
      return scanCPU(range.bottom);
    }
    // Start the suffix first. Resolve the prefix on this worker while the
    // queue is running. Strict comparison preserves the earlier winner.
    unsigned prefix=!::coop::adaptive && (::raster::inter||::raster::overlap) && cols>=8 && rows>=8 ? (::raster::dense?rows/8:rows/2) : 0;
    int gpuTop=range.top+int(prefix)*spacing;
    rows-=prefix;
    ::raster::Grid job{org.buf, cStruct.piRefY+ptrdiff_t(gpuTop)*cStruct.iRefStride+range.left,
      org.stride,cStruct.iRefStride,unsigned(org.width),unsigned(org.height),cols,rows,
      unsigned(spacing),unsigned(m_cDistParam.subShift),unsigned(DISTORTION_PRECISION_ADJUSTMENT(m_cDistParam.bitDepth)),cu.slice->poc};
    if(cStruct.stableFrame){
      const auto plane=cStruct.stableFrame->getRecoBuf(COMP_Y);
      job.frame=plane.buf;job.fw=plane.width;job.fh=plane.height;
      job.refPOC=cStruct.stableFrame->getPOC();
    }
    job.ctu=::raster::currentCTU();
    for(unsigned x=0;x<cols;x++)job.xb[x]=m_pcRdCost->getBitsOfVectorHor(range.left+int(x)*spacing,cStruct.imvShift);
    for(unsigned y=0;y<rows;y++)job.yb[y]=m_pcRdCost->getBitsOfVectorVer(gpuTop+int(y)*spacing,cStruct.imvShift);
    for(unsigned i=0;i<=128;i++)job.price[i]=uint32_t(m_pcRdCost->getCost(i));
    // Speculate around the cheapest MV and the centre. Only use the
    // resulting upper bound for strict pruning, never commit a prediction.
    if(::raster::hierarchical && org.width*(org.height>>job.shift)>64){
      unsigned px=0,py=0;
      for(unsigned i=1;i<cols;++i)if(job.xb[i]<job.xb[px])px=i;
      for(unsigned i=1;i<rows;++i)if(job.yb[i]<job.yb[py])py=i;
      const unsigned xs[]={px,cols/2,px,cols/2};
      const unsigned ys[]={py,rows/2,rows/2,py};
      const Pel* refs[4];
      for(unsigned i=0;i<4;++i)refs[i]=job.ref+ys[i]*spacing*job.refPitch+xs[i]*spacing;
      auto full=m_cDistParam;
      full.maximumDistortionForEarlyExit=MAX_DISTORTION;
      Distortion sad[4];
      full.sadFourPositions(full,refs,sad);
      for(unsigned i=0;i<4;++i){
        uint64_t cost=uint64_t(sad[i])+m_pcRdCost->getCost(job.xb[xs[i]]+job.yb[ys[i]]);
        if(cost<job.seed)job.seed=uint32_t(cost);
      }
    }
    ::raster::Answer localResult;
    auto& answer=reuse?prepared->answer:localResult;
    auto& costs=answer.costs;
    ::raster::Request localRequest(job,answer);
    auto& request=reuse?prepared->request:localRequest;
    if(ahead){
      auto next=std::make_unique<::raster::Plan>(job);
      if(!next->request.launch())return false;
      predictedRange=range;predictedStep=spacing;
      prepared=std::move(next);
      ::raster::predicted(false);
      return true;
    }
    if(reuse)::raster::predicted(true);
    else if(!request.launch())return false;
    if(prefix){scanCPU(gpuTop-spacing);::raster::prefixWork+=prefix*cols;}
    if(::raster::audit){
      unsigned bad=0;
      // SIMD normally exits once all four candidates have lost. During audit
      // compute complete costs in an isolated copy, leaving live bounds intact.
      auto full=m_cDistParam;
      full.maximumDistortionForEarlyExit=MAX_DISTORTION;
      std::vector<uint32_t> oracle(costs.size());
      for(unsigned i=0;i<costs.size();i+=4){
        const Pel* refs[4];Distortion sad[4];
        for(unsigned k=0;k<4;k++){
          size_t ix=std::min<size_t>(i+k,costs.size()-1);
          refs[k]=job.ref+(ix/cols)*spacing*job.refPitch+(ix%cols)*spacing;
        }
        full.sadFourPositions(full,refs,sad);
        for(unsigned k=0;k<4&&i+k<costs.size();++k)oracle[i+k]=uint32_t(sad[k]);
      }
      if(!request.consume())return false;
      for(unsigned k=0;k<costs.size();++k){
        if(::raster::hierarchical && costs[k]==UINT32_MAX)costs[k]=oracle[k];
        else bad+=oracle[k]!=costs[k];
      }
      uint64_t best=UINT64_MAX;
      unsigned winner=0;
      for(unsigned k=0;k<costs.size();k++){
        int x=range.left+int(k%cols)*spacing,y=gpuTop+int(k/cols)*spacing;
        uint64_t total=uint64_t(costs[k])+m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift);
        if(total<best){best=total;winner=k;}
      }
      bad+=winner!=answer.index || costs[winner]!=answer.sad || (!::raster::hierarchical&&best!=answer.total);
      ::raster::checked(unsigned(costs.size()),bad);
      if(bad)return false;
    }
    {
      VV_TRACE(P_GPU_HOST);
      if(!request.consume())return false;
      unsigned k=answer.index;
      int x=range.left+int(k%cols)*spacing,y=gpuTop+int(k/cols)*spacing;
      auto mv=::raster::hierarchical?m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift):Distortion(answer.total-answer.sad);
      if(::pool16::capacity&&answer.total<cStruct.uiBestSad){
        gpuTotal16=answer.total;gpuSad16=answer.sad;
        winX16=x;winY16=y;++::pool16::wins;
      }
      if(mv<cStruct.uiBestSad)
        xTZAcceptIfBetter(cStruct,TZCandidate{x,y,mv,uint32_t(spacing),0},answer.sad);
    }
    return true;
  };
