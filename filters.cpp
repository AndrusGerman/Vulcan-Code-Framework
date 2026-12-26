#include "filters.hpp"
#include "gpu.hpp"
#include <condition_variable>
#include <deque>
namespace filters {
namespace {
constexpr unsigned capacity=32;
// Resident generations start at 1 MiB. With packed pixels there are no
// resident addresses in the job, so that dispatch can borrow the whole buffer.
constexpr size_t filterSpace(bool refs){return (refs?1u:128u)<<20;}
struct Job{
    Kind k;
    const std::vector<int16_t>& input;
    unsigned x,y,groups;
    std::vector<int>& output;
    const Planes* refs;
    bool done=false,ok=false;
};
std::mutex mu;
std::condition_variable ready;
std::deque<Job*> pending;
bool busy=false;
motionvk::Engine& filterEngine(){
    static const uint32_t shader[]=
#include "filters.inc"
    ;
    static motionvk::Engine engine(false,shader,sizeof(shader));
    return engine;
}
bool submit(Job** batch,unsigned n){
    auto t=trace::Clock::now();
    auto& first=*batch[0];
    Kind k=first.k;
    auto& m=meters[k];
    try{
        auto& engine=filterEngine();
        bool row=k==Fraction||k==Subpel;
        // The submitter owns this mapped range until its fence signals.
        // Separate it from the first MiB used by per-row metadata.
        static uint64_t generation=0;
        if(first.refs){
            const auto& r=*first.refs;
            if(!engine.input.local || !r.generation || r.count>8 || uint64_t(r.w)*r.h*r.count*2>(127u<<20))
                throw std::runtime_error("VRAM reference capacity");
            if(generation!=r.generation){
                auto* p=static_cast<int16_t*>(engine.input.ptr)+(1<<19);
                for(unsigned i=0;i<r.count;i++)for(unsigned y=0;y<r.h;y++){
                    std::memcpy(p,r.data[i]+y*r.stride[i],2*r.w);
                    p+=r.w;
                }
                uploaded+=uint64_t(r.w)*r.h*r.count*2;
                generation=r.generation;
            }else ++reused;
            reused+=n-1;
        }
        unsigned groups=row?first.groups:n;
        size_t pos=4*n,out=0;
        auto* ptr=static_cast<uint32_t*>(engine.input.ptr);
        for(unsigned i=0;i<n;++i){
            auto& j=*batch[i];
            if(k==Subpel)groups=std::max(groups,j.groups);
            size_t bytes=j.input.size()*2,words=(bytes+3)/4;
            if((pos+words)*4>filterSpace(first.refs!=nullptr)||(out+j.output.size())*4>engine.OUT||!groups||groups>65535)
                throw std::runtime_error("filter bounds");
            if((pos+words)*4>filterSpace(true))generation=0;
            {
                uint32_t header[4]={j.x,j.y,uint32_t(pos*2),uint32_t(out)};
                std::memcpy(ptr+4*i,header,sizeof(header));
            }
            if(bytes%4)ptr[pos+words-1]=0;
            std::memcpy(ptr+pos,j.input.data(),bytes);
            pos+=words;out+=j.output.size();
        }
        trace::Vulkan metrics;
        engine.dispatch(groups,row?n:1,1,{first.x,first.y,unsigned(k),0},metrics);
        auto* result=static_cast<const int*>(engine.output.ptr);
        for(unsigned i=0;i<n;++i){
            auto& dst=batch[i]->output;
            std::memcpy(dst.data(),result,dst.size()*4);result+=dst.size();
        }
        ++dispatches[k];
        m.values+=out*(k==Fraction?2:1);m.ms+=trace::elapsed(t);
        ++engine.calls;engine.blocks+=groups;engine.ms+=trace::elapsed(t);
        return true;
    }catch(const std::exception& e){
        if(++m.errors==1)std::fprintf(stderr,"Vulkan filter: %s\n",e.what());
        return false;
    }
}
}
bool refine(const std::vector<int16_t>& input,unsigned count,std::vector<int>& result){
    static std::mutex gate;
    std::lock_guard<std::mutex> lock(gate);
    try{
        static const uint32_t program[]=
#include "lattice.inc"
        ;
        static motionvk::Engine engine(false,program,sizeof(program));
        if(!engine.input.local||count>64||input.size()*2>(1u<<20))throw std::runtime_error("lattice VRAM");
        unsigned first=input[5],t=input[2],w=input[0],h=input[1];
        size_t bytes=input.size()*2;
        std::memcpy(engine.input.ptr,input.data(),bytes);
        trace::Vulkan metric;
        engine.dispatch(first,count,1,{first,count,65535,0},metric);
        result.resize(count*(input[7]?67:3));
        std::memcpy(result.data(),engine.output.ptr,result.size()*4);
        auto& r=stripes;
        unsigned candidates=count*(first+16);
        r.local=true;++r.batches;r.blocks+=count;r.candidates+=candidates;
        r.peak=std::max<uint64_t>(r.peak,candidates);
        r.uploaded+=bytes;r.read+=result.size()*4;r.dispatchMs+=metric.submitWait;
        r.legacy+=2ull*(3*count*(2+w*h)+candidates*(2*t+(w+t-1)*(h+t-1)));
        ++engine.calls;engine.blocks+=count;engine.ms+=metric.submitWait;
        return true;
    }catch(const std::exception& ex){
        if(++stripeErrors==1)std::fprintf(stderr,"Lattice: %s\\n",ex.what());
        return false;
    }
}
void prepareFilters(){(void)filterEngine();}
bool run(Kind k,const std::vector<int16_t>& src,unsigned x,unsigned y,unsigned groups,std::vector<int>& dst,const Planes* refs){
    Job me{k,src,x,y,groups,dst,refs};
    std::unique_lock<std::mutex> lk(mu);
    pending.push_back(&me);
    // No quota or timeout: the queue head immediately takes all compatible
    // jobs that arrived while the previous fence was outstanding.
    ready.wait(lk,[&]{return me.done||(!busy&&!pending.empty()&&pending.front()==&me);});
    if(me.done)return me.ok;
    busy=true;
    Job* batch[capacity]={&me};
    unsigned n=1;
    pending.pop_front();
    if(k==Subpel){
        // Rows can have different dimensions and candidate counts.
        for(auto it=pending.begin();it!=pending.end()&&n<capacity;){
            if((*it)->k==k){batch[n++]=*it;it=pending.erase(it);}
            else ++it;
        }
    }else if(k==Fraction){
        // Resident rows require a common generation. Packed rows are independent.
        unsigned maxRows=unsigned(std::min<size_t>(capacity,std::min<size_t>(
            (motionvk::Engine::OUT/4)/dst.size(),filterSpace(refs!=nullptr)/(16+4*((src.size()+1)/2)))));
        for(auto it=pending.begin();it!=pending.end()&&n<maxRows;){
            auto* j=*it;
            if(j->k==k&&((!refs&&!j->refs)||(refs&&j->refs&&j->refs->generation==refs->generation))&&
               j->groups==groups&&j->x==x&&j->y==y&&j->input.size()==src.size()){
                batch[n++]=j;it=pending.erase(it);
            }else ++it;
        }
    }else if(k!=Fraction){
        for(auto it=pending.begin();it!=pending.end()&&n<(k==Sao||k==Offset?15u:capacity);){
            if((*it)->k==k){batch[n++]=*it;it=pending.erase(it);}
            else ++it;
        }
    }
    lk.unlock();
    bool success=submit(batch,n);
    lk.lock();
    for(unsigned i=0;i<n;i++){batch[i]->ok=success;batch[i]->done=true;}
    busy=false;ready.notify_all();
    return success;
}
}
