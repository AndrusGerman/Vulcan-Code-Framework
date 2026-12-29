#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "media.hpp"
#include <windows.h>
#include <psapi.h>
#include "segment-memory.hpp"
#include "frame-session.hpp"
#include <sstream>
#include <deque>
#include <memory>
#include <chrono>
#include <vkcf/vkcf.h>
#include <nlohmann/json.hpp>
namespace {
// AV2 ST 2086 uses G/B/R order with chromaticity in 1/50000
// and luminance in 1/10000 cd/m2. Never supply invented values.
wstring pqOptions(const AVCodecParameters& v,string& mdcv,string& cll){
    require(v.field_order==AV_FIELD_PROGRESSIVE||v.field_order==AV_FIELD_UNKNOWN,"Interlaced PQ is unsupported");
    ostringstream opts;
    opts<<" -vkcf_pq 1 -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc -color_range tv"
        <<hex<<setfill('0');
    auto put=[&](AVRational r,unsigned scale,unsigned digits){
        require(r.den>0&&r.num>=0,"Bad HDR rational");
        uint64_t val=(uint64_t(r.num)*scale+r.den/2)/r.den;
        require(val<(uint64_t(1)<<(4*digits)),"HDR field overflow");
        opts<<setw(digits)<<val;
    };
    for(int i=0;i<v.nb_coded_side_data;i++){
        auto& sd=v.coded_side_data[i];
        if(sd.type==AV_PKT_DATA_MASTERING_DISPLAY_METADATA){
            require(sd.size>=sizeof(AVMasteringDisplayMetadata),"Short mastering metadata");
            const auto& m=*reinterpret_cast<const AVMasteringDisplayMetadata*>(sd.data);
            require(m.has_primaries&&m.has_luminance,"Incomplete mastering display");
            require(mdcv.empty(),"Duplicate mastering metadata");
            opts<<" -vkcf_mdcv ";
            for(int c:{1,2,0})for(int xy:{0,1})put(m.display_primaries[c][xy],50000,4);
            for(int xy:{0,1})put(m.white_point[xy],50000,4);
            put(m.max_luminance,10000,8);
            put(m.min_luminance,10000,8);
            const auto text=opts.str();
            mdcv.assign(text.end()-48,text.end());
        }else if(sd.type==AV_PKT_DATA_CONTENT_LIGHT_LEVEL){
            require(sd.size>=sizeof(AVContentLightMetadata),"Short content light metadata");
            const auto& l=*reinterpret_cast<const AVContentLightMetadata*>(sd.data);
            require(l.MaxCLL<=65535&&l.MaxFALL<=65535,"HDR light level overflow");
            require(cll.empty(),"Duplicate light metadata");
            opts<<" -vkcf_cll "<<setw(4)<<l.MaxCLL<<setw(4)<<l.MaxFALL;
            const auto text=opts.str();
            cll.assign(text.end()-8,text.end());
        }
    }
    const string options=opts.str();
    return wstring(options.begin(),options.end());
}
struct Pipe {
    HANDLE input=nullptr,output=nullptr,process=nullptr;
    uint64_t startCommit=0,lowCommit=UINT64_MAX,peakCommit=0,filled=0;
    void sampleChild(){
        PROCESS_MEMORY_COUNTERS m{};
        if(process&&K32GetProcessMemoryInfo(process,&m,sizeof(m)))
            peakCommit=std::max<uint64_t>(peakCommit,m.PeakPagefileUsage);
    }
    void sampleMemory(){
        sampleChild();
        MEMORYSTATUSEX m{};m.dwLength=sizeof(m);
        if(GlobalMemoryStatusEx(&m)){
            if(lowCommit==UINT64_MAX)startCommit=m.ullAvailPageFile;
            lowCommit=std::min<uint64_t>(lowCommit,m.ullAvailPageFile);
        }
    }
    [[noreturn]] void childError(const char* reason,DWORD winerr){
        sampleMemory();finish();
        DWORD code=0;GetExitCodeProcess(process,&code);
        ostringstream text;
        text<<reason<<" | exit=0x"<<hex<<code<<dec<<" | win32="<<winerr
            <<" | input_bytes="<<filled<<" | child_peak_commit_MiB="<<(peakCommit>>20);
        if(lowCommit!=UINT64_MAX)text<<" | free_commit_start_MiB="<<(startCommit>>20)
                                      <<" | free_commit_min_sample_MiB="<<(lowCommit>>20);
        throw runtime_error(text.str());
    }
    void seal(){
        if(output){CloseHandle(output);output=nullptr;}
        if(input){CloseHandle(input);input=nullptr;}
    }
    void finish(){
        seal();
        if(process){
            WaitForSingleObject(process,INFINITE);
            sampleChild();
        }
    }
    ~Pipe(){finish();if(process)CloseHandle(process);}
    void launch(const fs::path& exe,wstring cmd){
        sampleMemory();
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        require(CreatePipe(&input,&output,&sa,1<<20)&&SetHandleInformation(output,HANDLE_FLAG_INHERIT,0),"AV2 pipe");
        STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);
        startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput=input;
        SIZE_T size=0;InitializeProcThreadAttributeList(nullptr,1,0,&size);
        vector<unsigned char> attr(size);
        startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr.data());
        require(InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&size)!=0,"AV2 handles");
        PROCESS_INFORMATION pi{};
        // Preserve diagnostics when the caller redirects stderr to a log or
        // pipe. Do not inherit any other parent handles.
        HANDLE err=GetStdHandle(STD_ERROR_HANDLE),redirect=nullptr;
        if(err&&err!=INVALID_HANDLE_VALUE&&(GetFileType(err)==FILE_TYPE_PIPE||GetFileType(err)==FILE_TYPE_DISK))
            DuplicateHandle(GetCurrentProcess(),err,GetCurrentProcess(),&redirect,0,TRUE,DUPLICATE_SAME_ACCESS);
        HANDLE handles[]={input,redirect};
        startup.StartupInfo.hStdError=redirect;
        bool ok=UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
               handles,redirect?sizeof(handles):sizeof(input),nullptr,nullptr)&&CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,
               CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&startup.StartupInfo,&pi);
        if(redirect)CloseHandle(redirect);
        DeleteProcThreadAttributeList(startup.lpAttributeList);
        require(ok,"AV2 companion vkcf-ffmpeg.exe");
        process=pi.hProcess;CloseHandle(pi.hThread);CloseHandle(input);input=nullptr;
    }
    void write(const void* buf,size_t n){
        sampleMemory();
        auto b=static_cast<const uint8_t*>(buf);
        while(n){
            DWORD count=0;
            if(!WriteFile(output,b,DWORD(n),&count,nullptr))childError("SVT-AV2 input",GetLastError());
            if(!count)childError("SVT-AV2 input",ERROR_WRITE_FAULT);
            filled+=count;
            b+=count;n-=count;
        }
    }
};
void validateAv2(const nlohmann::json& j,unsigned mode){
    require(j.at("schema")==2 && j.at("mode")==mode,"AV2 profile");
    cout<<"HME | "<<j.at("gpu")<<" | gpu_regions="<<j.at("gpu_regions")
        <<" | consumed="<<j.at("gpu_consumed")<<" | audited="<<j.at("audited")
        <<" | errors="<<j.at("mismatches")<<" | failures="<<j.at("failures")<<endl;
    if(j.contains("cdef_gpu")&&(j.at("failures")!=0||j.at("mismatches")!=0))
        cerr<<"AV2 CDEF diagnostics | "<<j.at("cdef_gpu").dump()<<endl;
    if(j.contains("first_failure"))cerr<<"AV2 failure | "<<j.at("first_failure")<<endl;
    if(j.contains("tip_rows")&&(j.at("failures")!=0||j.at("mismatches")!=0))
        cerr<<"AV2 TIP verification | "<<j.at("tip_rows").dump()<<endl;
    require(j.at("mismatches")==0 && (mode<2||j.at("failures")==0),"AV2 GPU check failed");
    const bool isolatedCdef=mode==44||mode==45||mode==47||mode==48||mode==50||mode==51;
    if(mode>=65){
        const auto& warp=j.at("warp");
        require(warp.at("tiles")>0&&warp.at("errors")==0,"Missing affine analysis");
        if(mode>=69){
            require(warp.at("ref_tiles")>0&&warp.at("ref_errors")==0,"Missing reference classifications");
            if(mode==70)require(warp.at("ref_checked")==warp.at("ref_tiles")&&warp.at("ref_skipped")==0,"Reference audit");
        }
        if(mode==67||mode==70)require(warp.at("checked")==warp.at("tiles")&&warp.at("skipped")==0,"Affine audit");
        cout<<"AV2 warp | "<<warp.dump()<<endl;
    }else if(mode>=62){
        require(j.contains("screen")&&j.at("screen").at("queries")>0&&j.at("screen").at("errors")==0,"Missing MDS0 screen");
        if(mode==63)require(j.at("screen").at("checked")==j.at("screen").at("queries"),"MDS0 screen audit");
        cout<<"AV2 MDS0 | "<<j.at("screen").dump()<<endl;
    }else if(mode>=58){
        require(j.contains("center_gpu")&&j.at("center_gpu").at("used")>0&&j.at("center_gpu").at("errors")==0,
                "No verified reconstructed centers");
        if(mode>=60){
            const auto& v=j.at("center_gpu");
            require(v.at("half_pixels")>0&&v.at("half_errors")==0,"Missing or invalid half-pel results");
        }
    }
    unsigned isolation=0;
    if(mode==69||mode==71){
        char value[2]{};
        const auto count=GetEnvironmentVariableA("VKCF_AV2_CDEF_ISOLATE",value,2);
        require(!count||(count==1&&value[0]>='0'&&value[0]<='3'),"Bad CDEF isolation setting");
        if(count)isolation=unsigned(value[0]-'0');
    }
    require(j.contains("cdef_isolation")==bool(isolation),"Unexpected CDEF diagnostic mode");
    if(isolation){
        const auto& diag=j.at("cdef_isolation");
        require(diag.at("mode")==isolation&&j.at("stages").at("cdef").at("calls")>0&&
                (diag.at("map_queries")>0)==bool(isolation&1u)&&
                (diag.at("joint_queries")>0)==bool(isolation&2u)&&
                j.contains("cdef_gpu")==!(isolation&1u)&&j.contains("joint_gpu")==!(isolation&2u),
                "Incomplete CDEF diagnostic");
        cout<<"AV2 CDEF diagnostic only | "<<diag.dump()<<endl;
    }
    if(mode>=44&&!(isolation&1u)){
        require(j.contains("cdef_gpu")&&j.at("cdef_gpu").at("used")>0&&j.at("cdef_gpu").at("errors")==0,"Missing or invalid CDEF results");
        if(mode>=47)require(j.at("cdef_gpu").at("luma_scores")>0&&j.at("cdef_gpu").at("luma_errors")==0,"No reliable CDEF luma scores");
        if(mode>=50)require(j.at("cdef_gpu").at("chroma_scores")>0&&j.at("cdef_gpu").at("chroma_errors")==0,"Missing CDEF chroma scores");
        cout<<"AV2 CDEF | "<<j.at("cdef_gpu").dump()<<endl;
    }
    if(mode>=20&&!isolatedCdef){
        require(j.contains("open_me")&&j.at("open_me").at("frames")>0,"Missing Vulkan ME results");
        const auto& me=j.at("open_me");
        require(me.at("pending")==0,"Unconsumed Vulkan ME tables");
        if(mode>=39){
            require(me.at("probe_costs")>0,"Missing subpel costs");
            if(mode==41)require(me.at("probe_checked")>0&&me.at("probe_errors")==0,"Subpel audit");
        }else if(mode>=34&&mode<=36){
            require(me.at("direction_costs")>0,"No direction costs");
            if(mode==36)require(me.at("directions_checked")>0&&me.at("direction_errors")==0,"Direction audit");
        }else if(mode>=31&&mode<=33){
            require(me.at("pair_costs")>0,"No compound predictions");
            if(mode==33)require(me.at("pairs_checked")>0&&me.at("pair_differences")==0,"Pair audit");
        }
        if(mode==20||mode==27||mode==30||mode==33||mode==36||mode==41)require(me.at("checked")>0&&me.at("differences")==0&&me.at("tree_checked")>0&&
                             me.at("tree_differences")==0,"Incomplete ME audit");
        else require(me.at("accepted")>0,"No Vulkan ME consumed");
        cout<<"AV2 open ME | "<<me.dump()<<endl;
    }
    if(mode==14||mode==15||(mode>=28&&mode<=30)||mode==53||mode==55||mode==57||mode==64||mode==66||mode==71){
        require(j.contains("tf_gpu")&&j.at("tf_gpu").at("calls")>0,"No GPU temporal results");
        if(mode==15||mode==30)require(j.at("tf_gpu").at("checked")>0&&j.at("tf_gpu").at("differences")==0,"Incomplete temporal audit");
        cout<<"AV2 temporal | "<<j.at("tf_gpu").dump()<<endl;
    }
    if(mode>=9&&!isolatedCdef){
        require(j.contains("gdf")&&j.at("gdf").at("units")>0,"No GPU GDF results");
        if(mode==10)require(j.at("audited")==j.at("gdf").at("units"),"Incomplete GDF audit");
        cout<<"GDF | "<<j.at("gdf").dump()<<endl;
    }
    if((mode>=4&&mode<=8)||(mode>=11&&mode!=21&&!isolatedCdef)){
        require(j.contains("field")&&j.at("field").at("cells")>0,"No GPU field results");
        if(mode==5)require(j.at("audited")==j.at("field").at("cells"),"Incomplete field audit");
        cout<<"AV2 field | "<<j.at("field").dump()<<endl;
    }
}
#include "segments.hpp"
unsigned number(const wstring& s,unsigned limit){
    require(!s.empty()&&s.find_first_not_of(L"0123456789")==wstring::npos,"AV2 numeric option");
    auto n=stoul(s);require(n<=limit,"AV2 out of range");return n;
}
}
int vkcf_av2_main(int argc,wchar_t** argv)try{
    if(argc<3){
        cout<<"vkcf --codec av2 input output.ivf [--crf 100] [--preset 5] [--lp 3] [--mini-gop 16] [--segundos 4] [--vk-direct] [--av2-frames] [--lote frames --sesiones 1..4] [--modo cpu|auto|vulkan|auditar|campo|auditar-campo|sprint|arbol|arbol-rapido|gdf|auditar-gdf|fusion|ritmo|turbo|temporal|auditar-temporal|macro|macro-inter|vector|vector-rapido|auditar-me|me|macro-me|unificado|unificado-rapido|guiado|guiado-rapido|auditar-guia|flujo|flujo-rapido|auditar-flujo|pares|pares-rapido|auditar-pares|angulos|angulos-rapido|auditar-angulos|equilibrio|equilibrio-rapido|precision|precision-rapida|auditar-precision|hojas|hojas-rapido|cdef|auditar-cdef|precision-cdef|cdef-luma|auditar-luma|precision-luma|cdef-yuv|auditar-yuv|precision-yuv|flujo-yuv|ranking|ranking-flujo|anclas|anclas-flujo|centro|auditar-centro|medio|auditar-medio|criba|auditar-criba|criba-flujo|afin|afin-flujo|auditar-afin|afin-rapido|dual|auditar-dual|dual-flujo] [--perfil]\n";
        return argc==2&&wstring(argv[1])==L"--help"?VKCF_OK:VKCF_INVALID;
    }
    auto exe=fs::path(argv[0]).parent_path()/L"vkcf-ffmpeg.exe";
    bool frameApi=false;
    Options o;
    o.src=fs::absolute(argv[1]);o.dst=fs::absolute(argv[2]);o.threads=4;
    unsigned crf=100,speed=5,lp=3;bool constant=false,profile=false;
    unsigned mode=0,chunk=0,workers=1,miniGop=0;
    for(int i=3;i<argc;++i){
        wstring k=argv[i];
        if(k==L"--av2-frames"){frameApi=true;continue;}
        if(k==L"--perfil"){profile=true;continue;}
        if(k==L"--vk-direct"){o.vkdecode=o.directVk=true;continue;}
        if(++i==argc)return VKCF_INVALID;
        wstring value=argv[i];
        if(k==L"--inicio")o.start=number(value,9999999);
        else if(k==L"--segundos")o.seconds=number(value,999999);
        else if(k==L"--preset")speed=number(value,5);
        else if(k==L"--lp")lp=number(value,6);
        else if(k==L"--mini-gop"){
            miniGop=number(value,16);
            require(miniGop==16,"AV2 compact mini-GOP must be 16");
        }
        else if(k==L"--lote"){chunk=number(value,1000000);require(chunk>=16,"AV2 minimum chunk: 16 frames");}
        else if(k==L"--sesiones"){workers=number(value,4);require(workers,"AV2 worker count");}
        else if(k==L"--crf"||k==L"--qp"){constant=k==L"--qp";crf=number(value,255);}
        else if(k==L"--modo"){
            if(value==L"cpu")mode=0;
            else if(value==L"auto")mode=1;
            else if(value==L"vulkan")mode=2;
            else if(value==L"auditar")mode=3;
            else if(value==L"campo")mode=4;
            else if(value==L"auditar-campo")mode=5;
            else if(value==L"sprint")mode=6;
            else if(value==L"arbol")mode=7;
            else if(value==L"arbol-rapido")mode=8;
            else if(value==L"gdf")mode=9;
            else if(value==L"auditar-gdf")mode=10;
            else if(value==L"fusion")mode=11;
            else if(value==L"ritmo")mode=12;
            else if(value==L"turbo")mode=13;
            else if(value==L"temporal")mode=14;
            else if(value==L"auditar-temporal")mode=15;
            else if(value==L"macro")mode=16;
            else if(value==L"macro-inter")mode=17;
            else if(value==L"vector")mode=18;
            else if(value==L"vector-rapido")mode=19;
            else if(value==L"auditar-me")mode=20;
            else if(value==L"me")mode=21;
            else if(value==L"macro-me")mode=22;
            else if(value==L"unificado")mode=23;
            else if(value==L"unificado-rapido")mode=24;
            else if(value==L"guiado")mode=25;
            else if(value==L"guiado-rapido")mode=26;
            else if(value==L"auditar-guia")mode=27;
            else if(value==L"flujo")mode=28;
            else if(value==L"flujo-rapido")mode=29;
            else if(value==L"auditar-flujo")mode=30;
            else if(value==L"pares")mode=31;
            else if(value==L"pares-rapido")mode=32;
            else if(value==L"auditar-pares")mode=33;
            else if(value==L"angulos")mode=34;
            else if(value==L"angulos-rapido")mode=35;
            else if(value==L"auditar-angulos")mode=36;
            else if(value==L"equilibrio")mode=37;
            else if(value==L"equilibrio-rapido")mode=38;
            else if(value==L"precision")mode=39;
            else if(value==L"precision-rapida")mode=40;
            else if(value==L"auditar-precision")mode=41;
            else if(value==L"hojas")mode=42;
            else if(value==L"hojas-rapido")mode=43;
            else if(value==L"cdef")mode=44;
            else if(value==L"auditar-cdef")mode=45;
            else if(value==L"precision-cdef")mode=46;
            else if(value==L"cdef-luma")mode=47;
            else if(value==L"auditar-luma")mode=48;
            else if(value==L"precision-luma")mode=49;
            else if(value==L"cdef-yuv")mode=50;
            else if(value==L"auditar-yuv")mode=51;
            else if(value==L"precision-yuv")mode=52;
            else if(value==L"flujo-yuv")mode=53;
            else if(value==L"ranking")mode=54;
            else if(value==L"ranking-flujo")mode=55;
            else if(value==L"anclas")mode=56;
            else if(value==L"anclas-flujo")mode=57;
            else if(value==L"centro")mode=58;
            else if(value==L"auditar-centro")mode=59;
            else if(value==L"medio")mode=60;
            else if(value==L"auditar-medio")mode=61;
            else if(value==L"criba")mode=62;
            else if(value==L"auditar-criba")mode=63;
            else if(value==L"criba-flujo")mode=64;
            else if(value==L"afin")mode=65;
            else if(value==L"afin-flujo")mode=66;
            else if(value==L"auditar-afin")mode=67;
            else if(value==L"afin-rapido")mode=68;
            else if(value==L"dual")mode=69;
            else if(value==L"auditar-dual")mode=70;
            else if(value==L"dual-flujo")mode=71;
            else return VKCF_INVALID;
        }
        else return VKCF_UNSUPPORTED;
    }
    if(!frameApi&&!fs::is_regular_file(exe))return VKCF_UNSUPPORTED;
    require(!frameApi||!chunk,"AV2 --av2-frames requires a continuous stream");
    require(o.dst.extension()==L".ivf"&&!fs::exists(o.dst),"AV2 needs a new .ivf output");
    auto result=fs::path(o.dst).replace_extension(L".json");
    require(!profile||!fs::exists(result),"AV2 report exists");
    require(chunk||workers==1,"AV2 --sesiones needs --lote");
    Decoder d(o);d.fastInput=true;
    int w=d.in.v->codecpar->width,h=d.in.v->codecpar->height;
    require(w>=64&&h>=64&&w<=8192&&h<=8192&&!((w|h)&1),"AV2 dimensions");
    require(d.in.v->codecpar->color_trc==AVCOL_TRC_UNSPECIFIED||
            d.in.v->codecpar->color_trc==AVCOL_TRC_BT709||
            (d.in.v->codecpar->color_trc==AVCOL_TRC_SMPTE2084 &&
             d.in.v->codecpar->color_primaries==AVCOL_PRI_BT2020 &&
             d.in.v->codecpar->color_space==AVCOL_SPC_BT2020_NCL &&
             d.in.v->codecpar->color_range==AVCOL_RANGE_MPEG),"AV2 requires SDR or limited-range BT.2020 PQ");
    const bool pq=d.in.v->codecpar->color_trc==AVCOL_TRC_SMPTE2084;
    string mdcv,cll;
    const wstring color=pq?pqOptions(*d.in.v->codecpar,mdcv,cll):L"";
    if(pq)wcout<<L"AV2 PQ"<<color<<endl;
    fs::create_directories(o.dst.parent_path());
    struct Temp {
        fs::path dir;
        ~Temp(){error_code ec;fs::remove(dir/L"video.ivf",ec);fs::remove(dir/L"me.json",ec);fs::remove(dir,ec);}
    };
    auto dir=o.dst.parent_path()/(L"vkcf-av2-"+to_wstring(Clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir),"AV2 temporary directory");
    Temp cleanup{dir};
    auto tmp=dir/L"video.ivf";
    auto stats=dir/L"me.json";
    auto command=[&](const fs::path& reportPath,const fs::path& videoPath){
        return L"\""+exe.wstring()+L"\" -nostdin -v error -f rawvideo -video_size "+to_wstring(w)+L"x"+to_wstring(h)+
        L" -framerate "+to_wstring(d.in.fps.num)+L"/"+to_wstring(d.in.fps.den)+
        // rawvideo carries no color tags. Set them on the input as well as
        // the output so FFmpeg does not convert PQ through RGB.
        L" -pixel_format yuv420p10le"+
        (pq?L" -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc -color_range tv":L"")+
        L" -i pipe:0 -an -c:v libsvtav2 -preset "+to_wstring(speed)+
        (constant?L" -qp ":L" -crf ")+to_wstring(crf)+L" -svtav2-params lp="+to_wstring(lp)+
        (miniGop==16 ? L":hierarchical-levels=4" : L"")+color+L" -vkcf_me "+to_wstring(mode)+L" -vkcf_report \""+reportPath.wstring()+L"\" -f ivf \""+videoPath.wstring()+L"\"";
    };
    Pipe pipe;
    using Timer=std::chrono::steady_clock;
    auto elapsed=[](Timer::time_point t){return std::chrono::duration<double,std::milli>(Timer::now()-t).count();};

    double decodeMs=0,feedMs=0;
    FrameSession direct;
    uint64_t borrowedFrames=0;
    vector<int16_t> pixels(frameApi?0:size_t(w)*h*3/2);
    vvencYUVBuffer frame{};
    size_t pos=0;
    for(int k=0;k<3;++k){
        auto& p=frame.planes[k];
        p.width=p.stride=w>>int(k!=0);p.height=h>>int(k!=0);
        p.ptr=frameApi?nullptr:pixels.data()+pos;pos+=size_t(p.width)*p.height;
    }
    const auto goal=llround(av_q2d(d.in.fps)*o.seconds);
    auto cancel=_wgetenv(L"VULKANVVC_CANCEL");
    auto check=[&]{require(!cancel||!*cancel||!fs::exists(cancel),"Cancelado");};
    if(chunk){
        auto next=[&]{return (!goal||d.n<goal)&&d.next(&frame);};
        av2Segments(chunk,workers,mode,lp,exe,dir,tmp,stats,pixels,goal,profile,next,check,command);
        check();
        if(profile)require(MoveFileW(stats.c_str(),result.c_str())!=0,"AV2 segment report publish");
        require(MoveFileW(tmp.c_str(),o.dst.c_str())!=0,"AV2 segment output publish");
        cout<<"SVT-AV2 | "<<d.n<<" frames | independent segments | IVF video only\n";
        return VKCF_OK;
    }
    const auto started=Timer::now();
    if(frameApi){
        pipe.sampleMemory();
        direct.open({sizeof(VkcfAv2FramesConfig),w,h,d.in.fps.num,d.in.fps.den,int(speed),int(crf),
                     int(constant),int(lp),int(miniGop),int(mode),int(pq),
                     mdcv.empty()?nullptr:mdcv.c_str(),cll.empty()?nullptr:cll.c_str(),nullptr,nullptr},stats,tmp);
    }else pipe.launch(exe,command(stats,tmp));
    const double launchMs=elapsed(started);
    while(!goal||d.n<goal){
        auto t=Timer::now();
        if(frameApi)direct.prepare(frame);
        AVFrame* borrowed=nullptr;
        bool ready=d.next(&frame,frameApi?&borrowed:nullptr);
        decodeMs+=elapsed(t);
        if(!ready)break;
        check();
        t=Timer::now();
        if(frameApi){pipe.sampleMemory();direct.submit(borrowed);borrowedFrames+=borrowed!=nullptr;}
        else pipe.write(pixels.data(),pixels.size()*2);
        feedMs+=elapsed(t);
    }
    const auto drain=Timer::now();
    if(frameApi)direct.finish();
    else pipe.finish();
    const double drainMs=elapsed(drain),spanMs=elapsed(started);
    if(!frameApi){
        DWORD rc=1;
        if(!GetExitCodeProcess(pipe.process,&rc))pipe.childError("SVT-AV2 status",GetLastError());
        if(rc||!d.n)pipe.childError("SVT-AV2 incomplete",0);
    }
    require(!goal||goal==d.n,"Input shorter than requested duration. Use --segundos 0 for the whole input.");
    ifstream file(tmp,ios::binary);char header[32]{};
    require(file.read(header,32)&&!memcmp(header,"DKIF",4)&&!memcmp(header+8,"AV02",4)&&fs::file_size(tmp)>44,"Invalid AV2 IVF");
    file.close();
    check();
    nlohmann::json j;
    {ifstream report(stats);report>>j;}
    validateAv2(j,mode);
    if(profile){
        auto& h=j["host_timing"];
        h={{"launch_ms",launchMs},{"decode_ms",decodeMs},{"feed_ms",feedMs},
           {"drain_ms",drainMs},{"span_ms",spanMs}};
        h["requested_mini_gop"]=miniGop;
        h["frame_api"]=frameApi;
        if(frameApi){
            PROCESS_MEMORY_COUNTERS m{};
            require(K32GetProcessMemoryInfo(GetCurrentProcess(),&m,sizeof(m)),"AV2 host memory");
            h["borrowed_frames"]=borrowedFrames;
            h["converted_frames"]=d.n-borrowedFrames;
            h["process_peak_commit"]=m.PeakPagefileUsage;
            h["process_peak_working_set"]=m.PeakWorkingSetSize;
        }else h["child_peak_commit"]=pipe.peakCommit;
        if(pipe.lowCommit!=UINT64_MAX){
            h["free_commit_start"]=pipe.startCommit;
            h["free_commit_min_feed"]=pipe.lowCommit;
        }
        FILETIME birth{},exitTime{},kernel{},user{};
        if(!frameApi&&GetProcessTimes(pipe.process,&birth,&exitTime,&kernel,&user)){
            auto ticks=[](FILETIME v){return (uint64_t(v.dwHighDateTime)<<32)|v.dwLowDateTime;};
            auto cpu=ticks(kernel)+ticks(user);
            h["child_cpu_ms"]=cpu/1e4;
            if(ticks(exitTime)>ticks(birth))h["child_cores"]=double(cpu)/(ticks(exitTime)-ticks(birth));
        }
        ofstream report(stats,ios::trunc);
        report<<j.dump(2)<<'\n';
        report.close();
        require(report.good(),"AV2 profile write");
        fs::rename(stats,result);
    }
    fs::rename(tmp,o.dst);
    cout<<"SVT-AV2 | "<<d.n<<" frames | direct_vk_frames="<<d.directFrames<<" | IVF video only\n";
    return VKCF_OK;
}catch(const exception& e){cerr<<e.what()<<endl;return VKCF_FAILED;}
