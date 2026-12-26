      // The field is speculative. Price on the actual reconstructed plane
      // before applying a bound. Only a row-major exact result is committed.
      if(::regional::active){
        const auto startCost=cStruct.uiBestSad;
        unsigned bits[768];
        for(unsigned i=0;i<cols;i++)
          bits[i]=m_pcRdCost->getBitsOfVectorHor(range.left+int(i)*spacing,cStruct.imvShift);
        int dx=0,dy=0;
        bool hinted=false;
        if(::regional::device && cols*rows>=256 && org.width>=16){
          const auto pos=cu.lumaPos();
          hinted=::field::project(cu.slice->poc,cu.slice->getRefPic(refPicList,iRefIdxPred)->poc,
            pos.x+int(org.width)/2,pos.y+int(org.height)/2,dx,dy);
          if(hinted)++::regional::hits;else ++::regional::misses;
        }
        struct Result {Distortion total,sad;int x,y;bool tighter;};
        auto evaluate=[&](bool seed){
          auto param=m_cDistParam;
          Result out{startCost,0,0,0,false};
          Distortion ceiling=startCost;
          const Pel* refs[4];
          Distortion sad[4],price[4];
          if(seed){
            const int ix=std::clamp((dx-range.left)/spacing,0,int(cols)-2);
            const int iy=std::clamp((dy-range.top)/spacing,0,int(rows)-2);
            for(int k=0;k<4;k++){
              int x=range.left+(ix+(k&1))*spacing,y=range.top+(iy+(k>>1))*spacing;
              refs[k]=cStruct.piRefY+ptrdiff_t(y)*cStruct.iRefStride+x;
              price[k]=m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift);
            }
            param.maximumDistortionForEarlyExit=MAX_DISTORTION;
            param.sadFourPositions(param,refs,sad);
            for(int k=0;k<4;k++)ceiling=std::min(ceiling,sad[k]+price[k]);
            out.tighter=ceiling<startCost;
          }
          param.maximumDistortionForEarlyExit=ceiling;
          for(int y=range.top;y<=lastRow&&out.total;y+=spacing){
            const auto yb=m_pcRdCost->getBitsOfVectorVer(y,cStruct.imvShift);
            const Pel* row=cStruct.piRefY+ptrdiff_t(y)*cStruct.iRefStride+range.left;
            for(unsigned i=0;i<cols;i+=4){
              const unsigned n=std::min(4u,cols-i);
              const Pel* p=row+i*spacing;
              Distortion low=MAX_DISTORTION;
              for(unsigned k=0;k<4;k++){
                const unsigned j=k<n?k:0;
                refs[k]=p+j*spacing;
                price[k]=m_pcRdCost->getCost(bits[i+j]+yb);
                low=std::min(low,price[k]);
              }
              if(low>=out.total||low>ceiling)continue;
              param.maximumDistortionForEarlyExit=std::min(ceiling,out.total)-low;
              ::trace::sad(true);
              param.sadFourPositions(param,refs,sad);
              for(unsigned k=0;k<n;k++){
                const auto cost=sad[k]+price[k];
                if(cost<=ceiling&&cost<out.total){
                  out.total=cost;out.sad=sad[k];out.x=range.left+int(i+k)*spacing;out.y=y;
                }
              }
            }
          }
          return out;
        };
        thread_local unsigned sequence=0;
        Result best{};
        if(hinted&&(::regional::audit||(++sequence%64)==1)){
          const bool first=(sequence&64)!=0;
          auto t=::regional::Clock::now();
          const auto a=evaluate(first);
          auto mid=::regional::Clock::now();
          const auto b=evaluate(!first);
          auto tb=::regional::ns(mid),ta=std::chrono::duration_cast<std::chrono::nanoseconds>(mid-t).count();
          ::regional::plain+=first?tb:ta;
          ::regional::seeded+=first?ta:tb;
          ++::regional::samples;
          if((first?ta:tb)<(first?tb:ta))++::regional::wins;
          if(a.total!=b.total||a.sad!=b.sad||a.x!=b.x||a.y!=b.y)++::regional::pairedErrors;
          best=first?a:b;
        }else best=evaluate(hinted);
        if(best.tighter)++::regional::bound;
        if(best.total<startCost)
          xTZAcceptIfBetter(cStruct,TZCandidate{best.x,best.y,best.total-best.sad,unsigned(spacing),0},best.sad);
        return true;
      }
