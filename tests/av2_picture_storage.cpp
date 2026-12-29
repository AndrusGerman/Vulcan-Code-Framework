#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "../codecs/av2/picture-storage.hpp"
#include "../codecs/av2/mi-layout.h"
#include <thread>
#include <cstring>
#include <vector>

using vkcf::av2::PictureStorage;
// Exhaustive: no aliasing, same capacity, and all aligned origins
// inside the dense prefix of every 32x32 tile, including border tiles.
static bool checkLayout(unsigned w,unsigned h){
    std::vector<unsigned char> used(w*h);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        unsigned i=vkcf_mi_tile_slot(w,y,x);
        if(i>=used.size()||used[i]++)return false;
        if(i/1024!=(y/32)*(w/32)+x/32)return false;
        if(!((x|y)&1u) && i%1024>=256)return false;
        if(!((x|y)&3u) && i%1024>=64)return false;
    }
    return std::all_of(used.begin(),used.end(),[](unsigned char v){return v==1;});
}
int main(){
    for(unsigned w:{32u,64u,96u,192u,960u,1024u,2048u})
        for(unsigned h:{32u,96u,576u,1152u})if(!checkLayout(w,h))return 16;
    PictureStorage a,b;
    if(PictureStorage::release(nullptr)||PictureStorage::release(&a))return 1;
    if(a.take(0)||a.take(1ull<<32)||a.failures!=2)return 2;
    constexpr size_t bytes=1048591;
    auto x=static_cast<unsigned char*>(a.take(bytes));
    auto y=static_cast<unsigned char*>(b.take(bytes));
    if(!x||!y||x==y||uintptr_t(x)%65536||uintptr_t(y)%65536)return 3;
    for(size_t i=0;i<bytes;i++)if(x[i]||y[i])return 4;
    std::memset(x,31,bytes);
    std::vector<void*> views(32);
    auto worker=[&](int start){
        for(int i=start;i<32;i+=2)views[i]=a.take(131073);
    };
    std::thread t(worker,0);
    worker(1);
    t.join();
    std::sort(views.begin(),views.end());
    for(unsigned i=0;i<views.size();i++){
        if(!views[i]||(i&&uintptr_t(views[i])-uintptr_t(views[i-1])<131073))return 5;
        std::memset(views[i],i+1,131073);
    }
    if(a.live()!=33||b.live()!=1||a.count!=1||b.count!=1)return 6;
    for(size_t i=0;i<bytes;i++)if(x[i]!=31||y[i])return 7;
    for(void* v:views)if(!PictureStorage::release(v))return 8;
    if(!PictureStorage::release(x)||a.live()!=0||b.live()!=1)return 9;
    a.close();
    if(!PictureStorage::release(y)||b.live()!=0)return 10;
    b.close();
    PictureStorage packed(true);
    if(packed.alignment!=4096||a.alignment!=65536)return 11;
    // The entropy reader needs stable addresses. Simulate multiple
    // picture workers allocating real final-block chunk sizes.
    constexpr size_t chunk=64*1168;
    std::vector<unsigned char*> slots(256);
    auto allocate=[&](size_t first){
        for(size_t i=first;i<slots.size();i+=4){
            slots[i]=static_cast<unsigned char*>(packed.take(chunk));
            if(slots[i])std::memset(slots[i],int(i),chunk);
        }
    };
    std::thread u(allocate,1),v(allocate,2),w(allocate,3);
    allocate(0);u.join();v.join();w.join();
    if(packed.live()!=256||packed.count!=1||packed.assigned!=256*chunk)return 12;
    for(size_t i=0;i<slots.size();++i){
        auto p=slots[i];
        if(!p||uintptr_t(p)%4096||p[0]!=i||p[chunk-1]!=i)return 13;
    }
    std::sort(slots.begin(),slots.end());
    for(size_t i=1;i<slots.size();++i)
        if(uintptr_t(slots[i])-uintptr_t(slots[i-1])!=19*4096)return 14;
    std::thread cleanup([&](){for(auto p:slots)PictureStorage::release(p);});
    cleanup.join();
    if(packed.live()||packed.failures)return 15;
    packed.close();
    return a.failures!=2||b.failures||packed.failures;
}
