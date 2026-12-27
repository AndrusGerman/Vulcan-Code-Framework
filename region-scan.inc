      // The field is speculative. Price on the actual reconstructed plane
      // before applying a bound. Only a row-major exact result is committed.
      if(::regional::active){
        const auto startCost=cStruct.uiBestSad;
        unsigned bits[768];
        for(unsigned i=0;i<cols;i++)
          bits[i]=m_pcRdCost->getBitsOfVectorHor(range.left+int(i)*spacing,cStruct.imvShift);
        int dx=0,dy=0,parentX=0,parentY=0;
        unsigned age=0;
        uint32_t verifiedSad=UINT32_MAX;
        bool hinted=false;
        if(::regional::device && cols*rows>=256 && org.width>=16){
          const auto pos=cu.lumaPos();
          if(::multi13::active){
            if(cStruct.stableFrame){
              hinted=::multi13::predict(cu.slice->poc,cStruct.stableFrame->getPOC(),
                pos.x,pos.y,int(org.width),int(org.height),dx,dy,verifiedSad);
              if(verifiedSad!=UINT32_MAX){
                auto* pic=cu.slice->pic;
                const auto o=pic->getFilteredOrigBuffer().valid()?pic->getFiltOrigBuf(COMP_Y):pic->getOrigBuf(COMP_Y);
                const auto f=cStruct.stableFrame->getRecoBuf(COMP_Y);
                if(m_cDistParam.subShift!=1||
                   cStruct.iRefStride!=f.stride||cStruct.piRefY!=f.buf+pos.y*f.stride+pos.x||
                   dx<range.left||dx>range.right||dy<range.top||dy>lastRow||
                   (dx-range.left)%spacing||(dy-range.top)%spacing)verifiedSad=UINT32_MAX;
                // VVenC copies or modifies the source CTU. Prove equality of
                // every sampled row before borrowing a reconstructed cost.
                if(verifiedSad!=UINT32_MAX)for(unsigned sy=0;sy<org.height;sy+=2)
                  if(std::memcmp(org.buf+sy*org.stride,o.buf+(pos.y+sy)*o.stride+pos.x,org.width*sizeof(Pel))){
                    verifiedSad=UINT32_MAX;break;
                  }
              }
            }
          }else if(::resident12::active){
            if(cStruct.stableFrame){
              const auto f=cStruct.stableFrame->getRecoBuf(COMP_Y);
              const auto o=cu.slice->pic->getOrigBuf(COMP_Y);
              hinted=::resident12::predict(cu.slice->poc,cStruct.stableFrame->getPOC(),
                pos.x+int(org.width)/2,pos.y+int(org.height)/2,
                {o.buf,int(o.stride),int(o.width),int(o.height)},
                {f.buf,int(f.stride),int(f.width),int(f.height)},dx,dy);
            }
          }else hinted=::field::project(cu.slice->poc,cu.slice->getRefPic(refPicList,iRefIdxPred)->poc,
            pos.x+int(org.width)/2,pos.y+int(org.height)/2,dx,dy,parentX,parentY,age);
          if(hinted)++::regional::hits;else ++::regional::misses;
        }
        thread_local ::bounds::Values limits;
        bool prune=false;
        const int sampleStep=1<<m_cDistParam.subShift;
        if(::bounds::enabled&&cols*rows>=512&&org.width>=32&&org.height>=16&&
           org.height%(2*sampleStep)==0&&org.width%2==0&&m_cDistParam.bitDepth<=10&&
           m_cDistParam.cur.stride==cStruct.iRefStride&&lastRow==range.bottom){
          ::bounds::Grid g{cStruct.piRefY+ptrdiff_t(range.top)*cStruct.iRefStride+range.left,
            int(cStruct.iRefStride),int(org.width),int(org.height),int(cols),int(rows),spacing,sampleStep,
            int(DISTORTION_PRECISION_ADJUSTMENT(m_cDistParam.bitDepth))};
          g.source(org.buf,org.stride);
          prune=::bounds::compute(g,limits);
        }
        bool live=true;
        ::regional::Pixels counted{},baseline{};
        unsigned skipped=0,lanes=0;
        struct Result {Distortion total,sad;int x,y;bool tighter;unsigned groups=0;bool exact=false;};
        auto evaluate=[&](bool seed,int px,int py,Distortion ideal){
          const bool primary=live;
          live=false;
          struct MeterScope { ~MeterScope(){::regional::meter=nullptr;} } scope;
          if(::regional::pixels && (primary||::bounds::verify))
            ::regional::meter=primary?&counted:&baseline;
          auto param=m_cDistParam;
          Result out{startCost,0,0,0,false};
          Distortion ceiling=std::min<Distortion>(startCost,ideal);
          const Pel* refs[4];
          Distortion sad[4],price[4];
          Distortion memo[4]{};
          int memoY=0;
          unsigned memoX=UINT32_MAX;
          if(seed&&verifiedSad!=UINT32_MAX){
            Distortion s=(verifiedSad<<1)>>DISTORTION_PRECISION_ADJUSTMENT(param.bitDepth);
            ceiling=std::min<Distortion>(ceiling,s+m_pcRdCost->getCostOfVectorWithPredictor(px,py,cStruct.imvShift));
            out.tighter=ceiling<startCost;
            ++::multi13::exact;
          }else if(seed){
            const int ix=std::clamp((px-range.left)/spacing,0,int(cols)-2);
            const int iy=std::clamp((py-range.top)/spacing,0,int(rows)-2);
            if(::multi13::active){
              memoX=std::min(unsigned(ix)/4,cols/4-1)*4;
              memoY=range.top+iy*spacing;
            }
            for(int k=0;k<4;k++){
              int x=range.left+(ix+(k&1))*spacing,y=range.top+(iy+(k>>1))*spacing;
              if(::multi13::active){x=range.left+int(memoX+k)*spacing;y=memoY;}
              refs[k]=cStruct.piRefY+ptrdiff_t(y)*cStruct.iRefStride+x;
              price[k]=m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift);
            }
            param.maximumDistortionForEarlyExit=MAX_DISTORTION;
            if(::regional::study)++out.groups;
            param.sadFourPositions(param,refs,sad);
            if(::multi13::active)std::copy_n(sad,4,memo);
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
              if(primary&&prune){
                const auto* bound=limits.data()+((y-range.top)/spacing)*cols+i;
                unsigned j=0;
                for(;j<n;j++){
                  const auto floor=uint64_t(bound[j])+price[j];
                  if(floor<out.total&&floor<=ceiling)break;
                }
                if(j==n){++skipped;lanes+=n;continue;}
              }
              param.maximumDistortionForEarlyExit=std::min(ceiling,out.total)-low;
              ::trace::sad(true);
              if(::regional::study)++out.groups;
              if(i==memoX&&y==memoY){
                std::copy_n(memo,4,sad);++::multi13::saved;
              }else param.sadFourPositions(param,refs,sad);
              for(unsigned k=0;k<n;k++){
                const auto cost=sad[k]+price[k];
                if(cost<=ceiling&&cost<out.total){
                  out.total=cost;out.sad=sad[k];out.x=range.left+int(i+k)*spacing;out.y=y;
                }
              }
            }
          }
          out.exact=out.tighter&&ceiling==out.total;
          return out;
        };
        thread_local unsigned sequence=0;
        thread_local uint64_t pass=0;
        if(pass!=::regional::epoch){pass=::regional::epoch;sequence=0;}
        if(hinted)++sequence;
        Result best{};
        if(::bounds::enabled||::regional::pixels||(::multi13::active&&!::multi13::audit&&!::multi13::shared15)||(::resident12::active&&!::resident12::audit)){
          best=evaluate(hinted,dx,dy,startCost);
          if(::regional::pixels)::regional::actual.add(counted);
          if(prune){::bounds::skip+=skipped;::bounds::skippedLanes+=lanes;}
          if(::bounds::verify){
            const auto ref=evaluate(hinted,dx,dy,startCost);
            ::regional::control.add(baseline);
            if(best.total!=ref.total||best.sad!=ref.sad||best.x!=ref.x||best.y!=ref.y)++::regional::pairedErrors;
          }
        }else if(hinted&&::regional::study&&(sequence%16)==1){
          // Rotate across the same reconstructed references, actual lambda,
          // original incumbent and unmodified distortion parameters.
          const int x[]={0,dx,parentX,0,cStruct.iBestX};
          const int y[]={0,dy,parentY,0,cStruct.iBestY};
          const unsigned rotate=(sequence/16)%5;
          Result r[5]{};
          uint64_t elapsed[5]{};
          for(unsigned i=0;i<5;i++){
            const unsigned j=(rotate+i)%5;
            auto t=::regional::Clock::now();
            r[j]=evaluate(j!=0,x[j],y[j],startCost);
            elapsed[j]=::regional::ns(t);
          }
          auto& group=::regional::trials[age==0?0:age<=3?1:2];
          for(unsigned j=0;j<5;j++){
            auto& v=group[j];
            v.time+=elapsed[j];++v.count;v.faster+=elapsed[j]<elapsed[0];
            v.tight+=r[j].tighter;v.exact+=r[j].exact;v.quartets+=r[j].groups;
            if(r[j].total!=r[0].total||r[j].sad!=r[0].sad||r[j].x!=r[0].x||r[j].y!=r[0].y)++::regional::pairedErrors;
          }
          // Optimistic lower bound on calls for this pruning rule. Never
          // commit this replay or compare its warm-cache timing.
          const auto oracle=evaluate(false,0,0,r[0].total);
          group[0].idealGroups+=oracle.groups;
          group[0].improvable+=r[0].total<startCost;
          if(oracle.total!=r[0].total||oracle.sad!=r[0].sad||oracle.x!=r[0].x||oracle.y!=r[0].y||oracle.groups>r[0].groups)
            ++::regional::pairedErrors;
          ::regional::plain+=elapsed[0];::regional::seeded+=elapsed[1];
          ++::regional::samples;
          if(elapsed[1]<elapsed[0])++::regional::wins;
          best=r[1];
        }else if(hinted&&(::regional::audit||(!::regional::study&&(sequence%64)==1))){
          const bool first=::regional::audit?(sequence&1)!=0:(sequence&64)!=0;
          auto t=::regional::Clock::now();
          const auto a=evaluate(first,dx,dy,startCost);
          auto mid=::regional::Clock::now();
          const auto b=evaluate(!first,dx,dy,startCost);
          auto tb=::regional::ns(mid),ta=std::chrono::duration_cast<std::chrono::nanoseconds>(mid-t).count();
          ::regional::plain+=first?tb:ta;
          ::regional::seeded+=first?ta:tb;
          ++::regional::samples;
          if((first?ta:tb)<(first?tb:ta))++::regional::wins;
          if(a.total!=b.total||a.sad!=b.sad||a.x!=b.x||a.y!=b.y)++::regional::pairedErrors;
          best=first?a:b;
        }else best=evaluate(hinted,dx,dy,startCost);
        if(best.tighter)++::regional::bound;
        if(best.total<startCost)
          xTZAcceptIfBetter(cStruct,TZCandidate{best.x,best.y,best.total-best.sad,unsigned(spacing),0},best.sad);
        return true;
      }
