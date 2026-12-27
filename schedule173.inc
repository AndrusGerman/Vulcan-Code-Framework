    ::lotes173::Plan scheduled173;
    if(::lotes173::capacity && !jobs.empty() && bitDepth==10 && ::lotes173::remaining.load()){
      const auto j=jobs.back();
      if(j.doubleRes && j.previous && j.blockSize>=8 && j.blockSize<=32 && !(j.blockSize%8)){
        scheduled173.claim(j.orig->Y().width/j.blockSize,j.orig->Y().height/j.blockSize);
        if(scheduled173.count){
          scheduled173.done=std::async(std::launch::async,[this,j,bitDepth,&scheduled173]{
            const auto t=::lotes173::Clock::now();
            std::atomic_int unused(0);
            const bool ok=estimateLumaLn(unused,nullptr,*j.mvs,*j.orig,*j.buffer,j.refMargin,j.blockSize,
                j.previous,j.factor,j.doubleRes,0,bitDepth,&scheduled173,true);
            ::lotes173::producerNs+=::lotes173::ns(t);
            return ok;
          }).share();
        }
      }
    }
