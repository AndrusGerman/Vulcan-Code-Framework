#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "../codecs/av2/picture-storage.hpp"
#include <thread>
#include <cstring>
#include <vector>

using vkcf::av2::PictureStorage;
int main(){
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
    return a.failures!=2||b.failures;
}
