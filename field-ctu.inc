  if(::field::enabled){
    int poc=cs.slice->poc;
    if(!cs.slice->isIntra() && !(ctuRsAddr%64) && ::field::wanted(poc)){
      auto src=cs.picture->getOrigBuf(COMP_Y);
      ::field::Plane refs[4];
      unsigned n=0;
      const unsigned cap=::field::budget.load(std::memory_order_relaxed);
      for(unsigned pass=0;pass<2;pass++)for(int l=0;l<2&&n<cap;++l){
        for(int k=0;k<cs.slice->numRefIdx[l];k++){
          auto* pic=cs.slice->getRefPic(RefPicList(l),k);
          if(!pic||!pic->isReconstructed.load())continue;
          bool duplicate=false;
          for(unsigned j=0;j<n;j++)duplicate|=refs[j].poc==pic->poc;
          if(duplicate)continue;
          auto buf=pic->getRecoBuf(COMP_Y);
          if(buf.width!=src.width||buf.height!=src.height)continue;
          refs[n++]={buf.buf,buf.stride,pic->poc};break;
        }
      }
      if(n)::field::submit(src.width,src.height,{src.buf,src.stride,poc},refs,n);
    }
    ::field::bind(poc);
  }
