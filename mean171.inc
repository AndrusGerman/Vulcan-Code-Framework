// Only collapse a whole CU when all subunits request identical unweighted
// prediction without optical flow, padding, clipping or fractional samples.
  const auto average171=[&](bool check){
    if(!::multi13::balance || cu.BcwIdx!=BCW_DEFAULT || cu.chromaFormat!=CHROMA_420)return false;
    int shift=cu.mccNoChroma()?mvShift:mvShiftC;
    if((mergeMv[0].hor|mergeMv[0].ver|mergeMv[1].hor|mergeMv[1].ver)&((1<<shift)-1))return false;
    const int w=cu.lwidth(),h=cu.lheight();
    for(int k=0;k<2;k++){
      const int left=puPos.x+(mergeMv[k].hor>>mvShift),top=puPos.y+(mergeMv[k].ver>>mvShift);
      if(left<0||top<0||left+w>cu.cs->pcv->lumaWidth||top+h>cu.cs->pcv->lumaHeight)return false;
    }
    const int count=(w/dx)*(h/dy);
    for(int t=0;t<count;t++)if(bioAppliedType[t]||cu.mvdL0SubPu[t]!=Mv(0,0))return false;
    const Picture* ref0=cu.slice->getRefPic(L0,cu.refIdx[L0]);
    const Picture* ref1=cu.slice->getRefPic(L1,cu.refIdx[L1]);
    unsigned pixels=0;
    for(int j=cu.mccNoLuma()?1:0;j<(cu.mccNoChroma()?1:3);j++){
      const auto comp=ComponentID(j);
      const int s=j==0?0:1;
      const int pitch0=ref0->getRecoBufStride(comp),pitch1=ref1->getRecoBufStride(comp);
      const int x=puPos.x>>s,y=puPos.y>>s;
      const int bits=mvShift+s;
      const auto* a=ref0->getRecoBufPtr(comp)+(y+(mergeMv[0].ver>>bits))*pitch0+x+(mergeMv[0].hor>>bits);
      const auto* b=ref1->getRecoBufPtr(comp)+(y+(mergeMv[1].ver>>bits))*pitch1+x+(mergeMv[1].hor>>bits);
      auto& dest=pcYuvDst.bufs[j];
      if(!::mean171::apply(a,pitch0,b,pitch1,dest.buf,dest.stride,w>>s,h>>s,check))
        THROW("DMVR average mismatch");
      pixels+=(w>>s)*(h>>s);
    }
    ::multi13::averagePixels.fetch_add(pixels,std::memory_order_relaxed);
    return true;
  };
  if(!::multi13::audit17 && average171(false))return;
