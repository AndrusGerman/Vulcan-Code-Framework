  if(::multi13::active&&!cs.slice->isIntra()&&::multi13::claim(cs.slice->poc)){
    const auto src=cs.picture->getFilteredOrigBuffer().valid()?cs.picture->getFiltOrigBuf(COMP_Y):cs.picture->getOrigBuf(COMP_Y);
    ::multi13::Ref picks[32]{};
    int count=0;
    for(int l=0;l<2;l++)for(int k=0;k<cs.slice->numRefIdx[l]&&count<32;k++){
      const auto* pic=cs.slice->getRefPic(RefPicList(l),k);
      if(!pic||!pic->isReconstructed.load())continue;
      bool dup=false;
      for(int i=0;i<count;i++)if(picks[i].poc==pic->getPOC())dup=true;
      if(dup)continue;
      auto f=pic->getRecoBuf(COMP_Y);
      if(f.width==src.width&&f.height==src.height)
        picks[count++]={pic->getPOC(),{f.buf,int(f.stride),int(f.width),int(f.height)}};
    }
    ::multi13::schedule(cs.slice->poc,{src.buf,int(src.stride),int(src.width),int(src.height)},picks,count);
  }
