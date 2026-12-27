#include <vkcf/vkcf.h>
#include <filesystem>
#include <iostream>
#include <string>

// The application owns the UTF-8 buffers until vkcf_encode_file returns.
int wmain(int argc, wchar_t** argv) {
    if(vkcf_abi_version()!=VKCF_ABI_VERSION || !vkcf_has_codec("vvc"))
        return VKCF_UNSUPPORTED;
    if(argc==2 && std::wstring(argv[1])==L"--version") {
        std::cout<<"VKCF ABI "<<vkcf_abi_version()<<" / VVC\n";
        return VKCF_OK;
    }
    if(argc!=3) {
        std::cerr<<"encode input.mkv output.mkv\n";
        return VKCF_INVALID;
    }
    const auto input=std::filesystem::path(argv[1]).u8string();
    const auto output=std::filesystem::path(argv[2]).u8string();
    const vkcf_job_v1 job={sizeof(vkcf_job_v1),"vvc",input.c_str(),output.c_str(),
                          VKCF_VULKAN_RD30,8,30,0,4};
    return vkcf_encode_file(&job);
}
