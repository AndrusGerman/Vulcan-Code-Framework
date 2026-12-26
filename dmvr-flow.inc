    // Bilinear planes are immutable throughout this pass. Launch the tail
    // before refining the first quarter of subunits in raster order.
    ::filters::Ticket packet;
    size_t nextGpu=0;
    const int nx=cu.lumaSize().width/dx, blocks=nx*(cu.lumaSize().height/dy);
    uint64_t centres[64];
    bool prepareTail=::filters::flow && ::coop::stage(2) && bd==10 && dx<=16 && dy<=16 &&
      distParam.subShift==1 && blocks>=16 && blocks<=64 && !::coop::local.exhausted;
    if(prepareTail){
      auto dp=distParam;
      for(int i=blocks/4;i<blocks;++i){
        const int offset=(i/nx)*dy*bilinearBufStride+(i%nx)*dx;
        dp.org.buf=biLinearPredL0+offset;
        dp.cur.buf=biLinearPredL1+offset;
        uint64_t initial=dp.distFunc(dp)>>1;
        initial-=initial>>2;
        centres[i]=initial;
        ::filters::Probe quota;
        if(initial<uint64_t(dx*dy))continue;
        if(!packet&&!::coop::claim(cu.slice->poc,true)){
          ::coop::local.exhausted=true;
          prepareTail=false;
          break;
        }
        if(!quota.take(::filters::meters[::filters::Dmvr]))continue;
        if(!packet)packet=std::make_shared<::filters::Packet>(::filters::Dmvr);
        std::vector<int16_t> input;
        input.reserve(2*(dx+4)*(dy+4)+2);
        for(auto ptr:{dp.org.buf,dp.cur.buf})
          ::filters::pack(input,ptr-2*bilinearBufStride-2,bilinearBufStride,dx+4,dy+4);
        input.push_back(int16_t(initial&65535));input.push_back(int16_t(initial>>16));
        packet->items.push_back({std::move(input),std::vector<int>(26),unsigned(dx),unsigned(dy),unsigned(i)});
      }
      if(packet){
        ::filters::send(packet);
        if(::coop::enabled&&!packet->done.load()&&::coop::help(true))++::coop::lead;
      }
    }
