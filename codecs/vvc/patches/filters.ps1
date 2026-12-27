$h='src/source/Lib/CommonLib/MCTF.h'
$z=Get-Content $h -Raw
if(!$z.Contains('  TemporalFilterSourcePicInfo()')){throw 'reference layout'}
Set-Content $h ($z.Replace('  TemporalFilterSourcePicInfo()', "  uint64_t vkGeneration=0;`n  TemporalFilterSourcePicInfo()"))
$m='src/source/Lib/CommonLib/MCTF.cpp'
$t=Get-Content $m -Raw
$at=$t.IndexOf('void MotionSearch::testSubpelLattice(')
$j=$t.IndexOf('  if( m_lowResFltSearch && w >= 16',$at)
if($j -lt 0){throw 'Subpel layout'}
$t=$t.Insert($j,(Get-Content subpel.inc -Raw)+"`n")
# Reuse the upstream integer search verbatim for both the stripe and CPU path.
$ln=$t.IndexOf('bool MotionSearch::estimateLumaLn(')
$loop=$t.IndexOf('  for( int blockX = blockX_.load();',$ln)
$b=$t.IndexOf('    MotionVector best;',$loop)
$end=$t.IndexOf('    if (doubleRes)',$b)
if($ln -lt 0 -or $loop -lt 0 -or $b -lt 0 -or $end -lt 0){throw 'Stripe layout'}
$d='    const int d = previous == NULL && m_searchPttrn == 2 ? 2 : 1;'
$integer=$t.Substring($b,$end-$b).Replace($d,'')
$stripe=(Get-Content stripe.inc -Raw).Replace('@INTEGER@',$integer)
$body=@'
    const int d = previous == NULL && m_searchPttrn == 2 ? 2 : 1;
    if(!previous)range=8;
    if(doubleRes&&next==available){next=0;available=prepareStripe(blockX);}
    const bool refined=next<available;
    Start single;
    if(!refined)integerStart(blockX,range,d,single);
    const auto& current=refined?planned[next++]:single;
    const int centerX=current.cx,centerY=current.cy;
    MotionVector best,prevBest;
    best.set(current.best.x,current.best.y,current.best.error);
    if(doubleRes&&!refined)
'@
$t=$t.Substring(0,$loop)+$stripe+"`n"+$t.Substring($loop,$b-$loop)+$body+$t.Substring($end+'    if (doubleRes)'.Length)
$i=$t.IndexOf('void MCTF::subsampleReference(')
$t=$t.Insert($i,(Get-Content pyramid.inc -Raw)+"`n")
$t=$t.Replace('  subsampleLuma( ref.srcPic->picBuffer, ref.bufferSub2 );', "  if(makePyramid(ref.srcPic->picBuffer,ref.bufferSub2,ref.bufferSub4,ref.bufferSub8,addLevel,m_padding))return;`n  subsampleLuma( ref.srcPic->picBuffer, ref.bufferSub2 );")
$i=$t.IndexOf('    subsampleLuma( origBuf,')
$j=$t.IndexOf('    // determine motion vectors',$i)
$t=$t.Insert($j,"    }`n")
$t=$t.Insert($i,"    if(!makePyramid(origBuf,origSubsampled2,origSubsampled4,origSubsampled8,condAddLevel,m_padding)){`n")
$start=$t.IndexOf('void MCTF::bilateralFilter(')
$t=$t.Insert($t.IndexOf('{',$start)+1,"`n  if(!srcFrameInfo.empty())srcFrameInfo.front().vkGeneration=++::filters::serial;`n")
$i=$t.IndexOf('void MCTF::xFinalizeBlkLine(')
$j=$t.IndexOf('      for( int bx = 0, xBlkAddr = 0;', $i)
if($j -lt 0){throw 'fraction row'}
$t=$t.Insert($j,(Get-Content fraction.inc -Raw)+"`n")
$i=$t.IndexOf('          if( m_lowResFltApply )',$j)
$j=$t.IndexOf('          if( mv.rmsme',$i)
if($j -lt 0){throw 'fraction correction'}
$t=$t.Insert($j,@'
          }
          if(!filtered.empty()){
            const int* predicted=filtered.data()+(xBlkAddr*numRefs+i)*w*h/2;
            if(probe.compare()){
              unsigned bad=0;
              for(int q=0;q<w*h;q++)bad+=((predicted[q/2]>>((q%2)*16))&1023)!=dst[q];
              fracMeter.checked+=w*h;fracMeter.errors+=bad;
            }
            std::memcpy(dst,predicted,w*h*sizeof(Pel));
          }

