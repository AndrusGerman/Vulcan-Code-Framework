        ::coop::Scope cooperativeScope;
        if(::coop::enabled||::coop::sync15){
          ::coop::local={encSlice->m_threadPool,threadIdx,
            [](void* pool,int worker){
              return static_cast<NoMallocThreadPool*>(pool)->helpFilter(worker,EncSlice::xProcessCtuTask<false>,
                [](void* raw){
                  auto p=static_cast<CtuEncParam*>(raw);
                  const TaskType phase=p->encSlice->m_processStates[p->ctuRsAddr];
                  return phase==LF_VER||phase==LF_HOR;
                });
            },(uint64_t(unsigned(slice.poc))<<32)|unsigned(ctuRsAddr),false};
        }
