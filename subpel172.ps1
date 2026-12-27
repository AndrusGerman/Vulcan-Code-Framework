# Applied after hot171.ps1 to a fresh VVenC extraction.
function Get-Source172($path){
    return '#include "subpel172.hpp"'+"`n"+(Get-Content $path -Raw).Replace("`r`n","`n")
}
$path='src/source/Lib/CommonLib/InterPrediction.cpp'
$code=Get-Source172 $path
# The SIMD fallback works directly on the five rows. The center has
# rank zero and raster indices have ranks 1..25, preserving strict ties.
$code=Set-HotHook $code 'if( minCost < ( dx * dy ) )' @'
if(::subpel172::active && !::subpel172::audit && !::filters::flow && !::filters::audit &&
           minCost>=uint64_t(dx*dy) && bd==10 && dx<=16 && dy<=16 && mvShift==4 &&
           ::filters::meters[::filters::Dmvr].issued.load(std::memory_order_relaxed)>=::filters::meters[::filters::Dmvr].limit){
          sadArray[12]=minCost;
          for(int row=0;row<5;++row){
            const int off=(row-2)*bilinearBufStride-2;
            distParam.org.buf=addrL0+off;
            distParam.cur.buf=addrL1-off;
            distParam.dmvrSadX5(distParam,sadArray+row*5,row!=2);
          }
          uint32_t key=uint32_t(minCost)<<5;
          for(int i=0;i<25;++i)key=std::min(key,(uint32_t(sadArray[i])<<5)+uint32_t(i+1));
          int best=(key&31)?int(key&31)-1:12;
          minCost=key>>5;
          int x16=(best%5-2)*16,y16=(best/5-2)*16;
          auto& stats172=::subpel172::local();
          ++stats172.dmvr;
          if(std::abs(x16)<32 && std::abs(y16)<32){
            const auto* s=sadArray+best;
            x16+=::subpel172::axis(int(s[-1]),int(s[0]),int(s[1]));
            y16+=::subpel172::axis(int(s[-5]),int(s[0]),int(s[5]));
            ++stats172.interior;
          }
          cu.mvdL0SubPu[num]=Mv(x16,y16);
        }
        else if( minCost < ( dx * dy ) )
