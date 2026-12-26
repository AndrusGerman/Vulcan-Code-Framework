$h='src/source/Lib/CommonLib/MCTF.h'
$z=Get-Content $h -Raw
if(!$z.Contains('  TemporalFilterSourcePicInfo()')){throw 'reference layout'}
Set-Content $h ($z.Replace('  TemporalFilterSourcePicInfo()', "  uint64_t vkGeneration=0;`n  TemporalFilterSourcePicInfo()"))
$m='src/source/Lib/CommonLib/MCTF.cpp'
$t=Get-Content $m -Raw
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
            if(::filters::audit){
              unsigned bad=0;
              for(int q=0;q<w*h;q++)bad+=((predicted[q/2]>>((q%2)*16))&1023)!=dst[q];
              fracMeter.checked+=w*h;fracMeter.errors+=bad;
            }
            std::memcpy(dst,predicted,w*h*sizeof(Pel));
          }

'@)
$t=$t.Insert($i,"          if(filtered.empty()||::filters::audit){`n")
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/CommonLib/InterPrediction.cpp'
$t=Get-Content $m -Raw
$j=$t.IndexOf('          for( int ver = -2; ver <= 2; ver++ )',$t.IndexOf('void DMVR::xProcessDMVR('))
if($j -lt 0){throw 'dmvr'}
$t=$t.Insert($j,@'
          std::vector<int> costsVk;
          auto& dm=::filters::meters[::filters::Dmvr];
          if(bd==10 && dx<=16 && dy<=16 && distParam.subShift==1 && dm.take()){
            std::vector<int16_t> input;
            for(const auto* ptr:{addrL0,addrL1})
              ::filters::pack(input,ptr-2*bilinearBufStride-2,bilinearBufStride,dx+4,dy+4);
            costsVk.resize(25);
            if(!::filters::run(::filters::Dmvr,input,dx,dy,1,costsVk))costsVk.clear();
          }

'@)
$needle='            distParam.dmvrSadX5( distParam, pSADsArray, ver != 0 );'
if(!$t.Contains($needle)){throw 'dmvr sad'}
$t=$t.Replace($needle,@'
            if(costsVk.empty()||::filters::audit)distParam.dmvrSadX5(distParam,pSADsArray,ver!=0);
            if(!costsVk.empty())for(int col=0;col<5;++col){
              if(ver==0 && col==2)continue;
              int v=costsVk[(ver+2)*5+col];
              if(::filters::audit)dm.check(v,int(pSADsArray[col]));
              pSADsArray[col]=v;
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
    if(!coeffVk.empty())for(int q=0;q<64;q++){
      if(::filters::audit)tmeter.check(coeffVk[q],dstCoeff.buf[q]);
      dstCoeff.buf[q]=coeffVk[q];
    }

'@)
$t=$t.Insert($j,@'
    std::vector<int> coeffVk;
    auto& tmeter=::filters::meters[::filters::Transform];
    if(width==8 && height==8 && !skipWidth && !skipHeight && bitDepth==10 &&
       shift_1st>0 && shift_2nd>0 && trTypeHor>=0 && trTypeHor<=2 && trTypeVer>=0 && trTypeVer<=2 && tmeter.take()){
      std::vector<int16_t> data;
      ::filters::pack(data,resiBuf,resiStride,8,8);
      for(int type:{trTypeHor,trTypeVer}){
        const auto& mat=type==DCT2?g_trCoreDCT2P8[TRANSFORM_FORWARD]:
                       type==DST7?g_trCoreDST7P8[TRANSFORM_FORWARD]:g_trCoreDCT8P8[TRANSFORM_FORWARD];
        for(int k=0;k<8;k++)for(int j=0;j<8;j++)data.push_back(int16_t(mat[k][j]));
      }
      coeffVk.resize(64);
      if(!::filters::run(::filters::Transform,data,shift_1st,shift_2nd,1,coeffVk))coeffVk.clear();
    }
    if(coeffVk.empty()||::filters::audit){

'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
$m='src/source/Lib/EncoderLib/EncSampleAdaptiveOffset.cpp'
$t=Get-Content $m -Raw
$needle='        calcSaoStatisticsBo(width,endX,endY,srcLine,orgLine,srcStride,orgStride,channelBitDepth,count,diff);'
if(!$t.Contains($needle)){throw 'SAO layout'}
$t=$t.Replace($needle,@'
        auto& sm=::filters::meters[::filters::Sao];
        bool used=false;
        if(channelBitDepth==10 && endX>0 && endY>0 && endX<=128 && endY<=128 && sm.take()){
          std::vector<int16_t> input;
          ::filters::pack(input,srcLine,srcStride,endX,endY);
          ::filters::pack(input,orgLine,orgStride,endX,endY);
          std::vector<int> bands(64);
          used=::filters::run(::filters::Sao,input,endX,endY,1,bands);
          if(used){
            if(::filters::audit){
              int64_t cnt[32]{},delta[32]{};
              calcSaoStatisticsBo(width,endX,endY,srcLine,orgLine,srcStride,orgStride,channelBitDepth,cnt,delta);
              for(int k=0;k<32;k++){sm.check(bands[k],int(cnt[k]));sm.check(bands[32+k],int(delta[k]));}
            }
            for(int k=0;k<32;k++){count[k]+=bands[k];diff[k]+=bands[32+k];}
          }
        }
        if(!used)calcSaoStatisticsBo(width,endX,endY,srcLine,orgLine,srcStride,orgStride,channelBitDepth,count,diff);
'@)
Set-Content $m ('#include "filters.hpp"'+"`n"+$t)
