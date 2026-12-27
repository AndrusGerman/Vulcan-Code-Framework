#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <commctrl.h>
#include <string>
#include <filesystem>
#include <vector>
#include <algorithm>
#include <stdexcept>
using namespace std;
namespace fs=std::filesystem;
namespace {
HWND codec,me,level,lp,avPreset,avDecoder,hint,qualityLabel;
HWND win,source,dest,mode,decoder,quality,threads,parts,rangeBox,startBox,preset,output,status,bar;
HFONT normal,bold,title;
COLORREF bg=RGB(16,24,34),ink=RGB(238,244,251),muted=RGB(171,191,209),mint=RGB(102,232,192);
HBRUSH background=CreateSolidBrush(bg);
HANDLE child=nullptr,reader=nullptr;
fs::path root,cancelFlag,last;
wstring smokeInput,smokeOutput;
bool stopping=false;
int scale=96;
int px(int n){return MulDiv(n,scale,96);}
enum {Open=101,Save,Start,Stop,Folder,Report,Mode,Range,Codec};
HWND add(const wchar_t* cls,const wchar_t* text,int x,int y,int w,int h,DWORD style=0,int id=0,HFONT f=nullptr){
    auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,px(x),px(y),px(w),px(h),win,
        (HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
    SendMessageW(c,WM_SETFONT,(WPARAM)(f?f:normal),TRUE);
    return c;
}
HWND label(const wchar_t* s,int x,int y,int w,int h=21,HFONT f=nullptr){
    return add(L"STATIC",s,x,y,w,h,SS_NOPREFIX,0,f);
}
HWND edit(int x,int y,int w){return add(L"EDIT",L"",x,y,w,27,WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL);}
void button(const wchar_t* s,int x,int y,int w,int id){
    add(L"BUTTON",s,x,y,w,32,BS_OWNERDRAW|WS_TABSTOP,id,bold);
}
HWND choice(const wchar_t* caption,int x,int y,int w,initializer_list<const wchar_t*> values,int sel=0,int id=0){
    auto cap=label(caption,x,y,w);
    if(x==610&&y==245)qualityLabel=cap;
    auto c=add(L"COMBOBOX",L"",x,y+23,w,220,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,id);
    for(auto v:values)SendMessageW(c,CB_ADDSTRING,0,(LPARAM)v);
    SendMessageW(c,CB_SETCURSEL,sel,0);
    return c;
}
wstring text(HWND h){
    wstring s(GetWindowTextLengthW(h)+1,L'\0');
    s.resize(GetWindowTextW(h,s.data(),int(s.size())));return s;
}
int indexOf(HWND c){return int(SendMessageW(c,CB_GETCURSEL,0,0));}
void line(const wstring& msg){
    if(GetWindowTextLengthW(output)>30000)SetWindowTextW(output,L"");
    SendMessageW(output,EM_SETSEL,-1,-1);
    SendMessageW(output,EM_REPLACESEL,0,(LPARAM)(msg+L"\r\n").c_str());
}
bool av2(){return indexOf(codec)==1;}
void refresh(){
    bool idle=!child;
    for(auto c:{source,dest,mode,decoder,quality,threads,rangeBox,preset,startBox})EnableWindow(c,idle);
    for(int id:{Open,Save,Start})EnableWindow(GetDlgItem(win,id),idle);
    EnableWindow(codec,idle);
    for(auto c:{mode,decoder,quality,threads,preset})ShowWindow(c,av2()?SW_HIDE:SW_SHOW);
    for(auto c:{me,level,lp,avPreset,avDecoder}){
        EnableWindow(c,idle);
        ShowWindow(c,av2()?SW_SHOW:SW_HIDE);
    }
    SetWindowTextW(qualityLabel,av2()?L"Calidad · CRF":L"Calidad · QP");
    SetWindowTextW(hint,av2()?L"AV2 · SDR de 10 bits · Solo vídeo IVF e informe JSON. Vulkan HME es experimental.":
        L"Un QP menor conserva más detalle. Varios segmentos reinician la predicción en cada corte.");
    bool allow=idle&&!av2()&&(indexOf(mode)==0||indexOf(mode)==2||(indexOf(mode)>=4&&indexOf(mode)<6));
    bool bank=indexOf(mode)==6;
    EnableWindow(decoder,idle&&!bank);
    if(!av2()&&indexOf(mode)==12)SendMessageW(rangeBox,CB_SETCURSEL,0,0);
    EnableWindow(rangeBox,idle&&(av2()||(!bank&&indexOf(mode)!=12)));
    if(bank&&!av2()){
        if(SendMessageW(decoder,CB_GETCOUNT,0,0)==3)SendMessageW(decoder,CB_ADDSTRING,0,(LPARAM)L"CPU y NVDEC");
        SendMessageW(decoder,CB_SETCURSEL,3,0);
        SendMessageW(rangeBox,CB_SETCURSEL,0,0);
    }else if(SendMessageW(decoder,CB_GETCOUNT,0,0)==4){
        SendMessageW(decoder,CB_DELETESTRING,3,0);
        SendMessageW(decoder,CB_SETCURSEL,0,0);
    }
    if(indexOf(mode)>=6||indexOf(mode)==1||indexOf(mode)==3)SendMessageW(parts,CB_SETCURSEL,0,0);
    EnableWindow(parts,allow);
    EnableWindow(GetDlgItem(win,Stop),!idle&&!stopping);
    for(int id:{Folder,Report})EnableWindow(GetDlgItem(win,id),idle&&!last.empty());
}
void setSource(const wstring& file){
    if(child)return;
    SetWindowTextW(source,file.c_str());
    fs::path p=file, target;
    for(int i=0;i<9999;i++){
        target=p.parent_path()/(p.stem().wstring()+(av2()?L".AV2":L".H266")+(i?L"."+to_wstring(i):L"")+(av2()?L".ivf":L".mkv"));
        bool free=!fs::exists(target);
        for(auto ext:{L".mkv",L".html",L".json",L".csv"})if(fs::exists(fs::path(target).replace_extension(ext)))free=false;
        if(free)break;
    }
    SetWindowTextW(dest,target.c_str());
    last.clear();refresh();
}
void browse(bool save){
    wchar_t path[32768]{};
    OPENFILENAMEW o{sizeof(o)};o.hwndOwner=win;o.lpstrFile=path;o.nMaxFile=32768;
    o.lpstrFilter=save?(av2()?L"AV2 IVF\0*.ivf\0":L"Matroska\0*.mkv\0"):L"Vídeo\0*.mkv;*.mp4;*.mov;*.m4v;*.webm;*.avi\0Todos\0*.*\0";
    o.lpstrDefExt=av2()?L"ivf":L"mkv";o.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?0:OFN_FILEMUSTEXIST);
    if(save){if(GetSaveFileNameW(&o))SetWindowTextW(dest,path);}
    else if(GetOpenFileNameW(&o))setSource(path);
}
void launch(){
    fs::path in=text(source),out=text(dest);
    if(!fs::is_regular_file(in)||!out.is_absolute()||fs::exists(out)||out.extension()!=(av2()?L".ivf":L".mkv")||out.wstring().find(L'"')!=wstring::npos)
        throw runtime_error("Selecciona un vídeo y un destino nuevo con la extensión del códec.");
    for(auto ext:{L".mkv",L".html",L".json",L".csv"})
        if(fs::exists(fs::path(out).replace_extension(ext)))throw runtime_error("Ya existe el destino o un informe. Elige otro nombre.");
    auto start=text(startBox);
    if(start.empty()||start.size()>7||start.find_first_not_of(L"0123456789")!=wstring::npos)
        throw runtime_error("Escribe el inicio en segundos enteros.");
    auto exe=root/L"vkcf.exe";
    const wchar_t* modes[]={L"cpu",L"auto",L"vulkan",L"comparar",L"vulkan",L"vulkan",L"banco",L"auto",L"comparar",L"vulkan",L"vulkan",L"comparar",L"trio",L"vulkan",L"comparar",L"vulkan",L"comparar",L"comparar",L"vulkan",L"vulkan",L"vulkan",L"comparar",L"comparar",L"comparar",L"comparar",L"comparar",L"cpu",L"vulkan",L"comparar",L"vulkan",L"comparar",L"vulkan",L"comparar",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"comparar",L"vulkan",L"vulkan",L"vulkan",L"comparar",L"vulkan",L"comparar",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan",L"vulkan"};
    static_assert(sizeof(modes)/sizeof(*modes)==91);
    const wchar_t* dec[]={L" --nvdec",L"",L" --vk-decode",L""};
    const wchar_t* lengths[]={L"4",L"15",L"60",L"0"};
    int m=indexOf(mode);
    if(m<0 || unsigned(m)>=sizeof(modes)/sizeof(*modes))throw runtime_error("Perfil no válido");
    wstring args;
    if(av2()){
        const wchar_t* opts[]={L"cpu",L"auto",L"vulkan",L"auditar"};
        int selected=indexOf(me);
        if(selected<0||selected>3)throw runtime_error("Selecciona el modo de búsqueda.");
        args=L"\""+exe.wstring()+L"\" --codec av2 \""+in.wstring()+L"\" \""+out.wstring()+
            L"\" --perfil --modo "+opts[selected]+L" --preset "+text(avPreset)+
            L" --lp "+text(lp)+L" --crf "+text(level)+L" --inicio "+start+
            L" --segundos "+lengths[indexOf(rangeBox)]+(indexOf(avDecoder)?L" --vk-direct":L"");
    }else{
    args=L"\""+exe.wstring()+L"\" \""+in.wstring()+L"\" \""+out.wstring()+L"\" --modo "+modes[m]
        +dec[indexOf(decoder)]+L" --qp "+text(quality)+L" --hilos "+text(threads)+L" --preset "+text(preset)
        +L" --inicio "+start+L" --segundos "+lengths[indexOf(rangeBox)]+L" --segmentos "+text(parts)
        +L" --flujo";
    if(m!=8)args+=L" --sin-perfil";
    if(m>=8&&m<12)args+=L" --tz-jerarquia --tz-min 128 --tz-imagen 32 --tz-limite 0";
    else if(m==72||m==73)args+=m==72?L" --mctf24":L" --auditar24";
    else if(m==89||m==90)args+=m==89?L" --rd30":L" --auditar30 --medir30";
    else if(m==87||m==88)args+=m==87?L" --rd29":L" --auditar29";
    else if(m==85||m==86)args+=m==85?L" --rd28":L" --auditar28";
    else if(m>=82&&m<=84)args+=m==82?L" --rd27":m==83?L" --rd27-rapido":L" --auditar27";
    else if(m==81)args+=L" --rd26 --politica26 4";
    else if(m>=78&&m<=80)args+=m==78?L" --rd26":m==79?L" --rd26 --politica26 3":L" --auditar26";
    else if(m==75||m==76||m==77)args+=m==75?L" --mctf25":m==76?L" --auditar25":L" --rd25";
    else if(m==74)args+=L" --mctf24 --rd22 --nivel17 2 --lotes173 1024 --dmvr 2048 --fuerza20 3";
    else if(m==70||m==71)args+=m==70?L" --mctf23":L" --auditar23";
    else if(m==17)args+=L" --campo --repetir 2";
    else if(m==43)args+=L" --verificar-pool16";
    else if(m==44)args+=L" --pool16";
    else if(m==45)args+=L" --intensivo16";
    else if(m==46)args+=L" --rapido16";
    else if(m==47)args+=L" --sprint16";
    else if(m==48)args+=L" --balance17";
    else if(m==49)args+=L" --balance17 --nivel17 3";
    else if(m==50)args+=L" --balance17 --lotes173 1024 --dmvr 2048";
    else if(m==51)args+=L" --balance17 --nivel17 3 --lotes173 2048 --dmvr 2048";
    else if(m==52)args+=L" --rd18 --lotes173 1024 --dmvr 2048";
    else if(m>=58&&m<=69){
        args+=m>=66?L" --rd22":m>=62?L" --rd21":L" --rd20";
        args+=(m&1)?L" --nivel17 3 --lotes173 2048 --dmvr 2048":L" --nivel17 2 --lotes173 1024 --dmvr 2048";
        if(((m-58)%4)>=2)args+=L" --fuerza20 3";
    }
    else if(m==54||m==55||m==56||m==57){
        args+=m>=56?L" --rd19-rapido":L" --rd19";
        args+=(m&1)?L" --nivel17 3 --lotes173 2048 --dmvr 2048":L" --nivel17 2 --lotes173 1024 --dmvr 2048";
    }
    else if(m==53)args+=L" --rd18 --nivel17 3 --lotes173 2048 --dmvr 2048";
    else if(m==41||m==42)args+=L" --hibrido15";
    else if(m==37||m==38)args+=L" --autonomo";
    else if(m==39||m==40)args+=L" --autonomo --cache-vram "+to_wstring(m==39?16:32);
    else if(m==32||m==33)args+=L" --multi";
    else if(m>=34&&m<=36)args+=L" --multi --cache-vram "+to_wstring(4+2*(m-34));
    else if(m==30||m==31)args+=L" --persistente";
    else if(m==28||m==29)args+=L" --cotas";
    else if(m==25||m==27)args+=L" --regional";
    else if(m==26)args+=L" --regional-cpu";
    else if(m==24)args+=L" --adaptativo 8";
    else if(m==23)args+=L" --continuo 16";
    else if(m==22)args+=L" --lotes 0";
    else if(m==21)args+=L" --directo 512";
    else if(m==20)args+=L" --plan7 --energia";
    else if(m==19)args+=L" --escenas --energia";
    else if(m==18)args+=L" --campo-turbo";
    else if(m==16)args+=L" --inter-denso --tz-min 1024 --tz-imagen 20 --tz-limite 0 --repetir 2";
    else if(m>=14)args+=(m==14?L" --inter --tz-min 1024 --tz-imagen 32 --tz-limite 0 --repetir 2":L" --inter-vram --tz-min 1024 --tz-imagen 32 --tz-limite 0");
    else args+=L" --raster-simd";
    if(m>=10&&m<12)args+=L" --subpel 128 --tr8 128 --tr16 128 --fusion --dinamico --cuadros 4";
    if(m==13)args+=L" --franjas 32 --dinamico";
    if(m==7)args+=L" --ajustar-rtx --repetir 2";
    if(m!=0&&m<8)args+=L" --dinamico";
    if(m==4)args+=L" --piramide 32";
    if(m==5)args+=L" --vram";
    if(m==1)args+=L" --repetir 2";
    }
    cancelFlag=fs::temp_directory_path()/(L"vv-stop-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(GetTickCount64())+L".tmp");
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE writer=nullptr;
    if(!CreatePipe(&reader,&writer,&sa,0))throw runtime_error("Error al crear el canal.");
    SetHandleInformation(reader,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdError=si.hStdOutput=writer;si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    SetEnvironmentVariableW(L"VULKANVVC_CANCEL",cancelFlag.c_str());
    BOOL started=CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,root.c_str(),&si,&pi);
    SetEnvironmentVariableW(L"VULKANVVC_CANCEL",nullptr);CloseHandle(writer);
    if(!started){CloseHandle(reader);throw runtime_error("No se pudo iniciar el conversor.");}
    child=pi.hProcess;CloseHandle(pi.hThread);last.clear();stopping=false;
    SetWindowTextW(output,L"");line(L"Destino   "+out.filename().wstring());
    SetWindowTextW(status,av2()?L"Convirtiendo a AV2…":m==1?L"Seleccionando perfil y convirtiendo…":L"Convirtiendo a H.266…");
    SendMessageW(bar,PBM_SETMARQUEE,TRUE,30);SetTimer(win,1,150,nullptr);refresh();
}
void poll(){
    DWORD n=0;char buf[4097];
    while(PeekNamedPipe(reader,nullptr,0,nullptr,&n,nullptr)&&n){
        if(!ReadFile(reader,buf,min<DWORD>(4096,n),&n,nullptr)||!n)break;
        buf[n]=0;wstring s(n+1,0);
        MultiByteToWideChar(CP_UTF8,0,buf,-1,s.data(),int(s.size()));
        s.resize(wcslen(s.c_str()));while(!s.empty()&&(s.back()==10||s.back()==13))s.pop_back();
        if(!s.empty())line(s);
    }
    if(WaitForSingleObject(child,0)!=WAIT_OBJECT_0)return;
    DWORD code=1;GetExitCodeProcess(child,&code);CloseHandle(child);CloseHandle(reader);child=nullptr;
    KillTimer(win,1);SendMessageW(bar,PBM_SETMARQUEE,FALSE,0);
    if(!code)last=text(dest);
    SetWindowTextW(status,!code?L"Conversión verificada":stopping?L"Conversión cancelada":L"Error de conversión · revisa el registro");
    if(stopping){error_code ec;fs::remove(cancelFlag,ec);}
    refresh();
    if(!smokeInput.empty())PostQuitMessage(int(code));
}
void init(){
    auto font=[](int size,int weight){return CreateFontW(-px(size),0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");};
    normal=font(15,400);bold=font(15,600);title=font(32,700);
    label(L"VKCF",28,16,264,45,title);
    label(L"STUDIO     /     2.0.0-preview",574,31,190,22,bold);
    codec=add(L"COMBOBOX",L"",30,60,330,140,WS_TABSTOP|CBS_DROPDOWNLIST,Codec);
    for(auto name:{L"VVC / H.266   ·   MKV",L"SVT-AV2   ·   IVF   ·   Experimental"})
        SendMessageW(codec,CB_ADDSTRING,0,(LPARAM)name);
    SendMessageW(codec,CB_SETCURSEL,0,0);
    label(L"Origen",30,101,500,20,bold);
    source=edit(30,125,560);button(L"Elegir vídeo",606,122,130,Open);
    label(L"Destino",30,167,500,20,bold);
    dest=edit(30,191,560);button(L"Guardar en…",606,188,130,Save);
    mode=choice(L"Codificación",30,245,221,{L"CPU optimizada",L"Automática",L"Vulkan híbrido",L"Comparar CPU y GPU",L"Vulkan + pirámide",L"Vulkan + VRAM",L"Banco CPU y GPU",L"Ajuste RTX",L"Perfil CPU y TZ",L"Vulkan TZ continuo",L"Vulkan CTU + MCTF",L"Comparar CTU + MCTF",L"Original / SIMD / GPU",L"Vulkan 5.0",L"Comparar inter SIMD / GPU",L"Inter VRAM experimental",L"Comparar inter denso",L"Comparar campo exacto",L"Campo Turbo (con pérdida)",L"Escenas (con pérdida)",L"Plan7 (experimental)",L"Comparar directo (512)",L"Comparar lotes",L"Comparar continuo (16)",L"Comparar adaptativo",L"Comparar regional",L"CPU regional",L"Vulkan regional",L"Comparar cotas",L"Vulkan cotas",L"Comparar persistente",L"Vulkan persistente",L"Comparar multi auto",L"Multi auto",L"Multi 4 · Ahorro",L"Multi 6 · Equilibrado",L"Multi 8",L"Comparar autónomo",L"Autónomo · Auto",L"Autónomo · 16",L"Autónomo · 32",L"Comparar híbrido 15",L"Híbrido 15",L"Auditar Pool 16",L"Pool 16 · Exacto",L"Pool 16 · Intensivo",L"Rápido 16 · Con pérdida",L"Sprint 16 · Con pérdida",L"Balance 17 · N2 (prueba)",L"Balance 17 · N3 (prueba)",L"Lotes 17.3 · N2",L"Lotes 17.3 · N3",L"RD 18 · N2 (prueba)",L"RD 18 · N3 (prueba)",L"RD 19 · N2",L"RD 19 · N3",L"RD 19 rápido · N2 (prueba)",L"RD 19 rápido · N3 (prueba)",L"RD 20 · N2 (prueba)",L"RD 20 · N3 (prueba)",L"RD 20 intensivo · N2",L"RD 20 intensivo · N3",L"RD 21 · N2 (prueba)",L"RD 21 · N3 (prueba)",L"RD 21 intensivo · N2",L"RD 21 intensivo · N3",L"RD 22 · N2 (prueba)",L"RD 22 · N3 (prueba)",L"RD 22 intensivo · N2",L"RD 22 intensivo · N3",L"MCTF 23 · Vulkan",L"MCTF 23 · Auditoría",L"MCTF 24 · Anticipado",L"MCTF 24 · Auditoría",L"RD22 N2 + 24 · 1080p",L"MCTF 25 · Cola",L"MCTF 25 · Auditoría",L"RD 25 · Experimental",L"RD 26 · Equilibrado",L"RD 26 · Rápido",L"RD 26 · Auditoría",L"RD 26 · Entero (prueba)",L"RD 27 · Adaptativo",L"RD 27 · Rápido 4K",L"RD 27 · Auditoría",L"RD 28 · Compartido",L"RD 28 · Auditoría",L"RD 29 · Compacto",L"RD 29 · Auditoría",L"RD 30 · Doble cola",L"RD 30 · Auditoría"},0,Mode);
    decoder=choice(L"Decodificación",265,245,187,{L"NVIDIA NVDEC",L"CPU",L"Vulkan Video"});
    preset=choice(L"Preset",466,245,130,{L"faster",L"fast",L"medium",L"slow"});
    quality=choice(L"Calidad · QP",610,245,126,{L"22",L"26",L"28",L"30",L"32",L"35",L"38"},3);
    rangeBox=choice(L"Duración",30,313,221,{L"Muestra de 4 s",L"Muestra de 15 s",L"Muestra de 60 s",L"Hasta el final"},0,Range);
    label(L"Inicio en segundos",265,313,180);startBox=edit(265,336,187);SetWindowTextW(startBox,L"0");
    threads=choice(L"Hilos",466,313,130,{L"4",L"8",L"12",L"16",L"24",L"32"},1);
    parts=choice(L"Segmentos",610,313,126,{L"1",L"2",L"3",L"4"});
    auto combo=[](int x,int y,int width,initializer_list<const wchar_t*> opts,int sel){
        auto c=add(L"COMBOBOX",L"",x,y,width,220,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);
        for(auto name:opts)SendMessageW(c,CB_ADDSTRING,0,(LPARAM)name);
        SendMessageW(c,CB_SETCURSEL,sel,0);
        return c;
    };
    me=combo(30,268,221,{L"CPU SIMD",L"Automática",L"Vulkan HME",L"Auditar GPU y CPU"},0);
    avDecoder=combo(265,268,187,{L"CPU",L"Vulkan Video"},0);
    avPreset=combo(466,268,130,{L"5",L"4",L"3",L"2",L"1",L"0"},0);
    level=combo(610,268,126,{L"64",L"80",L"100",L"120",L"144",L"160"},2);
    lp=combo(466,336,130,{L"1",L"2",L"3",L"4",L"5",L"6"},2);
    hint=label(L"",30,379,716);
    status=label(L"Listo · elige un vídeo o arrástralo a esta ventana",30,420,706,22,bold);
    bar=add(PROGRESS_CLASSW,L"",30,448,706,6,PBS_MARQUEE);
    output=add(L"EDIT",L"Los archivos originales se conservan. Cada salida necesita un nombre nuevo.",30,470,706,96,
        ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL);
    button(L"Convertir",30,589,170,Start);button(L"Cancelar",212,589,126,Stop);
    button(L"Ver informe",460,589,130,Report);button(L"Abrir carpeta",602,589,134,Folder);
    DragAcceptFiles(win,TRUE);refresh();
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
    try{
        switch(msg){
        case WM_CREATE:win=h;init();return 0;
        case WM_CTLCOLORSTATIC:{
            auto dc=(HDC)w;SetBkColor(dc,bg);
            SetTextColor(dc,(HWND)l==status?mint:(SendMessageW((HWND)l,WM_GETFONT,0,0)==(LRESULT)normal?muted:ink));
            return (LRESULT)background;
        }
        case WM_DRAWITEM:{
            auto& d=*(DRAWITEMSTRUCT*)l;
            bool primary=d.CtlID==Start,disabled=d.itemState&ODS_DISABLED;
            HBRUSH brush=CreateSolidBrush(disabled?RGB(29,40,54):(d.itemState&ODS_SELECTED)?RGB(55,133,122):primary?mint:RGB(46,65,85));
            FillRect(d.hDC,&d.rcItem,brush);DeleteObject(brush);
            SetBkMode(d.hDC,TRANSPARENT);SetTextColor(d.hDC,disabled?RGB(118,137,151):primary?bg:ink);
            auto s=text(d.hwndItem);DrawTextW(d.hDC,s.c_str(),-1,&d.rcItem,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
            if(d.itemState&ODS_FOCUS)DrawFocusRect(d.hDC,&d.rcItem);
            return TRUE;
        }
        case WM_DROPFILES:{
            wchar_t p[32768];DragQueryFileW((HDROP)w,0,p,32768);DragFinish((HDROP)w);setSource(p);return 0;
        }
        case WM_TIMER:if(child)poll();return 0;
        case WM_COMMAND:
            switch(LOWORD(w)){
            case Open:browse(false);break;
            case Save:browse(true);break;
            case Codec:
                if(HIWORD(w)==CBN_SELCHANGE){
                    if(!text(source).empty())setSource(text(source));else refresh();
                }
                break;
            case Mode:refresh();break;
            case Start:if(!child)launch();break;
            case Stop:if(child&&!stopping){
                HANDLE file=CreateFileW(cancelFlag.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(file==INVALID_HANDLE_VALUE)throw runtime_error("No se pudo enviar la cancelacion.");
                CloseHandle(file);stopping=true;SetWindowTextW(status,L"Cancelando de forma segura…");refresh();
            }break;
            case Folder:case Report:if(!last.empty()){
                auto file=LOWORD(w)==Folder?last.parent_path():fs::path(last).replace_extension(last.extension()==L".ivf"?L".json":L".html");
                ShellExecuteW(h,L"open",file.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
            }break;
            }return 0;
        case WM_CLOSE:if(child){SendMessageW(h,WM_COMMAND,Stop,0);return 0;}break;
        case WM_DESTROY:PostQuitMessage(0);return 0;
        }
    }catch(const exception& e){
        if(!smokeInput.empty())PostQuitMessage(2);
        else MessageBoxA(h,e.what(),"VKCF",MB_OK|MB_ICONWARNING);
        return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR,int show){
    SetProcessDPIAware();HDC dc=GetDC(nullptr);scale=GetDeviceCaps(dc,LOGPIXELSY);ReleaseDC(nullptr,dc);
    RECT area{};SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    scale=min<int>(scale,min((area.right-area.left-24)*96/768,(area.bottom-area.top-55)*96/650));
    wchar_t name[32768];GetModuleFileNameW(nullptr,name,32768);root=fs::path(name).parent_path();
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_PROGRESS_CLASS};InitCommonControlsEx(&cc);
    WNDCLASSW cls{};cls.hInstance=app;cls.lpszClassName=L"VKCFStudio";cls.lpfnWndProc=proc;
    cls.hbrBackground=background;cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hIcon=LoadIcon(nullptr,IDI_APPLICATION);
    RegisterClassW(&cls);
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT r{0,0,px(766),px(647)};AdjustWindowRect(&r,style,FALSE);
    int width=r.right-r.left,height=r.bottom-r.top;
    auto h=CreateWindowW(cls.lpszClassName,L"Vulcan Code Framework Studio 2.0.0-preview",style,(area.right+area.left-width)/2,
        (area.bottom+area.top-height)/2,width,height,nullptr,nullptr,app,nullptr);
    if(!h)return 1;
    int n=0;auto args=CommandLineToArgvW(GetCommandLineW(),&n);
    if(n==4&&(wstring(args[1])==L"--smoke-av2"||wstring(args[1])==L"--smoke-rd30"||wstring(args[1])==L"--smoke-rd29"||wstring(args[1])==L"--smoke-rd28"||wstring(args[1])==L"--smoke-rd27"||wstring(args[1])==L"--smoke-rd26"||wstring(args[1])==L"--smoke-mctf25"||wstring(args[1])==L"--smoke-mctf24"||wstring(args[1])==L"--smoke-mctf23"||wstring(args[1])==L"--smoke-rd22"||wstring(args[1])==L"--smoke-rd22-3"||wstring(args[1])==L"--smoke-rd21"||wstring(args[1])==L"--smoke-rd21-3"||wstring(args[1])==L"--smoke-rd20"||wstring(args[1])==L"--smoke-rd20-3"||wstring(args[1])==L"--smoke-rd19"||wstring(args[1])==L"--smoke-rd19-3"||wstring(args[1])==L"--smoke-rd18"||wstring(args[1])==L"--smoke-rd18-3"||wstring(args[1])==L"--smoke-lotes173"||wstring(args[1])==L"--smoke-lotes173-3"||wstring(args[1])==L"--smoke-balance3"||wstring(args[1])==L"--smoke-balance"||wstring(args[1])==L"--smoke-regional"||wstring(args[1])==L"--smoke-regional-cpu"||wstring(args[1])==L"--smoke-regional-vk"||wstring(args[1])==L"--smoke-trio"||wstring(args[1])==L"--smoke-ctu"||wstring(args[1])==L"--smoke-rtx"||wstring(args[1])==L"--smoke-bank"||wstring(args[1])==L"--smoke"||wstring(args[1])==L"--smoke-stop")){
        if(wstring(args[1])==L"--smoke-rd30"){SendMessageW(mode,CB_SETCURSEL,89,0);refresh();}
        else if(wstring(args[1])==L"--smoke-rd29"){SendMessageW(mode,CB_SETCURSEL,87,0);refresh();}
        else if(wstring(args[1])==L"--smoke-rd28"){SendMessageW(mode,CB_SETCURSEL,85,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd27"){SendMessageW(mode,CB_SETCURSEL,82,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd26"){SendMessageW(mode,CB_SETCURSEL,78,0);refresh();}
        if(wstring(args[1])==L"--smoke-mctf25"){SendMessageW(mode,CB_SETCURSEL,75,0);refresh();}
        if(wstring(args[1])==L"--smoke-mctf24"){SendMessageW(mode,CB_SETCURSEL,72,0);refresh();}
        if(wstring(args[1])==L"--smoke-mctf23"){SendMessageW(mode,CB_SETCURSEL,70,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd22"){SendMessageW(mode,CB_SETCURSEL,66,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd22-3"){SendMessageW(mode,CB_SETCURSEL,69,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd21"){SendMessageW(mode,CB_SETCURSEL,62,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd21-3"){SendMessageW(mode,CB_SETCURSEL,65,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd20"){SendMessageW(mode,CB_SETCURSEL,58,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd20-3"){SendMessageW(mode,CB_SETCURSEL,61,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd19"){SendMessageW(mode,CB_SETCURSEL,54,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd19-3"){SendMessageW(mode,CB_SETCURSEL,57,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd18"){SendMessageW(mode,CB_SETCURSEL,52,0);refresh();}
        if(wstring(args[1])==L"--smoke-rd18-3"){SendMessageW(mode,CB_SETCURSEL,53,0);refresh();}
        if(wstring(args[1])==L"--smoke-lotes173"){SendMessageW(mode,CB_SETCURSEL,50,0);refresh();}
        if(wstring(args[1])==L"--smoke-lotes173-3"){SendMessageW(mode,CB_SETCURSEL,51,0);refresh();}
        if(wstring(args[1])==L"--smoke-balance3"){SendMessageW(mode,CB_SETCURSEL,49,0);refresh();}
        if(wstring(args[1])==L"--smoke-balance"){SendMessageW(mode,CB_SETCURSEL,48,0);refresh();}
        if(wstring(args[1])==L"--smoke-regional"){SendMessageW(mode,CB_SETCURSEL,25,0);refresh();}
        if(wstring(args[1])==L"--smoke-regional-cpu"){SendMessageW(mode,CB_SETCURSEL,26,0);refresh();}
        if(wstring(args[1])==L"--smoke-regional-vk"){SendMessageW(mode,CB_SETCURSEL,27,0);refresh();}
        if(wstring(args[1])==L"--smoke-bank"){SendMessageW(mode,CB_SETCURSEL,6,0);refresh();}
        if(wstring(args[1])==L"--smoke-rtx"){SendMessageW(mode,CB_SETCURSEL,7,0);refresh();}
        if(wstring(args[1])==L"--smoke-ctu"){SendMessageW(mode,CB_SETCURSEL,11,0);refresh();}
        if(wstring(args[1])==L"--smoke-trio"){SendMessageW(mode,CB_SETCURSEL,12,0);refresh();}
        if(wstring(args[1])==L"--smoke-av2"){
            SendMessageW(codec,CB_SETCURSEL,1,0);
            SendMessageW(me,CB_SETCURSEL,2,0);
            SendMessageW(rangeBox,CB_SETCURSEL,3,0);
        }
        smokeInput=args[2];smokeOutput=args[3];setSource(smokeInput);SetWindowTextW(dest,smokeOutput.c_str());
        SendMessageW(decoder,CB_SETCURSEL,1,0);PostMessageW(h,WM_COMMAND,Start,0);
        if(wstring(args[1])==L"--smoke-stop")PostMessageW(h,WM_COMMAND,Stop,0);
    }else ShowWindow(h,show);
    LocalFree(args);
    MSG m{};while(GetMessageW(&m,nullptr,0,0)>0)if(!IsDialogMessageW(h,&m)){TranslateMessage(&m);DispatchMessageW(&m);}
    return int(m.wParam);
}
