#include <vkcf/vkcf.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

int vkcf_vvc_main(int, wchar_t**);
int vkcf_av2_main(int,wchar_t**);
int vkcf_worker(int,wchar_t**);
namespace {
// The host may have a narrow main(), with no CRT _wpgmptr. Resolve the
// companion CLI relative to this module for segments and profile storage.
std::wstring cliPath() {
    HMODULE dll=nullptr;
    static const wchar_t anchor[]=L"vkcf";
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,anchor,&dll)) throw std::runtime_error("module");
    std::wstring file(32768,L'\0');
    const DWORD n=GetModuleFileNameW(dll,file.data(),static_cast<DWORD>(file.size()));
    if(!n || n>=file.size()) throw std::runtime_error("module path");
    file.resize(n);
    return (std::filesystem::path(file).parent_path()/L"vkcf.exe").wstring();
}
struct Codec {
    const char* name;
    int (*run)(int,wchar_t**);
};
constexpr Codec codecs[]={{"vvc",vkcf_vvc_main},{"av2",vkcf_av2_main}};
bool available(const Codec* c) noexcept {
    if(!c||!c->run)return false;
    if(c->run!=vkcf_av2_main)return true;
    try{return std::filesystem::is_regular_file(std::filesystem::path(cliPath()).parent_path()/L"vkcf-ffmpeg.exe");}
    catch(...){return false;}
}
const Codec* findCodec(const char* name) {
    if(!name) return nullptr;
    if(!_stricmp(name,"h266")) name="vvc";
    for(const auto& c:codecs) if(!_stricmp(name,c.name)) return &c;
    return nullptr;
}
int dispatch(const Codec* codec,std::vector<wchar_t*>& args) {
    if(!codec || !codec->run) return VKCF_UNSUPPORTED;
    static std::mutex session;
    std::unique_lock<std::mutex> lock(session,std::try_to_lock);
    if(!lock) return VKCF_BUSY;
    const auto argc=static_cast<int>(args.size());
    args.push_back(nullptr);
    return codec->run(argc,args.data());
}
}

uint32_t vkcf_abi_version() { return VKCF_ABI_VERSION; }
int vkcf_has_codec(const char* name) {
    auto c=findCodec(name);
    return available(c);
}
int vkcf_run_w(int argc, wchar_t** argv) try {
    if(!argv || argc<1) return VKCF_INVALID;
    for(int i=0;i<argc;i++) if(!argv[i]) return VKCF_INVALID;
    if(argc>=2 && !wcscmp(argv[1],L"--frames-worker"))return vkcf_worker(argc,argv);
    if(argc==2 && !wcscmp(argv[1],L"--codecs")) {
        for(auto& c:codecs) std::printf("%s\t%s\n",c.name,available(&c)?"disponible":"requiere vkcf-ffmpeg.exe");
        return VKCF_OK;
    }
    if(argc==2 && !wcscmp(argv[1],L"--version")) {
        std::puts("Vulcan Code Framework 2.0.0-preview | ABI 1 | VVC RD30 + AV2 HME");
        return VKCF_OK;
    }
    if(argc==1 || !wcscmp(argv[1],L"--help"))
        std::puts("vkcf [--codec vvc] entrada salida.mkv [opciones] | --codecs | --version");
    auto app=cliPath();
    std::vector<wchar_t*> args{app.data()};
    const Codec* chosen=nullptr;
    for(int i=1;i<argc;++i) {
        if(wcscmp(argv[i],L"--codec")) { args.push_back(argv[i]); continue; }
        if(chosen || ++i>=argc) return VKCF_INVALID;
        chosen=findCodec(std::filesystem::path(argv[i]).u8string().c_str());
        if(!available(chosen)) {
            std::fputs("Codec no disponible. Consulte vkcf --codecs.\n",stderr);
            return VKCF_UNSUPPORTED;
        }
    }
    return dispatch(chosen?chosen:findCodec("vvc"),args);
} catch(...) { return VKCF_FAILED; }

int vkcf_encode_file(const vkcf_job_v1* j) try {
    if(!j || j->struct_size<sizeof(*j) || !j->codec) return VKCF_INVALID;
    auto c=findCodec(j->codec);
    if(!available(c)) return VKCF_UNSUPPORTED;
    if(!j->input || !*j->input || !j->output || !*j->output ||
       j->backend>VKCF_AV2_AUTO || !j->threads || j->threads>64 || j->qp>(c->run==vkcf_av2_main?255u:63u) ||
       j->start_seconds>=10000000 || j->duration_seconds>=1000000) return VKCF_INVALID;
    if(c->run==vkcf_av2_main){
        if(j->backend==VKCF_VULKAN_RD30)return VKCF_UNSUPPORTED;
        std::vector<std::wstring> av={cliPath(),std::filesystem::u8path(j->input).wstring(),
            std::filesystem::u8path(j->output).wstring(),L"--qp",std::to_wstring(j->qp),
            L"--inicio",std::to_wstring(j->start_seconds),L"--segundos",std::to_wstring(j->duration_seconds),
            L"--modo",j->backend==VKCF_AV2_HME?L"vulkan":j->backend==VKCF_AV2_AUTO?L"auto":L"cpu",
            L"--lp",std::to_wstring(j->threads<6?j->threads:6)};
        std::vector<wchar_t*> args;
        for(auto& v:av)args.push_back(v.data());
        return dispatch(c,args);
    }
    if(j->backend>VKCF_VULKAN_RD30)return VKCF_UNSUPPORTED;
    std::vector<std::wstring> a={cliPath(),std::filesystem::u8path(j->input).wstring(),
        std::filesystem::u8path(j->output).wstring(),L"--modo",j->backend?L"vulkan":L"cpu",
        L"--hilos",std::to_wstring(j->threads),L"--qp",std::to_wstring(j->qp),
        L"--inicio",std::to_wstring(j->start_seconds),L"--segundos",std::to_wstring(j->duration_seconds),
        L"--preset",L"faster",L"--flujo",L"--sin-perfil"};
    if(j->backend==VKCF_VULKAN_RD30) a.emplace_back(L"--rd30");
    std::vector<wchar_t*> args;
    for(auto& v:a) args.push_back(v.data());
    return dispatch(c,args);
} catch(...) { return VKCF_FAILED; }
