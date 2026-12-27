#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "channel.hpp"
#include <filesystem>
#include <memory>
#include <vector>
#include <cstring>
#include <string>
#include <stdexcept>
int vkcf_worker_encode(vkcf::Port&);
namespace {
struct Object {
    HANDLE h=nullptr;
    ~Object(){if(h)CloseHandle(h);}
    Object()=default;
    Object(const Object&)=delete;
};
struct View {
    vkcf::Channel* p=nullptr;
    ~View(){if(p)UnmapViewOfFile(p);}
};
void checkWin(bool ok){if(!ok)throw std::runtime_error("VKCF channel");}
struct Attributes {
    std::vector<unsigned char> buf;
    LPPROC_THREAD_ATTRIBUTE_LIST list;
    Attributes(){
        SIZE_T n=0;InitializeProcThreadAttributeList(nullptr,1,0,&n);
        buf.resize(n);list=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buf.data());
        checkWin(InitializeProcThreadAttributeList(list,1,0,&n)!=0);
    }
    ~Attributes(){DeleteProcThreadAttributeList(list);}
};
std::wstring cli(){
    static const wchar_t marker[]=L"frames";
    HMODULE dll=nullptr;
    checkWin(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,marker,&dll)!=0);
    std::wstring path(32768,0);
    DWORD n=GetModuleFileNameW(dll,path.data(),DWORD(path.size()));
    checkWin(n>0&&n<path.size());path.resize(n);
    return (std::filesystem::path(path).parent_path()/L"vkcf.exe").wstring();
}
struct Child : vkcf::Port {
    HANDLE input,output,parent;
};
}
int vkcf_worker(int argc,wchar_t** argv)try{
    if(argc!=6)return VKCF_INVALID;
    auto handle=[&](int i){return reinterpret_cast<HANDLE>(_wcstoui64(argv[i],nullptr,10));};
    View view;
    view.p=static_cast<vkcf::Channel*>(MapViewOfFile(handle(2),FILE_MAP_ALL_ACCESS,0,0,0));
    if(!view.p||!vkcf::valid(view.p->config))return VKCF_INVALID;
    MEMORY_BASIC_INFORMATION info{};
    if(!VirtualQuery(view.p,&info,sizeof(info))||info.RegionSize<sizeof(*view.p)+vkcf::capacity(view.p->config))return VKCF_INVALID;
    Child child;
    child.channel=view.p;child.input=handle(3);child.output=handle(4);child.parent=handle(5);
    child.wait=[](vkcf::Port* p){
        auto c=static_cast<Child*>(p);
        HANDLE waits[]={c->input,c->parent};
        return WaitForMultipleObjects(2,waits,FALSE,INFINITE)==WAIT_OBJECT_0;
    };
    child.reply=[](vkcf::Port* p){checkWin(SetEvent(static_cast<Child*>(p)->output)!=0);};
    return vkcf_worker_encode(child);
}catch(...){return VKCF_FAILED;}

struct vkcf_session {
    Object memory,request,response,process;
    View view;
    vkcf_frame_config config{};
    bool draining=false,done=false,broken=false;
    uint64_t sent=0;
    void start(const vkcf_frame_config& c){
        config=c;
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        memory.h=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,
            DWORD(sizeof(vkcf::Channel)+vkcf::capacity(c)),nullptr);
        checkWin(memory.h!=nullptr);
        view.p=static_cast<vkcf::Channel*>(MapViewOfFile(memory.h,FILE_MAP_ALL_ACCESS,0,0,0));
        checkWin(view.p!=nullptr);view.p->config=c;
        request.h=CreateEventW(&sa,FALSE,FALSE,nullptr);
        response.h=CreateEventW(&sa,FALSE,FALSE,nullptr);
        Object parent;
        checkWin(request.h&&response.h&&DuplicateHandle(GetCurrentProcess(),GetCurrentProcess(),
            GetCurrentProcess(),&parent.h,SYNCHRONIZE,TRUE,0));
        HANDLE handles[]={memory.h,request.h,response.h,parent.h};
        Attributes attrs;
        checkWin(UpdateProcThreadAttribute(attrs.list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                  handles,sizeof(handles),nullptr,nullptr)!=0);
        STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.lpAttributeList=attrs.list;
        PROCESS_INFORMATION pi{};
        std::wstring exe=cli(),cmd=L"\""+exe+L"\" --frames-worker";
        for(auto h:handles)cmd+=L" "+std::to_wstring(reinterpret_cast<uintptr_t>(h));
        checkWin(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,
            CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&si.StartupInfo,&pi)!=0);
        process.h=pi.hProcess;CloseHandle(pi.hThread);
    }
    int receive(vkcf_packet* out){
        HANDLE events[]={response.h,process.h};
        if(WaitForMultipleObjects(2,events,FALSE,INFINITE)!=WAIT_OBJECT_0){
            broken=true;return VKCF_FAILED;
        }
        auto p=view.p;
        if(p->status||p->bytes>vkcf::capacity(config)){broken=true;return VKCF_FAILED;}
        *out={p->pixels(),p->bytes,p->pts,p->dts,p->key,p->done};
        done=p->done!=0;return VKCF_OK;
    }
    ~vkcf_session(){
        if(process.h){
            view.p->action=vkcf::Stop;SetEvent(request.h);
            WaitForSingleObject(process.h,INFINITE);
        }
    }
};
int vkcf_frames_open(const vkcf_frame_config* c,vkcf_session** handle,vkcf_packet* headers)try{
    if(!handle)return VKCF_INVALID;
    *handle=nullptr;
    if(!c||!headers||!vkcf::valid(*c))return VKCF_INVALID;
    auto session=std::make_unique<vkcf_session>();session->start(*c);
    int rc=session->receive(headers);
    if(!rc)*handle=session.release();
    return rc;
}catch(...){return VKCF_FAILED;}
void vkcf_frames_close(vkcf_session* session){delete session;}
int vkcf_frames_step(vkcf_session* s,const vkcf_picture* pic,vkcf_packet* out){
    if(!s||!out||s->broken||s->done||(pic&&s->draining)||(!pic&&!s->sent))return VKCF_INVALID;
    auto p=s->view.p;
    if(pic){
        auto dst=p->pixels();
        for(unsigned k=0;k<3;k++){
            int n=2*(s->config.width>>(k!=0)),rows=s->config.height>>(k!=0);
            if(!pic->plane[k]||pic->stride[k]<n)return VKCF_INVALID;
            if(pic->stride[k]==n){std::memcpy(dst,pic->plane[k],size_t(n)*rows);dst+=n*rows;}
            else for(int y=0;y<rows;++y,dst+=n)
                std::memcpy(dst,pic->plane[k]+size_t(y)*pic->stride[k],n);
        }
        ++s->sent;
    }else s->draining=true;
    p->action=pic?vkcf::InputFrame:vkcf::Drain;
    if(!SetEvent(s->request.h))return VKCF_FAILED;
    return s->receive(out);
}
