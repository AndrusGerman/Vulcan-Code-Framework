namespace filters {
namespace {
std::mutex queueMutex;
std::condition_variable available;
std::deque<Ticket> backlog;
bool stopping=false;
void pump(){
    // One owner for the mapped input/output ranges. Producers never wait
    // for a fence when publishing work. Always serve the oldest kind first.
    constexpr unsigned maxJobs=256;
    for(;;){
        Ticket packets[maxJobs];
        unsigned n=0,count=0;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            available.wait(lock,[]{return stopping||!backlog.empty();});
            if(backlog.empty())return;
            Kind k=backlog.front()->kind;
            for(auto it=backlog.begin();it!=backlog.end();){
                if((*it)->kind!=k){++it;continue;}
                if(count+(*it)->items.size()>maxJobs)break;
                count+=unsigned((*it)->items.size());
                packets[n++]=std::move(*it);
                it=backlog.erase(it);
            }
            if(k==Dmvr){
                perf.dmvr+=n;
                if(coop::enabled)for(unsigned i=1;i<n;i++)
                    if(packets[i]->region!=packets[0]->region){++coop::cross;break;}
            }
            perf.merged+=n-1;
            perf.peak=std::max(perf.peak,count);
        }
        std::vector<Job> jobs;
        jobs.reserve(count);
        Job* batch[maxJobs];
        for(unsigned i=0;i<n;i++)for(auto& j:packets[i]->items){
            jobs.push_back(Job{packets[i]->kind,j.input,j.w,j.h,1,j.output,nullptr});
            batch[jobs.size()-1]=&jobs.back();
        }
        auto start=Probe::Clock::now();
        bool ok=submit(batch,count);
        if(coop::adaptive&&packets[0]->kind==SaoAll)
            coop::control[2].latency(std::chrono::duration_cast<std::chrono::nanoseconds>(Probe::Clock::now()-start).count());
        for(unsigned i=0;i<n;i++){
            auto& p=*packets[i];
            std::lock_guard<std::mutex> lock(p.lock);
            p.ok=ok;
            p.done.store(true,std::memory_order_release);
            if(p.wake)p.wake();
            else p.cv.notify_one();
        }
    }
}
}
bool Packet::consume(){
    auto start=Probe::Clock::now();
    if(kind==Dmvr&&coop::enabled){
        for(unsigned i=0;i<16&&!done.load();i++)if(!coop::help(true))break;
        if(!done.load())++coop::dmvrPark;
    }
    std::unique_lock<std::mutex> guard(lock);
    if(kind==Dmvr&&done.load())++perf.readyDmvr;
    cv.wait(guard,[this]{return done.load();});
    if(kind==Dmvr&&coop::adaptive)coop::control[1].latency(std::chrono::duration_cast<std::chrono::nanoseconds>(Probe::Clock::now()-start).count());
    meters[kind].waitNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(Probe::Clock::now()-start).count();
    return ok;
}
void send(Ticket p){
    if(p->items.empty()||p->items.size()>256)throw std::logic_error("Invalid filter packet");
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        backlog.push_back(std::move(p));
    }
    available.notify_one();
}
FlowSession::FlowSession(bool enable){
    if(!enable)return;
    perf.yielded=perf.resumed=perf.host=perf.readyDmvr=0;
    perf.peak=perf.merged=perf.dmvr=0;
    stopping=false;
    worker=std::thread(pump);
    flow=true;
}
void FlowSession::finish(){
    if(!worker.joinable())return;
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        stopping=true;
    }
    available.notify_one();
    worker.join();
    flow=false;
}
}