'@
$code=Set-HotHook $code 'std::vector<int>(26)' 'std::vector<int>(::filters::audit?28:4)'
$code=Set-HotHook $code 'packet->items.push_back({std::move(input),std::vector<int>(::filters::audit?28:4)' @'
input.push_back(int16_t(::filters::audit));
        packet->items.push_back({std::move(input),std::vector<int>(::filters::audit?28:4)
'@
$code=Set-HotHook $code 'const int best=costsVk[25];' 'const int best=costsVk[costsVk.size()-3];'
$code=Set-HotHook $code 'minCost=costsVk[best];' 'minCost=costsVk[costsVk.size()==4?0:best];'
$code=Set-HotHook $code 'costsVk.resize(26)' 'input.push_back(int16_t(probe.compare())); costsVk.resize(probe.compare()?28:4)'
$code=Set-HotHook $code '!::filters::flow && !::filters::meters[::filters::Dmvr].limit &&' '!::filters::flow &&'
$code=Set-HotHook $code 'for(int i=0;i<25;i++)sadArray[i]=costsVk[i];' '// The shader also returns both fractional offsets.'
$code=Set-HotHook $code 'xDMVRSubPixelErrorSurface( totalDeltaMV, deltaMV, pSADsArray );' @'
if(!costsVk.empty() || (::subpel172::active && bd==10 && dx<=16 && dy<=16 && mvShift==4)){
            const bool inside=std::abs(deltaMV[0])<2 && std::abs(deltaMV[1])<2;
            if(::subpel172::active){
              auto& c=::subpel172::local(); ++c.dmvr; c.interior+=inside;
            }
            int16_t ref[2]={totalDeltaMV[0],totalDeltaMV[1]};
            if(!costsVk.empty()){
              totalDeltaMV[0]+=costsVk[costsVk.size()-2];
              totalDeltaMV[1]+=costsVk.back();
            }else if(inside){
              const auto* s=pSADsArray;
              totalDeltaMV[0]+=::subpel172::axis(int(s[-1]),int(s[0]),int(s[1]));
              totalDeltaMV[1]+=::subpel172::axis(int(s[-5]),int(s[0]),int(s[5]));
            }
            if(::subpel172::audit || (!costsVk.empty() && probe.compare())){
              xDMVRSubPixelErrorSurface(ref,deltaMV,pSADsArray);
              if(!costsVk.empty()){
                dm.check(totalDeltaMV[0],ref[0]);
                dm.check(totalDeltaMV[1],ref[1]);
              }
              if(ref[0]!=totalDeltaMV[0] || ref[1]!=totalDeltaMV[1])THROW("DMVR fractional mismatch");
            }
          }else xDMVRSubPixelErrorSurface( totalDeltaMV, deltaMV, pSADsArray );
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)

$path='src/source/Lib/CommonLib/MCTF.cpp'
$code=Get-Source172 $path
$code=Set-HotHook $code 'static constexpr int MAX_VECTORS = 48;' @'
if(::subpel172::active && best.error==0){
    ++::subpel172::local().zero;
    if(!::subpel172::audit)return; // nonnegative SSE, first minimum wins
  }
  static constexpr int MAX_VECTORS = 48;
'@
$code=Set-HotHook $code 'data.reserve(2+w*h+num*(2*taps+(w+taps-1)*(h+taps-1)));' @'
const int left=x+((center.x-range)>>4), top=y+((center.y-range)>>4);
    const int rw=w+((center.x+range)>>4)+x-left,rh=h+((center.y+range)>>4)+y-top;
    const int pitch=rw+taps-1;
    const bool sharedRef=refBlockInBorder(buffer.Y(),refMargin,left,top,rw,rh);
    if(sharedRef){
      data[0]=-taps;
      data.reserve(3+w*h+num*(2*taps+1)+pitch*(rh+taps-1));
    }else data.reserve(2+w*h+num*(2*taps+(w+taps-1)*(h+taps-1)));
'@
$code=Set-HotHook $code 'for(int i=0;i<num;i++){
      for(int phase:{dx[i]&15,dy[i]&15}){' @'
if(sharedRef)data.push_back(int16_t(pitch));
    for(int i=0;i<num;i++){
      for(int phase:{dx[i]&15,dy[i]&15}){
'@
$code=Set-HotHook $code 'ptrdiff_t stride=0;
      auto p=getRefBlock(buffer.Y(),refMargin,x+(dx[i]>>4),y+(dy[i]>>4),w,h,stride);' @'
if(sharedRef){
        data.push_back(int16_t((x+(dx[i]>>4)-left)+(y+(dy[i]>>4)-top)*pitch));
        continue;
      }
      ptrdiff_t stride=0;
      auto p=getRefBlock(buffer.Y(),refMargin,x+(dx[i]>>4),y+(dy[i]>>4),w,h,stride);
'@
$code=Set-HotHook $code 'std::vector<int> costs(num);' @'
if(sharedRef){
      auto ref=buffer.Y();
      ::filters::pack(data,ref.buf+(top-margin)*ref.stride+left-margin,ref.stride,pitch,rh+taps-1);
      if(::subpel172::active)::subpel172::local().savedMctf+=2*(2+w*h+num*(2*taps+(w+taps-1)*(h+taps-1))-data.size());
    }
    std::vector<int> costs(num);
'@
# The dominant 3x3 pattern needs three fixed columns. Replay costs by
# raster position after the SIMD pass. The filter cache is shared across
# refinements, just as in the generic loop.
$code=Set-HotHook $code 'static constexpr int MAX_COLUMN  = 4;' @'
const int width172=std::min<int>(bs,orig.Y().width-x)&~7;
  auto& meter172=::filters::meters[::filters::Subpel];
  if(::subpel172::active && m_lowResFltSearch && width172>=16 && !(width172&15) &&
      range==step && range>0 && range<=6 && meter172.issued.load(std::memory_order_relaxed)>=meter172.limit){
    const int height172=std::min<int>(bs,orig.Y().height-y)&~7;
    const auto source=orig.Y();
    const int top=(center.y-step)>>4,bottom=(center.y+step)>>4;
    const int16_t* fy[3]={m_interpolationFilter4[(center.y-step)&15],
      m_interpolationFilter4[center.y&15],m_interpolationFilter4[(center.y+step)&15]};
    const int16_t* pair[2]={fy[0],fy[2]};
    int off[3]={0,(center.y>>4)-top,bottom-top},outer[2]={0,bottom-top};
    int scores[9]={};
    auto& count172=::subpel172::local();
    for(int col=0;col<3;++col){
      const int vx=center.x+(col-1)*step;
      if((vx&15)==0){
        for(int r=0;r<3;++r)if(r!=1||col!=1)
          scores[3*r+col]=motionErrorLuma(orig,buffer,refMargin,x,y,vx,center.y+(r-1)*step,bs,best.error);
        continue;
      }
      const Pel* f=columns.find(vx,top,bottom,width172);
      if(!f){
        auto* rows=columns.add(vx,top,bottom);
        ptrdiff_t pitch=0;
        auto* p=getRefBlock(buffer.Y(),refMargin,x+(vx>>4),y+top,width172,height172+bottom-top,pitch);
        m_filterColumn4(p,pitch,width172,height172+3+bottom-top,m_interpolationFilter4[vx&15],m_encCfg->m_internalBitDepth[CH_L],rows);
        f=rows;
      }
      int out[4];
      m_motionErrorLumaFracColumn(source.buf+x+y*source.stride,source.stride,f,width172,height172,
        col==1?2:3,col==1?pair:fy,col==1?outer:off,m_encCfg->m_internalBitDepth[CH_L],out);
      scores[col]=out[0];
      if(col!=1)scores[3+col]=out[1];
      scores[6+col]=out[col==1?1:2];
      ++count172.grid;
    }
    MotionVector check172; check172.set(best.x,best.y,best.error);
    for(int i=0;i<9;++i)if(i!=4){
      const int vx=center.x+(i%3-1)*step,vy=center.y+(i/3-1)*step;
      if(::subpel172::audit){
        const int v=motionErrorLuma(orig,buffer,refMargin,x,y,vx,vy,bs,MAX_INT);
        if(v<check172.error)check172.set(vx,vy,v);
      }
      if(scores[i]<best.error)best.set(vx,vy,scores[i]);
    }
    if(::subpel172::audit && (best.x!=check172.x || best.y!=check172.y || best.error!=check172.error))
      THROW("MCTF lattice mismatch");
    return;
  }
  static constexpr int MAX_COLUMN  = 4;
'@
$code=Set-HotHook $code 'testIntegerLattice( orig, buffer, refMargin, blockX, blockY, blockSize, centerX, centerY, range, d, prevBest, best );' @'
if(!::subpel172::active || best.error!=0)
      testIntegerLattice( orig, buffer, refMargin, blockX, blockY, blockSize, centerX, centerY, range, d, prevBest, best );
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)

$path='src/source/Lib/CommonLib/TrQuant.cpp'
$code=Get-Source172 $path
$code=Set-HotHook $code 'for(int type:{trTypeHor,trTypeVer}){' @'
const bool same=trTypeHor==trTypeVer;
      data.reserve((same?2:3)*width*height+4);
      data.push_back(same?1:0);
      if(::subpel172::active){ auto& c=::subpel172::local(); ++c.transforms; c.savedTr+=2*((same?width*height:0)-1); }
      for(int type:{trTypeHor,trTypeVer}){
'@
$code=Set-HotHook $code 'if(width==32)appendMatrix(g_trCoreDCT2P32,g_trCoreDST7P32,g_trCoreDCT8P32);' @'
if(width==32)appendMatrix(g_trCoreDCT2P32,g_trCoreDST7P32,g_trCoreDCT8P32);
        if(same)break;
'@
$code=Set-HotHook $code 'TCoeff *block = m_blk;
  TCoeff *tmp   = m_tmp;
  if (width > 1 && height > 1)   // 2-D transform' @'
TCoeff *block = m_blk;
  TCoeff *tmp   = m_tmp;
  // With no secondary transform, scan position 0 is DC. The first
  // basis vector of DCT-II is constant 64 at every supported size.
  const bool dc172=::subpel172::active && width>1 && height>1 && !tu.cu->lfnstIdx &&
    tu.lastPos[compID]==0 && trTypeHor==DCT2 && trTypeVer==DCT2 &&
    bitDepth==10 && maxLog2TrDynamicRange==15 && TRANSFORM_MATRIX_SHIFT==6;
  Pel value172=0;
  if(dc172){
    ++::subpel172::local().dc;
    const int first=std::clamp((int(pCoeff.buf[0])*64+64)>>7,int(clipMinimum),int(clipMaximum));
    value172=Pel(std::clamp((first*64+512)>>10,int(clipMinimum),int(clipMaximum)));
    if(!::subpel172::audit){
      for(int y=0;y<height;++y)std::fill_n(pResidual.buf+y*pResidual.stride,width,value172);
      return;
    }
  }
  if (width > 1 && height > 1)   // 2-D transform
'@
$code=Set-HotHook $code 'g_tCoeffOps.cpyResi8( block, pResidual.buf, pResidual.stride, width, height );
  }
#endif //ENABLE_SIMD_TRAFO' @'
g_tCoeffOps.cpyResi8( block, pResidual.buf, pResidual.stride, width, height );
  }
#endif //ENABLE_SIMD_TRAFO
  if(dc172)for(int y=0;y<height;++y)for(int x=0;x<width;++x)
    if(pResidual.buf[y*pResidual.stride+x]!=value172)THROW("Inverse DC mismatch");
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)