'@)
$t=$t.Insert($i,"          if(filtered.empty()||probe.compare()){ ::filters::CpuTime vkTimer(probe);`n")
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/CommonLib/InterPrediction.cpp'
$t=Get-Content $m -Raw
$j=$t.IndexOf('          for( int ver = -2; ver <= 2; ver++ )',$t.IndexOf('void DMVR::xProcessDMVR('))
if($j -lt 0){throw 'dmvr'}
$t=$t.Insert($j,@'
          std::vector<int> costsVk;
          ::filters::Probe probe;
          auto& dm=::filters::meters[::filters::Dmvr];
          if(bd==10 && dx<=16 && dy<=16 && distParam.subShift==1 && probe.take(dm)){
            std::vector<int16_t> input;
            for(const auto* ptr:{addrL0,addrL1})
              ::filters::pack(input,ptr-2*bilinearBufStride-2,bilinearBufStride,dx+4,dy+4);
            input.push_back(int16_t(minCost&65535));input.push_back(int16_t(minCost>>16));
            costsVk.resize(26);
            if(!::filters::run(::filters::Dmvr,input,dx,dy,1,costsVk))costsVk.clear();probe.finish();
          }
          if(costsVk.empty()||probe.compare())

'@)
$tail=$t.IndexOf('          pSADsArray = &sadArray[',$j)
if($tail -lt 0){throw 'DMVR winner layout'}
$t=$t.Insert($tail,@'
          if(!costsVk.empty()){
            const int best=costsVk[25];
            if(best<0||best>=25)THROW("DMVR Vulkan winner");
            if(probe.compare()){
              dm.check(best,(deltaMV[1]+2)*5+deltaMV[0]+2);
              dm.check(costsVk[best],int(minCost));
              ++::filters::dmvrVerified;
            }
            for(int i=0;i<25;i++)sadArray[i]=costsVk[i];
            deltaMV[0]=best%5-2;deltaMV[1]=best/5-2;minCost=costsVk[best];
            ++::filters::dmvrWinners;
          }

'@)
$needle='            distParam.dmvrSadX5( distParam, pSADsArray, ver != 0 );'
if(!$t.Contains($needle)){throw 'dmvr sad'}
$t=$t.Replace($needle,@'
            if(costsVk.empty()||probe.compare()){::filters::CpuTime vkTimer(probe);distParam.dmvrSadX5(distParam,pSADsArray,ver!=0);}
            if(!costsVk.empty())for(int col=0;col<5;++col){
              if(ver==0 && col==2)continue;
              int v=costsVk[(ver+2)*5+col];
              if(probe.compare())dm.check(v,int(pSADsArray[col]));
              // Keep the independent SIMD array intact through the winner check.
            }
'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/CommonLib/TrQuant.cpp'
$t=Get-Content $m -Raw
$i=$t.IndexOf('void TrQuant::xT(')
$j=$t.IndexOf('#if ENABLE_SIMD_TRAFO',$t.IndexOf('CHECK( shift_2nd < 0',$i))
$k=$t.IndexOf('    // The kernels leave the rows',$j)
if($j -lt 0 -or $k -lt 0){throw 'Transform layout'}
$t=$t.Insert($k,@'
    }
    if(!coeffVk.empty())for(int q=0;q<width*height;q++){
      if(probe.compare())tmeter.check(coeffVk[q],dstCoeff.buf[q]);
      dstCoeff.buf[q]=coeffVk[q];
    }
    if(!coeffVk.empty() && ::filters::quant){
      auto& fq=*::filters::quant;
      int count=width*height;
      fq.coeff.assign(coeffVk.begin(),coeffVk.begin()+count);
      fq.nonzero=false;
      for(int i=0;i<count;i++){
        auto level=coeffVk[count+i];
        if(probe.compare()){
          int64_t scaled=int64_t(std::abs(coeffVk[i]))*fq.scale+(int64_t(fq.bias)<<(fq.shift-9));
          if(level!=(scaled>>fq.shift))++::filters::quantErrors;
        }
        fq.nonzero|=level!=0;
      }
      ::filters::quantLevels+=count;
    }

'@)
$t=$t.Insert($j,@'
    std::vector<int> coeffVk;
    auto transformKind=width==8?::filters::Transform:(width==16?::filters::Tr16 : ::filters::Tr32);
    ::filters::Probe probe;
    auto& tmeter=::filters::meters[transformKind];
    if((width==8||width==16||width==32) && height==width && !skipWidth && !skipHeight && bitDepth==10 &&
       shift_1st>0 && shift_2nd>0 && trTypeHor>=0 && trTypeHor<=2 && trTypeVer>=0 && trTypeVer<=2 && (!::filters::fuse||::filters::quant) && probe.take(tmeter)){
      std::vector<int16_t> data;
      ::filters::pack(data,resiBuf,resiStride,width,height);
      for(int type:{trTypeHor,trTypeVer}){
        auto appendMatrix=[&](const auto& a,const auto& b,const auto& c){
          const auto& mat=type==DCT2?a:(type==DST7?b:c);
          for(int k=0;k<width;k++)for(int j=0;j<width;j++)
            data.push_back(int16_t(mat[TRANSFORM_FORWARD][k][j]));
        };
        if(width==8)appendMatrix(g_trCoreDCT2P8,g_trCoreDST7P8,g_trCoreDCT8P8);
        if(width==16)appendMatrix(g_trCoreDCT2P16,g_trCoreDST7P16,g_trCoreDCT8P16);
        if(width==32)appendMatrix(g_trCoreDCT2P32,g_trCoreDST7P32,g_trCoreDCT8P32);
      }
      auto* fq=::filters::quant;
      data.push_back(int16_t(fq?fq->scale:0));
      data.push_back(int16_t(fq?fq->shift:0));
      data.push_back(int16_t(fq?fq->bias:0));
      coeffVk.resize(width*height*(fq?2:1));
      if(!::filters::run(transformKind,data,shift_1st,shift_2nd,1,coeffVk))coeffVk.clear();probe.finish();
    }
    if(coeffVk.empty()||probe.compare()){
      ::filters::CpuTime vkTimer(probe);

'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$t=Get-Content $m -Raw
$i=$t.IndexOf('void TrQuant::transformNxN(')
$j=$t.IndexOf('  CoeffBuf tempCoeff(',$i)
if($j -lt 0){throw 'Quant transform hook'}
$t=$t.Insert($j,@'
  ::filters::QuantScope fusion;
  if(::filters::fuse && (tu.cs->picture->useSelectiveRdoq || ::filters::audit || !::filters::dynamicMode) && !loadTr && !tu.cu->lfnstIdx && uiWidth==uiHeight && tu.mtsIdx[compID]!=MTS_SKIP){
    const auto& sps=*tu.cs->sps;
    const bool dq=tu.cs->slice->depQuantEnabled;
    const int qp=cQP.Qp(false)+int(dq);
    const int per=dq?qp/6:cQP.per(false);
    const int rem=dq?qp-6*per:cQP.rem(false);
    auto& q=fusion.block;
    q.shift=QUANT_SHIFT+per+getTransformShift(sps.bitDepths[toChannelType(compID)],rect.size(),sps.getMaxLog2TrDynamicRange());
    q.bias=compID==COMP_Y?171:256;
    if(q.shift>=9 && q.shift<=29 && rem>=0 && rem<6){
      q.scale=g_quantScales[0][rem];
      ::filters::quant=&q;
    }
  }

'@)
Set-Content $m $t
$m='src/source/Lib/CommonLib/Quant.cpp'
$t=Get-Content $m -Raw
$j=$t.IndexOf('    return xNeedRdoq( piCoef.buf, efArea, defaultQuantisationCoefficient, iAdd, iQBits );')
if($j -lt 0){throw 'Selective quant hook'}
$t=$t.Insert($j,@'
  {
    const auto* q=::filters::quant;
    if(q && q->coeff.size()==efArea && q->scale==defaultQuantisationCoefficient &&
       q->shift==iQBits && (int64_t(q->bias)<<(q->shift-9))==iAdd &&
       std::equal(q->coeff.begin(),q->coeff.end(),piCoef.buf)){
      if(::filters::audit && q->nonzero!=xNeedRdoq(piCoef.buf,efArea,defaultQuantisationCoefficient,iAdd,iQBits))++::filters::quantErrors;
      ++::filters::quantUsed;
      return q->nonzero;
    }
  }
  if(!enableScalingLists)

'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/EncoderLib/EncSampleAdaptiveOffset.cpp'
$t=Get-Content $m -Raw
$needle='        calcSaoStatisticsBo(width,endX,endY,srcLine,orgLine,srcStride,orgStride,channelBitDepth,count,diff);'
if(!$t.Contains($needle)){throw 'SAO layout'}
$start=$t.IndexOf('void EncSampleAdaptiveOffset::getBlkStats(')
$loop=$t.IndexOf('  for(int typeIdx=0;', $start)
$after=$t.IndexOf('void EncSampleAdaptiveOffset::deriveLoopFilterBoundaryAvailibility', $loop)
$close=$t.LastIndexOf('}', $after)
if($start -lt 0 -or $loop -lt 0 -or $close -lt $loop){throw 'SAO CTU layout'}
$t=$t.Insert($close,"  if(!gpuStats.empty())consumeStats();`n")
$t=$t.Insert($loop,(Get-Content sao-direct.inc -Raw)+"`n")
$t=$t.Replace($needle,@'
        ::filters::Probe probe;
        auto& sm=::filters::meters[::filters::Sao];
        bool used=false;
        if(channelBitDepth==10 && endX>0 && endY>0 && endX<=128 && endY<=128 && sm.issued.load(std::memory_order_relaxed)<sm.limit && probe.take(sm)){
          std::vector<int16_t> input;
          ::filters::pack(input,srcLine,srcStride,endX,endY);
          ::filters::pack(input,orgLine,orgStride,endX,endY);
          std::vector<int> bands(64);
          used=::filters::run(::filters::Sao,input,endX,endY,1,bands);
          probe.finish();
          if(used){
            if(probe.compare()){
              int64_t cnt[32]{},delta[32]{};
              {::filters::CpuTime vkTimer(probe);calcSaoStatisticsBo(width,endX,endY,srcLine,orgLine,srcStride,orgStride,channelBitDepth,cnt,delta);}
              for(int k=0;k<32;k++){sm.check(bands[k],int(cnt[k]));sm.check(bands[32+k],int(delta[k]));}
            }
            for(int k=0;k<32;k++){count[k]+=bands[k];diff[k]+=bands[32+k];}
          }
        }
        if(!used)calcSaoStatisticsBo(width,endX,endY,srcLine,orgLine,srcStride,orgStride,channelBitDepth,count,diff);
'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/EncoderLib/EncAdaptiveLoopFilter.cpp'
$t=Get-Content $m -Raw
$needle='          m_filter5x5Blk[nonLinAlfChroma]( m_classifier, recBuf, recExtBufCTU, blk, blkSrc, compID, m_chromaCoeffFinal[alt_num], m_chromaClippFinal[alt_num], clpRngs[compIdx], cs, m_alfVBChmaCTUHeight, m_alfVBChmaPos );'
if(!$t.Contains($needle)){throw 'ALF layout'}
$t=$t.Replace($needle,@'
          ::filters::Probe probe;
          auto& am=::filters::meters[::filters::Alf];
          std::vector<int> av;
          int aw=blk.width,ah=blk.height;
          if(clpRngs[compIdx].bd==10 && aw<=64 && ah<=64 && probe.take(am)){
            auto plane=recExtBufCTU.get(compID);
            std::vector<int16_t> data{int16_t(blk.y),int16_t(m_alfVBChmaCTUHeight),int16_t(m_alfVBChmaPos)};
            for(int j=0;j<6;j++)data.push_back(m_chromaCoeffFinal[alt_num][j]);
            for(int j=0;j<6;j++)data.push_back(m_chromaClippFinal[alt_num][j]);
            ::filters::pack(data,plane.buf-2*plane.stride-2,plane.stride,aw+4,ah+4);
            av.resize(aw*ah);
            if(!::filters::run(::filters::Alf,data,aw,ah,1,av))av.clear();probe.finish();
          }
          if(av.empty()||probe.compare()){::filters::CpuTime vkTimer(probe);
            m_filter5x5Blk[nonLinAlfChroma]( m_classifier, recBuf, recExtBufCTU, blk, blkSrc, compID, m_chromaCoeffFinal[alt_num], m_chromaClippFinal[alt_num], clpRngs[compIdx], cs, m_alfVBChmaCTUHeight, m_alfVBChmaPos );
          }
          if(!av.empty()){
            auto plane=recBuf.get(compID);
            for(int y=0;y<ah;y++)for(int x=0;x<aw;x++){
              auto& value=plane.buf[(blk.y+y)*plane.stride+blk.x+x];
              if(probe.compare())am.check(av[y*aw+x],value);
              value=Pel(av[y*aw+x]);
            }
          }
'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/CommonLib/SampleAdaptiveOffset.cpp'
$t=Get-Content $m -Raw
$i=$t.IndexOf('      offsetBlock( cs.sps->bitDepths')
$end='m_signLineBuf1, m_signLineBuf2 );'
$j=$t.IndexOf($end,$i)
if($i -lt 0 -or $j -lt 0){throw 'SAO application layout'}
$t=$t.Insert($j+$end.Length,@'

      }
      if(!adjusted.empty()){
        for(int y=0;y<bh;y++)for(int x=0;x<bw;x++){
          if(probe.compare())sm.check(adjusted[y*bw+x],resBlk[y*resStride+x]);
          resBlk[y*resStride+x]=Pel(adjusted[y*bw+x]);
        }
      }
'@)
$t=$t.Insert($i,@'
      ::filters::Probe probe;
      auto& sm=::filters::meters[::filters::Offset];
      std::vector<int> adjusted;
      int bw=compArea.width,bh=compArea.height;
      if(ctbOffset.typeIdc==SAO_TYPE_BO && cs.slice->clpRngs[compID].bd==10 && bw<=128 && bh<=128 && probe.take(sm)){
        std::vector<int16_t> data;
        for(int k=0;k<32;k++)data.push_back(int16_t(ctbOffset.offset[k]));
        ::filters::pack(data,srcBlk,srcStride,bw,bh);
        adjusted.resize(bw*bh);
        if(!::filters::run(::filters::Offset,data,bw,bh,1,adjusted))adjusted.clear();probe.finish();
      }
      if(adjusted.empty()||probe.compare()){::filters::CpuTime vkTimer(probe);

'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
