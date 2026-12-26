  if (!jobs.empty() && bitDepth<=10 && ::trace::vkdata.enabled) {
    const auto& first=jobs.front();
    auto y=first.orig->Y();
    const uint32_t w=y.width, h=y.height, bs=first.blockSize;
    bool ok=w>=8 && h>=8 && bs>=8 && bs<=32 && bs%8==0;
    std::vector<motionvk::Plane> planes{{y.buf,y.stride}};
    for (auto& j:jobs) {
      auto ref=j.buffer->Y();
      ok=ok && !j.previous && !j.doubleRes && j.orig==first.orig &&
         j.blockSize==int(bs) && ref.width==w && ref.height==h;
      planes.push_back({ref.buf,ref.stride});
    }
    if(ok){
      VV_TRACE(P_GPU_HOST);
      const uint32_t nx=(w-8)/bs+1,ny=(h-8)/bs+1,step=m_searchPttrn==2?2:1;
      std::vector<motionvk::Match> results;
      if(motionvk::search(planes,{w,h,bs,step},nx,ny,results)){
        size_t k=0;
        for(auto& j:jobs)for(uint32_t by=0;by<ny;by++)for(uint32_t bx=0;bx<nx;bx++){
          auto m=results[k++];
          int side=16/int(step)+1;
          int dx=int(m.index%side)*int(step)-8,dy=int(m.index/side)*int(step)-8;
          j.mvs->get(bx,by).set(dx*m_motionVectorFactor,dy*m_motionVectorFactor,int(m.cost));
        }
        return;
      }
    }
  }
