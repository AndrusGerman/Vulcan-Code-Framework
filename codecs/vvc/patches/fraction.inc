      std::vector<int> filtered;
      ::filters::Probe probe;
      auto& fracMeter=::filters::meters[::filters::Fraction];
      if(c==0 && numRefs>0 && blkSizeX<=32 && h<=32 && blkSizeX%2==0 && width%blkSizeX==0 &&
         m_encCfg->m_internalBitDepth[CH_L]==10 && size_t(width)*h*numRefs<=(3u<<18) && probe.take(fracMeter)){
        int taps=m_lowResFltApply?4:6,margin=taps/2-1;
        std::vector<int16_t> packed{int16_t(taps)};
        ::filters::Planes planes;
        bool whole=::filters::resident && numRefs<=8 && uint64_t(width)*height*numRefs*2<=(127u<<20);
        if(whole){
          planes.w=width;planes.h=height;planes.count=numRefs;
          planes.generation=srcFrameInfo.front().vkGeneration;
          for(int r=0;r<numRefs;r++){
            auto& b=srcFrameInfo[r].picBuffer.bufs[compID];
            if(int(b.width)!=width||int(b.height)!=height){whole=false;break;}
            planes.data[r]=b.buf;planes.stride[r]=b.stride;
          }
        }
        if(whole)packed={int16_t(-taps),int16_t(width),int16_t(height)};
        packed.reserve(1+size_t(width/blkSizeX)*numRefs*(2*taps+(blkSizeX+taps-1)*(h+taps-1)));
        for(int x=0;x<width;x+=blkSizeX)for(int r=0;r<numRefs;r++){
          auto& mv2=srcFrameInfo[r].mvs.get(x/blkSizeX,yBlkAddr);
          for(int phase:{mv2.x&15,mv2.y&15}){
            auto* f=m_lowResFltApply?m_interpolationFilter4[phase]:m_interpolationFilter8[phase]+1;
            packed.insert(packed.end(),f,f+taps);
          }
          if(whole){
            packed.push_back(int16_t(r));
            packed.push_back(int16_t(x+(mv2.x>>4)-margin));
            packed.push_back(int16_t(by+(mv2.y>>4)-margin));
            continue;
          }
          ptrdiff_t stride=0;
          auto* p=getRefBlock(srcFrameInfo[r].picBuffer.bufs[compID],refMargin,x+(mv2.x>>4),by+(mv2.y>>4),blkSizeX,h,stride);
          ::filters::pack(packed,p-margin*(stride+1),stride,blkSizeX+taps-1,h+taps-1);
        }
        filtered.resize(size_t(width)*h*numRefs/2);
        if(!::filters::run(::filters::Fraction,packed,blkSizeX,h,(width/blkSizeX)*numRefs,filtered,whole?&planes:nullptr))filtered.clear();
        probe.finish();
      }
