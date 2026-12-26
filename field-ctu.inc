  if(::field::enabled){
    int poc=cs.slice->poc;
    if(!cs.slice->isIntra() && !(ctuRsAddr%64) && ::field::wanted(poc)){
      auto src=cs.picture->getOrigBuf(COMP_Y);
      ::field::Plane refs[2];
      unsigned n=0;
      for(int l=0;l<2;++l){
        for(int k=0;k<cs.slice->numRefIdx[l];k++){
          auto* pic=cs.slice->getRefPic(RefPicList(l),k);
          if(!pic||!pic->isReconstructed.load()||(n&&refs[0].poc==pic->poc))continue;
          auto buf=pic->getRecoBuf(COMP_Y);
          if(buf.width!=src.width||buf.height!=src.height)continue;
          refs[n++]={buf.buf,buf.stride,pic->poc};break;
        }
      }
      if(n)::field::submit(src.width,src.height,{src.buf,src.stride,poc},refs,n);
    }
    ::field::bind(poc);
  }
