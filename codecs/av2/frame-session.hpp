#pragma once
#include "../../integrations/ffmpeg/av2-frames.h"

// Keep the two FFmpeg versions isolated. Only the plain C descriptor and
// a temporary writable pixel view cross this boundary.
class FrameSession {
    HMODULE dll=nullptr;
    void* handle=nullptr;
    VkcfFramesAcquire acquire=nullptr;
    VkcfFramesSend send=nullptr;
    VkcfFramesBorrow borrow=nullptr;
    static void release(void* token,uint8_t*){
        auto ref=static_cast<AVBufferRef*>(token);
        av_buffer_unref(&ref);
    }
    VkcfFramesClose close=nullptr;
    static void verify(int status,const char* step){
        if(status<0)throw std::runtime_error(std::string("AV2 frames ")+step+": "+std::to_string(status));
    }
    static std::string utf8(const std::filesystem::path& p){
        const auto bytes=p.u8string();
        return {reinterpret_cast<const char*>(bytes.data()),bytes.size()};
    }
public:
    FrameSession()=default;
    FrameSession(const FrameSession&)=delete;
    FrameSession& operator=(const FrameSession&)=delete;
    ~FrameSession(){
        if(handle&&close)close(&handle,0);
        if(dll)FreeLibrary(dll);
    }
    void open(VkcfAv2FramesConfig c,const std::filesystem::path& stats,const std::filesystem::path& tmp){
        HMODULE runtime{};
        wchar_t path[32768];
        require(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&verify),&runtime)!=0,"AV2 runtime module");
        DWORD n=GetModuleFileNameW(runtime,path,32768);
        require(n&&n<32768,"AV2 runtime file");
        auto plugin=std::filesystem::path(path).parent_path()/L"vkcf-av2-frames.dll";
        dll=LoadLibraryExW(plugin.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        require(dll!=nullptr,"AV2 frame library unavailable");
        auto start=reinterpret_cast<VkcfFramesOpen>(GetProcAddress(dll,"vkcf_av2_frames_open"));
        acquire=reinterpret_cast<VkcfFramesAcquire>(GetProcAddress(dll,"vkcf_av2_frames_acquire"));
        send=reinterpret_cast<VkcfFramesSend>(GetProcAddress(dll,"vkcf_av2_frames_send"));
        close=reinterpret_cast<VkcfFramesClose>(GetProcAddress(dll,"vkcf_av2_frames_close"));
        borrow=reinterpret_cast<VkcfFramesBorrow>(GetProcAddress(dll,"vkcf_av2_frames_borrow"));
        require(borrow&&start&&acquire&&send&&close,"AV2 frame library exports");
        const auto report=utf8(stats),output=utf8(tmp);
        c.report=report.c_str();c.output=output.c_str();
        verify(start(&handle,&c),"open");
    }
    void prepare(vvencYUVBuffer& frame){
        VkcfAv2Pixels view{};
        verify(acquire(handle,&view),"acquire");
        for(int i=0;i<3;++i){
            auto& p=frame.planes[i];
            require(view.plane[i]&&view.stride[i]>=2*p.width&&!(view.stride[i]&1),"AV2 frame stride");
            p.ptr=reinterpret_cast<int16_t*>(view.plane[i]);
            p.stride=view.stride[i]/2;
        }
    }
    void submit(AVFrame* source){
        if(!source){verify(send(handle),"send");return;}
        VkcfAv2Borrowed view{};
        view.release=release;
        for(int i=0;i<3;i++){
            auto ref=av_frame_get_plane_buffer(source,i);
            view.tokens[i]=ref?av_buffer_ref(ref):nullptr;
            if(!view.tokens[i]){
                for(int j=0;j<i;j++)release(view.tokens[j],nullptr);
                throw std::bad_alloc();
            }
            view.pixels.plane[i]=source->data[i];
            view.pixels.stride[i]=source->linesize[i];
        }
        verify(borrow(handle,&view),"borrow");
    }
    void finish(){verify(close(&handle,1),"drain");}
};
