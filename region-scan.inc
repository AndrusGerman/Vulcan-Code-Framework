      // The field is speculative. Price on the actual reconstructed plane
      // before applying a bound. Only a row-major exact result is committed.
      if(::regional::active){
        const auto startCost=cStruct.uiBestSad;
        unsigned bits[768];
        for(unsigned i=0;i<cols;i++)
          bits[i]=m_pcRdCost->getBitsOfVectorHor(range.left+int(i)*spacing,cStruct.imvShift);
        int dx=0,dy=0,parentX=0,parentY=0;
        unsigned age=0;
        bool hinted=false;
        if(::regional::device && cols*rows>=256 && org.width>=16){
          const auto pos=cu.lumaPos();
          hinted=::field::project(cu.slice->poc,cu.slice->getRefPic(refPicList,iRefIdxPred)->poc,
            pos.x+int(org.width)/2,pos.y+int(org.height)/2,dx,dy,parentX,parentY,age);
          if(hinted)++::regional::hits;else ++::regional::misses;
        }
        struct Result {Distortion total,sad;int x,y;bool tighter;unsigned groups=0;bool exact=false;};
        auto evaluate=[&](bool seed,int px,int py,Distortion ideal){
          auto param=m_cDistParam;
          Result out{startCost,0,0,0,false};
          Distortion ceiling=std::min<Distortion>(startCost,ideal);
          const Pel* refs[4];
          Distortion sad[4],price[4];
          if(seed){
            const int ix=std::clamp((px-range.left)/spacing,0,int(cols)-2);
            const int iy=std::clamp((py-range.top)/spacing,0,int(rows)-2);
            for(int k=0;k<4;k++){
              int x=range.left+(ix+(k&1))*spacing,y=range.top+(iy+(k>>1))*spacing;
              refs[k]=cStruct.piRefY+ptrdiff_t(y)*cStruct.iRefStride+x;
              price[k]=m_pcRdCost->getCostOfVectorWithPredictor(x,y,cStruct.imvShift);
            }
            param.maximumDistortionForEarlyExit=MAX_DISTORTION;
            if(::regional::study)++out.groups;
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
              if(::regional::study)++out.groups;
              param.sadFourPositions(param,refs,sad);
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
        if(hinted&&::regional::study&&(sequence%16)==1){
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
