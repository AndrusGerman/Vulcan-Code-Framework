#pragma once
#include "media.hpp"
#include "field.hpp"
#include "multi.hpp"
#include <condition_variable>
#include <thread>

// Single producer. A slot stays owned by the consumer until encode returns.
class FramePipe {
    struct Slot {
        vvencYUVBuffer* y=vvenc_YUVBuffer_alloc();
        ~Slot(){if(y)vvenc_YUVBuffer_free(y,true);}
    };
    std::unique_ptr<Slot[]> slots;
    const int depth;
    mutex lock;
    condition_variable changed;
    thread producer;
    int tail=0,head=0;
    bool stop=false,end=false;
    exception_ptr error;
public:
    FramePipe(Decoder& d,int limit,int size):slots(new Slot[size]),depth(size){
        auto* v=d.in.v->codecpar;
        for(int i=0;i<depth;++i){
            auto& s=slots[i];
            require(s.y!=nullptr,"Buffer de entrada");
            vvenc_YUVBuffer_alloc_buffer(s.y,VVENC_CHROMA_420,v->width,v->height);
            for(auto& plane:s.y->planes)require(plane.ptr!=nullptr,"Plano de entrada");
        }
        producer=thread([this,&d,limit]{
            try{
                unique_lock<mutex> g(lock);
                while(!limit||tail<limit){
                    changed.wait(g,[&]{return stop||tail-head<depth;});
                    if(stop)return;
                    auto* p=slots[tail%depth].y;
                    g.unlock();
                    bool ok=d.next(p);
                    if(ok&&multi13::rapid){
                        const auto& y=p->planes[0];
                        multi13::ahead(tail,{y.ptr,y.stride,y.width,y.height});
                    }
                    if(ok&&field::adaptive){
                        const auto& y=p->planes[0];
                        field::anticipate(int(p->sequenceNumber),y.width,y.height,y.ptr,y.stride);
                    }
                    g.lock();
                    if(!ok)break;
                    ++tail;
                    changed.notify_one();
                }
                end=true;
            }catch(...){
                lock_guard<mutex> g(lock);
                error=current_exception();
            }
            changed.notify_one();
        });
    }
    vvencYUVBuffer* get(){
        unique_lock<mutex> g(lock);
        changed.wait(g,[&]{return error||head<tail||end;});
        if(error)rethrow_exception(error);
        return head==tail?nullptr:slots[head%depth].y;
    }
    void release(){
        lock_guard<mutex> g(lock);
        ++head;
        changed.notify_one();
    }
    ~FramePipe(){
        {lock_guard<mutex> g(lock);stop=true;}
        changed.notify_one();
        producer.join();
    }
};
