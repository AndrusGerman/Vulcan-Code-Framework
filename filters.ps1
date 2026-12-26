$m='src/source/Lib/CommonLib/MCTF.cpp'
$t=Get-Content $m -Raw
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
            const int* predicted=filtered.data()+(xBlkAddr*numRefs+i)*w*h;
            for(int q=0;q<w*h;++q){
              if(::filters::audit)fracMeter.check(predicted[q],dst[q]);
              dst[q]=Pel(predicted[q]);
            }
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
