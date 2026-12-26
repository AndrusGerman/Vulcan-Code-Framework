#include "multi-feed.inc"
  if(::regional::device&&!::multi13::active)::field::bind(cs.slice->poc);
  else if(::field::enabled){
    int poc=cs.slice->poc;
    if((!::coop::adaptive||!::coop::budget||poc%4==0)&&!cs.slice->isIntra() && !(ctuRsAddr%64) && ::field::wanted(poc)){
      auto src=cs.picture->getOrigBuf(COMP_Y);
      ::field::Plane refs[4];
      unsigned n=0;
      const unsigned cap=::field::planner?((poc%8)==0?2u:1u) : ::field::budget.load(std::memory_order_relaxed);
      for(unsigned pass=0;pass<2;pass++)for(int l=0;l<2&&n<cap;++l){
        for(int k=0;k<cs.slice->numRefIdx[l];k++){
          auto* pic=cs.slice->getRefPic(RefPicList(l),k);
          if(!pic||!pic->isReconstructed.load())continue;
          bool duplicate=false;
          for(unsigned j=0;j<n;j++)duplicate|=refs[j].poc==pic->poc;
          if(duplicate)continue;
          auto buf=pic->getRecoBuf(COMP_Y);
          if(buf.width!=src.width||buf.height!=src.height)continue;
          refs[n++]={buf.buf,buf.stride,pic->poc};
          if(::field::planner&&n==1){
            auto cb=pic->getRecoBuf(COMP_Cb),cr=pic->getRecoBuf(COMP_Cr);
            refs[0].cb=cb.buf;refs[0].cr=cr.buf;refs[0].chromaStride=cb.stride;
          }
          break;
        }
      }
      if(n){
        ::field::Plane orig{src.buf,src.stride,poc};
        if(::field::planner){
          auto cb=cs.picture->getOrigBuf(COMP_Cb),cr=cs.picture->getOrigBuf(COMP_Cr);
          orig.cb=cb.buf;orig.cr=cr.buf;orig.chromaStride=cb.stride;
        }
        ::field::submit(src.width,src.height,orig,refs,n);
      }
    }
    ::field::bind(poc);
  }
