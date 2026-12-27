namespace filters {
namespace {
std::mutex queueMutex;
std::condition_variable available;
std::deque<Ticket> backlog;
bool stopping=false;
std::mutex auditGate;
Ticket partial[Size];
constexpr unsigned validationMax=2048;
constexpr size_t queueMax=8;
std::condition_variable space;

void pump(){
    // One owner for the mapped input/output ranges. Producers never wait
    // for a fence when publishing work. Always serve the oldest kind first.
    constexpr unsigned maxJobs=validationMax;
    constexpr unsigned maxPackets=256;
    for(;;){
        Ticket packets[maxPackets];
        unsigned n=0,count=0;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            available.wait(lock,[]{return stopping||!backlog.empty();});
            if(backlog.empty())return;
            Kind k=backlog.front()->kind;
            for(auto it=backlog.begin();it!=backlog.end() && n<maxPackets;){
                if((*it)->kind!=k){++it;continue;}
                const unsigned cap=(*it)->oracle.empty()?256u:maxJobs;
                if(count+(*it)->items.size()>cap)break;
                count+=unsigned((*it)->items.size());
                packets[n++]=std::move(*it);
                it=backlog.erase(it);
            }
            if(k==Dmvr){
                perf.dmvr+=n;perf.dmvrPeak=std::max(perf.dmvrPeak,count);
                if(coop::enabled)for(unsigned i=1;i<n;i++)
                    if(packets[i]->region!=packets[0]->region){++coop::cross;break;}
            }
            if(!packets[0]->oracle.empty())perf.transformPeak=std::max(perf.transformPeak,count);
            perf.merged+=n-1;
            space.notify_all();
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
            if(!p.oracle.empty()){
                if(ok){
                    uint64_t checked=0,errors=0;
                    for(size_t j=0;j<p.items.size();++j){
                        auto& out=p.items[j].output;
                        auto& ref=p.oracle[j];
                        checked+=out.size();
                        for(size_t q=0;q<out.size();++q)errors+=(out[q]!=ref[q]);
                    }
                    meters[p.kind].checked+=checked;
                    meters[p.kind].errors+=errors;
                }
                continue;
            }
            std::lock_guard<std::mutex> lock(p.lock);
            p.ok=ok;
            p.done.store(true,std::memory_order_release);
            if(p.wake)p.wake();
            else p.cv.notify_one();
        }
    }
}
}
// Only validation may be detached from transform consumption. Own every
// sample and coefficient before VVenC reuses the coding-unit storage.
void verify173(Kind k,std::vector<int16_t> data,unsigned x,unsigned y,const int* coeff,unsigned size){
    std::lock_guard<std::mutex> lock(auditGate);
    auto& q=partial[k];
    if(!q)q=std::make_shared<Packet>(k);
    q->items.push_back({std::move(data),std::vector<int>(size),x,y,0});
    q->oracle.emplace_back(coeff,coeff+size);
    if(q->items.size()==validationMax)send(std::move(q));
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
    if(p->items.empty()||p->items.size()>(p->oracle.empty()?256u:validationMax))throw std::logic_error("Invalid filter packet");
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        if(!p->oracle.empty() && backlog.size()>=queueMax){
            auto start=Probe::Clock::now();
            space.wait(lock,[]{return backlog.size()<queueMax;});
            meters[p->kind].waitNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(Probe::Clock::now()-start).count();
        }
        backlog.push_back(std::move(p));
    }
    available.notify_one();
}
FlowSession::FlowSession(bool enable){
    if(!enable)return;
    perf.yielded=perf.resumed=perf.host=perf.readyDmvr=0;
    perf.peak=perf.merged=perf.dmvr=perf.dmvrPeak=perf.transformPeak=0;
    stopping=false;
    worker=std::thread(pump);
    flow=!group173&&!defer173;
}
void FlowSession::finish(){
    if(!worker.joinable())return;
    for(auto& q:partial)if(q)send(std::move(q));
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        stopping=true;
    }
    available.notify_one();
    worker.join();
    flow=false;
}
}
