#pragma once
#include <windows.h>
#include <cstdint>
#include <atomic>
#include <new>
#include <mutex>
#include <cwchar>
#include <algorithm>

namespace vkcf::av2 {
// Windows private commit is scarce on some hosts even when RAM is free.
// Only fixed-lifetime SVT arrays are eligible. Views stay valid until SVT
// teardown, including when an object is returned on a different worker.
class PictureStorage {
    static constexpr uint64_t MiB=1ull<<20;
    static constexpr uint64_t tag=0x564b434641563231ull;
    struct Header {
        uint64_t signature=tag;
        std::atomic<int64_t> live{0};
    };
    struct Chunk {Header* base=nullptr;size_t size=0,used=0;};
    Chunk chunks[64]{};
    std::mutex lock;
    bool grow(size_t bytes){
        if(count>=64)return false;
        const size_t size=std::max<uint64_t>(256*MiB,(bytes+65536+65535)&~65535ull);
        if(size>12*1024*MiB-reserved)return false;
        wchar_t dir[MAX_PATH]{},path[MAX_PATH]{};
        const DWORD n=GetTempPathW(MAX_PATH,dir);
        wchar_t volume[MAX_PATH]{};
        if(!n||n>=MAX_PATH-64||!GetVolumePathNameW(dir,volume,MAX_PATH)||
           GetDriveTypeW(volume)!=DRIVE_FIXED)return false;
        ULARGE_INTEGER space{};
        if(!GetDiskFreeSpaceExW(dir,&space,nullptr,nullptr)||space.QuadPart<size+4096*MiB)return false;
        HANDLE file=INVALID_HANDLE_VALUE;
        for(unsigned attempt=0;attempt<8;attempt++){
            LARGE_INTEGER tick{};
            QueryPerformanceCounter(&tick);
            if(swprintf_s(path,L"%lsvkcf-av2-%lu-%lld-%u.tmp",dir,GetCurrentProcessId(),tick.QuadPart,attempt)<0)return false;
            file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
                FILE_ATTRIBUTE_TEMPORARY|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
            if(file!=INVALID_HANDLE_VALUE)break;
            if(GetLastError()!=ERROR_FILE_EXISTS)return false;
        }
        if(file==INVALID_HANDLE_VALUE)return false;
        HANDLE section=CreateFileMappingW(file,nullptr,PAGE_READWRITE,DWORD(size>>32),DWORD(size),nullptr);
        CloseHandle(file);
        if(!section)return false;
        void* p=MapViewOfFile(section,FILE_MAP_WRITE,0,0,size);
        CloseHandle(section);
        if(!p)return false;
        chunks[count++]={new(p) Header{},size,65536};
        reserved+=size;
        return true;
    }
public:
    explicit PictureStorage(bool pack=false):alignment(pack?4096:65536){}
    const size_t alignment;
    unsigned count=0;
    uint64_t reserved=0,assigned=0,allocations=0,failures=0;
    ~PictureStorage(){close();}
    void close(){
        for(unsigned i=0;i<count;i++){
            auto& chunk=chunks[i];
            if(chunk.base){
                if(!UnmapViewOfFile(chunk.base))++failures;
                else chunk.base=nullptr;
            }
        }
    }
    int64_t live()const{
        int64_t n=0;
        for(unsigned i=0;i<count;i++)if(chunks[i].base)n+=chunks[i].base->live.load();
        return n;
    }
    // A new file and monotonically allocated, non-overlapping slices keep
    // calloc semantics without touching every page in the constructor.
    void* take(size_t bytes){
        std::lock_guard<std::mutex> guard(lock);
        if(!bytes||bytes>2*1024*MiB){++failures;return nullptr;}
        const size_t padded=(bytes+alignment-1)&~(alignment-1);
        unsigned i=0;
        while(i<count&&chunks[i].size-chunks[i].used<padded)i++;
        if(i==count&&!grow(padded)){++failures;return nullptr;}
        auto& c=chunks[i];
        void* p=reinterpret_cast<uint8_t*>(c.base)+c.used;
        c.used+=padded;
        ++c.base->live;
        assigned+=bytes;
        ++allocations;
        return p;
    }
    // The paired SVT destructors also handle ordinary aligned heap storage.
    // Never inspect bytes before a heap allocation.
    static bool release(void* p){
        if(!p||(uintptr_t(p)&4095))return false;
        MEMORY_BASIC_INFORMATION mi{};
        if(!VirtualQuery(p,&mi,sizeof(mi))||mi.Type!=MEM_MAPPED||mi.AllocationBase==p)return false;
        auto h=static_cast<Header*>(mi.AllocationBase);
        if(h->signature!=tag)return false;
        --h->live;
        return true;
    }
};
}
