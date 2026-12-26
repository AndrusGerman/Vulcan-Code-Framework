          auto& saved=ctuEncParam->saved;
          const bool defer=::filters::flow && ::coop::stage(4) && (saved || (::coop::claim(slice.poc,false) && ::filters::meters[::filters::SaoAll].issued.load()<::filters::meters[::filters::SaoAll].limit));
          const bool resume=bool(saved);
          if(defer&&!resume){
            saved=std::make_shared<SavedSAO>();
            saved->buf.create(pcv.chrFormat,Area(0,0,pcv.maxCUSize,pcv.maxCUSize),0,SAO_CTU_BUF_MARGIN,0,false);
          }
          encSao.setCtuEncRsrc(&lineEncRsrc->m_SaoCABACEstimator,&taskRsrc->m_CtxCache,saved?&saved->buf:&taskRsrc->m_saoCtuBuf);
          if(!resume){
            encSao.loadCtuPreSao(cs,ctuArea,ctuPosY,encSlice->m_saoPreFilterEdges);
            ::filters::Capture scope(saved?saved->packet.get():nullptr);
            encSao.getCtuStatistics(cs,encSlice->m_saoStatData,ctuArea,ctuRsAddr);
            if(saved&&!saved->packet->items.empty()){
              saved->packet->wake=[pool=encSlice->m_threadPool]{if(pool)pool->signalProgress();};
              ::filters::send(saved->packet);
              ++::filters::perf.yielded;
              PROFILER_EXT_ACCUM_AND_START_NEW_SET( 1, _TPROF, P_IGNORE, &cs, CH_L );
              ITT_TASKEND( itt_domain_encode, itt_handle_sao );
              return false;
            }
          }else{
            if(!saved->packet->consume())THROW("SAO batch failed");
            ++::filters::perf.resumed;
            auto& meter=::filters::meters[::filters::SaoAll];
            const int types[]={SAO_TYPE_EO_0,SAO_TYPE_EO_90,SAO_TYPE_EO_135,SAO_TYPE_EO_45,SAO_TYPE_BO};
            for(const auto& item:saved->packet->items){
              for(int mode=0;mode<5;++mode){
                auto& stat=encSlice->m_saoStatData[ctuRsAddr][item.index][types[mode]];
                if(!::filters::audit)stat.reset();
                for(int k=0;k<(mode==4?32:5);++k){
                  int i=mode*5+k;
                  if(::filters::audit){
                    meter.check(item.output[i],int(stat.count[k]));
                    meter.check(item.output[52+i],int(stat.diff[k]));
                  }
                  stat.count[k]=item.output[i];
                  stat.diff[k]=item.output[52+i];
                }
              }
            }
          }
