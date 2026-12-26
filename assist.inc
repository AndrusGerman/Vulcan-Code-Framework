  // Hints are stable pool slots, never pointers to picture memory.
  // Normal workers may win the race. Recheck ownership and dependencies.
  struct FilterQueue {
    std::array<Slot*,64> slots{};
    unsigned head=0,tail=0;
    void push(Slot* p){
      if(tail-head==slots.size())++head;
      slots[tail++%slots.size()]=p;
    }
    Slot* pop(){return head==tail?nullptr:slots[--tail%slots.size()];}
  };
  FilterQueue readyFilters,delayedFilters;
  std::mutex hintMutex;
  void publishFilter(Slot& slot,bool ready){
    std::unique_lock<std::mutex> l(hintMutex,std::try_to_lock);
    if(l){
      (ready?readyFilters:delayedFilters).push(&slot);
      ++::coop::queued;
    }
  }
  // Claim only a dependency-free deblocking phase. Never re-enter EncCu
  // or borrow a second CABAC context from the interrupted worker.
  bool helpFilter(int worker,TaskFunc func,bool (*accept)(void*)){
    if(::coop::adaptive||::coop::sync15){
      for(unsigned i=0;i<6;i++){
        Slot* slot;
        {
          std::unique_lock<std::mutex> l(hintMutex,std::try_to_lock);
          if(!l)return false;
          slot=readyFilters.pop();
          if(!slot)slot=delayedFilters.pop();
          if(!slot)return false;
        }
        ++::coop::attempts;
        auto expected=WAITING;
        if(!slot->state.compare_exchange_strong(expected,RUNNING))continue;
        if(slot->func==func&&slot->barriers.empty()&&accept(slot->param)&&
           (!slot->readyCheck||slot->readyCheck(worker,slot->param))){
          processTask(worker,*slot);
          wakeIdleThread();
          return true;
        }
        slot->state.store(WAITING);
        wakeIdleThread();
      }
      return false;
    }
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
