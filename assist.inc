  // Claim only a dependency-free deblocking phase. Never re-enter EncCu
  // or borrow a second CABAC context from the interrupted worker.
  bool helpFilter(int worker,TaskFunc func,bool (*accept)(void*)){
    bool touched=false,ran=false;
    for(auto it=m_tasks.begin();it.isValid();++it){
      Slot& t=*it;
      if(t.state.load(std::memory_order_relaxed)!=WAITING)continue;
      auto expected=WAITING;
      if(!t.state.compare_exchange_strong(expected,RUNNING))continue;
      touched=true;
      if(t.func==func && t.barriers.empty() && accept(t.param) &&
          (!t.readyCheck||t.readyCheck(worker,t.param))){
        processTask(worker,t);
        ran=true;
        break;
      }
      t.state.store(WAITING);
    }
    if(touched)wakeIdleThread();
    return ran;
  }
