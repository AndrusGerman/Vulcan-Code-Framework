#include "filters.hpp"
#include "gpu.hpp"
#include "multi.hpp"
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
struct Client27 {
    std::shared_ptr<motionvk::Engine> parent;
    std::unique_ptr<motionvk::Engine> child;
    void release(){child.reset();parent.reset();}
};
Client27 filters27,lattice27;
motionvk::Engine& filterEngine(){
    static const uint32_t shader[]=
#include "filters.inc"
    ;
    if(multi13::bank20){
        auto& held=filters27.parent;
        auto& shared=filters27.child;
        auto p=multi13::acquire();
        if(!p)throw std::runtime_error("Filters: no Vulkan owner");
        if(p!=held){shared.reset();held=p;}
        if(!shared)shared=std::make_unique<motionvk::Engine>(false,shader,sizeof(shader),false,false,nullptr,0,p.get(),0,0,true,false,false,4);
        return *shared;
    }
    static motionvk::Engine engine(false,shader,sizeof(shader));
    return engine;
}
bool submit(Job** batch,unsigned n){
    // Balance can publish independent packets alongside synchronous calls.
    // Both queues share the same mapped ranges and command buffer.
    static std::mutex deviceGate;
    std::lock_guard<std::mutex> exclusive(deviceGate);
    auto t=trace::Clock::now();
    auto& first=*batch[0];
    Kind k=first.k;
    auto& m=meters[k];
    try{
        auto& engine=filterEngine();
        bool row=k==Fraction||k==Subpel||k==Cov17;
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
        m.shaderMs+=metrics.device;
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
        static const uint32_t narrowProgram[]=
#include "lattice16.inc"
        ;
        static std::unique_ptr<motionvk::Engine> instances[2];
        auto& retained=lattice27.parent;
        auto& shared=lattice27.child;
        const bool use=multi13::bank20&&!narrowStripe;
        if(use){
            auto p=multi13::acquire();
            if(!p)throw std::runtime_error("Lattice: no Vulkan owner");
            if(p!=retained){shared.reset();retained=p;}
        }
        auto& slot=use?shared:instances[narrowStripe?1:0];
        if(!slot)slot=std::make_unique<motionvk::Engine>(false,narrowStripe?narrowProgram:program,
            narrowStripe?sizeof(narrowProgram):sizeof(program),narrowStripe,false,nullptr,0,use?retained.get():nullptr,0,0,use,false,false,use?5u:0u);
        auto& engine=*slot;
        if(!count&&input.empty())return true; // Prepare the pipeline before the first picture.
        if(!engine.input.local||!count||count>8192||input.size()*2>(64u<<20)||engine.storageBytes<(66u<<20))throw std::runtime_error("lattice VRAM");
        unsigned first=input[5],t=input[2],w=input[0],h=input[1];
        // Keep signed FIR coefficients and the full integer error. Only the
        // original and reference samples are unsigned ten-bit values.
        auto* mapped=static_cast<uint32_t*>(engine.input.ptr);
        const unsigned header=4+8*t,record=input[6];
        const unsigned pixels=w*h+(w+t+1)*(h+t+1),words=(pixels+2)/3;
        // Large plans are already contiguous. Copy them once as 16-bit
        // samples. Small strips retain the original packed 10-bit format.
        const bool wide=count>=128;
        if(wide){
            std::memcpy(mapped,input.data(),input.size()*2);
        }else{
        std::memcpy(mapped,input.data(),header*4);
        mapped[3]=(uint32_t(input[7])<<16)|(2*(words+2));
        for(unsigned b=0;b<count;++b){
            const int16_t* src=input.data()+2*header+record*b;
            auto* dst=mapped+header+(2+words)*b;
            std::memcpy(dst,src,8);src+=4;dst+=2;
            for(unsigned i=0;i<pixels;i+=3){
                uint32_t v=uint32_t(src[i]);
                if(i+1<pixels)v|=uint32_t(src[i+1])<<10;
                if(i+2<pixels)v|=uint32_t(src[i+2])<<20;
                *dst++=v;
            }
        }
        }
        size_t bytes=wide?input.size()*2:(header+count*(words+2))*4;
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
    struct Timer{
        Kind k;
        trace::Clock::time_point start=trace::Clock::now();
        ~Timer(){meters[k].waitNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(trace::Clock::now()-start).count();}
    } timer{k};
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
    }else if(k==Fraction||k==Cov17){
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

#include "flow.inc"

namespace filters {void shutdown27(){lattice27.release();filters27.release();}}
