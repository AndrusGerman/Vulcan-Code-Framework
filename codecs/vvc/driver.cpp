#include "converter.hpp"
#include "dashboard.hpp"
#include "segments.hpp"
#include "autotune.hpp"
struct Scratch{
    fs::path root;
    explicit Scratch(const fs::path& parent){
        root=parent/("vvctmp-"+to_string(Clock::now().time_since_epoch().count()));
        require(fs::create_directory(root),"Carpeta temporal");
    }
    ~Scratch(){error_code ec;fs::remove_all(root,ec);}
};
void verifyOutput(const fs::path& file,int expected,int tracks){
    Input checkFile(file);
    require(checkFile.f->nb_streams==unsigned(tracks)&&checkFile.v->codecpar->codec_id==AV_CODEC_ID_VVC,"Faltan pistas");
    vector<bool> found(expected);Packet packet;int n=0;
    while(true){
        av_packet_unref(packet.p);
        int rc=av_read_frame(checkFile.f,packet.p);
        if(rc==AVERROR_EOF)break;
        check(rc,"Verificar MKV");
        if(packet.p->stream_index!=checkFile.v->index)continue;
        double x=packet.p->pts*av_q2d(checkFile.v->time_base)*av_q2d(checkFile.fps);
        int i=int(lround(x));
        require(i>=0&&i<expected&&abs(x-i)<.1&&!found[i],"Error temporal en MKV");
        found[i]=true;++n;
    }
    require(n==expected,"MKV incompleto");
}
static int convertOne(int argc,wchar_t** argv,vkcf::Port* port=nullptr)try{
    av_log_set_level(AV_LOG_ERROR);
    if(argc<3){
        cout<<"vkcf entrada.mkv salida.mkv [--modo cpu|vulkan|comparar|auto|banco|trio] [--inicio 0] [--segundos 4] [--tr16 N] [--tr32 N] [--alf N] [--sao-bo N] [--tr8 N] [--sao N] [--dinamico] [--sondeo-clasico] [--piramide N] [--vram] [--fusion] [--franjas N] [--i16] [--subpel N] [--lotes173 128..8192] [--rd30 | --auditar30] [--medir30] [--rd29 | --auditar29] [--rd28 | --auditar28] [--diagnostico28 core|sync|gpu|trace] [--rd27 | --rd27-rapido | --auditar27] [--rd26 | --auditar26] [--politica26 1..4] [--mctf25 | --auditar25 | --rd25 [--compactar25] | --mctf24 | --auditar24 | --mctf23 | --auditar23] [--rd18 | --auditar18 | --rd19 | --rd19-rapido | --auditar19 | --rd20 | --auditar20 | --rd21 | --auditar21 | --rd22 | --auditar22] [--fijo20] [--fuerza20 1..3] [--frac N] [--dmvr N] [--auditar-filtros] [--nvdec | --vk-decode | --vk-direct] [--recalibrar | --sin-cache] [--flujo] [--raster-simd] [--control-serie]\n"
              "  [--cuadros 1..8] [--hilos 16] [--segmentos 1..4] [--preset faster|fast|medium|slow] [--qp 30 | --kbps 4700] [--repetir 1] [--sin-perfil]\n"
              "  [--regional | --regional-cpu | --investigar] [--reusar-vk] [--cotas|--cotas-cpu|--verificar-cotas] [--pixeles] [--persistente|--verificar-persistente] [--multi|--verificar-multi] [--autonomo|--verificar-autonomo] [--pool16|--verificar-pool16|--intensivo16|--rapido16|--sprint16|--balance17|--auditar17] [--nivel17 1..3] [--hibrido15|--verificar-hibrido15] [--cache-vram auto|4|6|8|16|32] [--directo N | --lotes N | --continuo N | --adaptativo N] [--etapas 1..15] [--auditar-directo] [--ajustar-rtx] [--campo | --campo-turbo | --escenas | --plan7] [--energia] [--auditar-campo] [--inter-denso] [--inter] [--inter-vram] [--tz] [--tz-jerarquia] [--tz-lotes 1|2] [--tz-min 512] [--tz-limite 4096] [--tz-imagen 32] [--auditar-tz]\n";
        return argc==1||wstring(argv[1])==L"--help"?0:1;
    }
    Options o;o.app=fs::absolute(argv[0]);o.src=fs::absolute(argv[1]);o.dst=fs::absolute(argv[2]);
    bool selected17=false,qp=false,repeatExplicit=false,directAudit=false;
    for(int i=3;i<argc;i++){
        string key=fs::path(argv[i]).u8string();
        if(key=="--diagnostico28"){
            require(++i<argc,"Falta modo de diagnostico");
            diag28::mode=fs::path(argv[i]).u8string();
            require(diag28::validate()||diag28::mode=="trace","Usa core, sync, gpu o trace");
            diag28::tracing=true;continue;
        }
        if(key=="--sondeo-clasico"){o.dynamicMode=o.classic=true;continue;}
        if(key=="--dinamico"){o.dynamicMode=true;continue;}
        if(key=="--vram"){o.resident=true;continue;}
        if(key=="--auditar-directo"){directAudit=o.audit=o.filterAudit=true;continue;}
        if(key=="--auditar-filtros"){o.filterAudit=true;continue;}
        if(key=="--raster-simd"){o.fastRaster=true;continue;}
        if(key=="--flujo"){o.pipeline=true;continue;}
        if(key=="--control-serie"){o.serialControl=true;continue;}
        if(key=="--parte"){o.fragment=true;continue;}
        if(key=="--recalibrar"){o.refresh=true;continue;}
        if(key=="--sin-cache"){o.noCache=true;continue;}
        if(key=="--vk-direct"){o.directVk=o.vkdecode=true;continue;}
        if(key=="--vk-decode"){o.vkdecode=true;continue;}
        if(key=="--nvdec"){o.nvdec=true;continue;}
        if(key=="--tz-jerarquia"){o.tz=o.hierarchy=true;continue;}
        if(key=="--ajustar-rtx"){o.tuneRTX=true;continue;}
        if(key=="--i16"){o.narrow=true;continue;}
        if(key=="--fusion"){o.fuse=true;continue;}
        if(key=="--inter-vram"){o.hierarchy=o.frameCache=o.inter=o.tz=true;continue;}
        if(key=="--energia"){o.energy=true;continue;}
        if(key=="--plan7"){o.planner=o.scenes=o.fieldME=o.fieldFast=o.fastRaster=o.pipeline=true;continue;}
        if(key=="--escenas"){o.scenes=o.fieldME=o.fieldFast=o.fastRaster=true;continue;}
        if(key=="--reusar-vk"){o.retainVk=true;continue;}
        if(key=="--fijo20"){o.fixed20=true;continue;}
        if(key=="--medir30"){o.meter30=true;continue;}
        if(key=="--rd30"||key=="--auditar30"){o.rd30=true;key=key=="--auditar30"?"--auditar29":"--rd29";}
        if(key=="--rd29"||key=="--auditar29"){o.rd29=true;key=key=="--auditar29"?"--auditar28":"--rd28";}
        if(key=="--rd28"||key=="--auditar28"){o.rd28=true;key=key=="--auditar28"?"--auditar27":"--rd27";}
        if(key=="--rd27"||key=="--auditar27"||key=="--rd27-rapido"){
            o.policy26=key=="--rd27-rapido"?6u:5u;
            o.buffers=8; // Up to four source pairs ahead of the encoding frontier.
            o.check19|=key=="--auditar27";
            key=key=="--auditar27"?"--auditar26":"--rd26";
        }
        if(key=="--rd26"||key=="--auditar26"){
            o.audit17|=key=="--auditar26";
            if(!o.policy26)o.policy26=2;
            key="--rd25";
        }
        if(key=="--compactar25"){o.compact25=true;continue;}
        if(key=="--mctf25"||key=="--auditar25"||key=="--rd25"){
            o.deep25=o.mctf23=o.overlap24=true;o.audit23|=key=="--auditar25";
            if(key!="--rd25")continue;
            if(!o.lotes173)o.lotes173=1024;
            if(!o.dmvr)o.dmvr=2048;
            key="--rd22";
        }
        if(key=="--mctf24"||key=="--auditar24"){
            o.mctf23=o.overlap24=true;o.audit23=key=="--auditar24";continue;
        }
        if(key=="--mctf23"||key=="--auditar23"){o.mctf23=true;o.audit23=key=="--auditar23";continue;}
        if(key=="--rd22"||key=="--auditar22"){
            o.rd22=true;key=key=="--rd22"?"--rd21":"--auditar21";
        }
        if(key=="--rd21"||key=="--auditar21"){
            o.rd21=true;key=key=="--rd21"?"--rd20":"--auditar20";
        }
        if(key=="--rd20"||key=="--auditar20"){
            o.rd20=o.rd19=o.quick19=true;o.check19|=key=="--auditar20";
        }
        if(key=="--rd19"||key=="--rd19-rapido"||key=="--auditar19"){
            o.rd19=true;o.quick19|=key=="--rd19-rapido";o.check19|=key=="--auditar19";
        }
        if(key=="--rd20"||key=="--auditar20"||key=="--balance17"||key=="--auditar17"||key=="--rd18"||key=="--auditar18"||key=="--rd19"||key=="--rd19-rapido"||key=="--auditar19"){
            o.rd18|=key=="--rd18"||key=="--auditar18"||o.rd19;
            selected17=true;
            o.pool16=o.sync15=o.autonomous=o.multi=o.persistent12=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.sprint16=o.rapid16=true;o.audit17|=key=="--auditar17"||key=="--auditar18";
            if(!o.balance17)o.balance17=2;
            continue;
        }
        if(key=="--sprint16"||key=="--rapido16"||key=="--pool16"||key=="--verificar-pool16"||key=="--intensivo16"){
            o.pool16=o.sync15=o.autonomous=o.multi=o.persistent12=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.verify12|=key=="--verificar-pool16";
            o.sprint16|=key=="--sprint16";o.rapid16|=o.sprint16||key=="--rapido16";o.stress16|=key=="--intensivo16";continue;
        }
        if(key=="--hibrido15"||key=="--verificar-hibrido15"){
            o.sync15=o.autonomous=o.multi=o.persistent12=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.verify12|=key=="--verificar-hibrido15";continue;
        }
        if(key=="--autonomo"||key=="--verificar-autonomo"){
            o.autonomous=o.multi=o.persistent12=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.verify12|=key=="--verificar-autonomo";continue;
        }
        if(key=="--multi"||key=="--verificar-multi"){
            o.multi=o.persistent12=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.verify12|=key=="--verificar-multi";continue;
        }
        if(key=="--persistente"||key=="--verificar-persistente"){
            o.persistent12=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.verify12|=key=="--verificar-persistente";continue;
        }
        if(key=="--cotas"||key=="--verificar-cotas"){
            o.limits=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;
            o.checkLimits|=key=="--verificar-cotas";continue;
        }
        if(key=="--cotas-cpu"){o.limits=o.regionalCpu=o.fastRaster=o.pipeline=true;continue;}
        if(key=="--pixeles"){o.meter=true;continue;}
        if(key=="--investigar"){o.study=o.fieldAudit=o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;continue;}
        if(key=="--regional"){o.regional10=o.fieldME=o.pipeline=o.fastRaster=true;continue;}
        if(key=="--regional-cpu"){o.regionalCpu=o.fastRaster=o.pipeline=true;continue;}
        if(key=="--campo"||key=="--campo-turbo"||key=="--auditar-campo"){
            o.fieldME=o.fastRaster=true;o.fieldFast|=key=="--campo-turbo";o.fieldAudit|=key=="--auditar-campo";continue;
        }
        if(key=="--inter-denso"){o.dense=o.inter=o.tz=true;continue;}
        if(key=="--inter"){o.inter=o.tz=true;continue;}
        if(key=="--tz"){o.tz=true;continue;}
        if(key=="--auditar-tz"){o.tz=o.audit=true;continue;}
        if(key=="--sin-perfil"){o.profile=false;continue;}
        require(++i<argc,"Falta valor de "+key);
        string value=fs::path(argv[i]).u8string();
        if(key=="--modo")o.mode=value;
        else if(key=="--cache-vram"){
            require(value=="auto"||value=="4"||value=="6"||value=="8"||value=="16"||value=="32","Cache auto, 4, 6, 8, 16 o 32");
            o.cache13=value=="auto"?0u:unsigned(stoi(value));
        }
        else if(key=="--etapas"){o.stagesMask=stoi(value);require(o.stagesMask>=1&&o.stagesMask<=15,"Etapas de 1 a 15");}
        else if(key=="--directo"||key=="--lotes"||key=="--continuo"||key=="--adaptativo"){
            require(!o.direct,"Elige un solo motor directo");
            o.adaptive9=key=="--adaptativo";o.continuous=o.adaptive9||key=="--continuo";
            o.batched=o.continuous||key=="--lotes";
            int n=stoi(value);require(n>=0&&n<=1000000,"Limite directo incorrecto");
            if(o.continuous){require(n<=65536,"Cuota por imagen incorrecta");o.pictureQuota=unsigned(n);n=0;}
            o.direct=o.tz=o.pipeline=true;o.tzMin=1;o.tzLimit=n;o.slots=2;
            o.dmvr=n?unsigned(n):0xffffffffu;
        }
        else if(key=="--franjas"||key=="--subpel"||key=="--tr16"||key=="--tr32"||key=="--alf"||key=="--sao-bo"||key=="--frac"||key=="--dmvr"||key=="--tr8"||key=="--sao"){
            int n=stoi(value);require(n>0&&n<=1000000,"Limite de filtro incorrecto");
            if(key=="--franjas")o.stripes=n;else if(key=="--subpel")o.subpel=n;else if(key=="--frac")o.frac=n;else if(key=="--dmvr")o.dmvr=n;else if(key=="--tr8")o.transform=n;else if(key=="--tr16")o.transform16=n;else if(key=="--tr32")o.transform32=n;else if(key=="--alf")o.alf=n;else if(key=="--sao-bo")o.offset=n;else o.sao=n;
        }
        else if(key=="--tz-lotes"){o.slots=stoi(value);o.tz=true;}
        else if(key=="--tz-imagen"){o.perPicture=stoi(value);o.tz=true;}
        else if(key=="--tz-min"){o.tzMin=stoi(value);o.tz=true;}
        else if(key=="--tz-limite"){o.tzLimit=stoi(value);o.tz=true;}
        else if(key=="--piramide"){int n=stoi(value);require(n>0&&n<=1000000,"Limite de piramide");o.pyramid=n;}
        else if(key=="--preset")o.preset=value;
        else if(key=="--inicio")o.start=stod(value);
        else if(key=="--segundos")o.seconds=stod(value);
        else if(key=="--segmentos")o.segments=stoi(value);
        else if(key=="--cuadros"){o.frameLimit=stoi(value);require(o.frameLimit>=1&&o.frameLimit<=8,"Cuadros fuera de rango");}
        else if(key=="--lotes173"){int n=stoi(value);require(n>=128&&n<=8192,"Lotes de 128 a 8192 bloques");o.lotes173=unsigned(n);}
        else if(key=="--politica26"){int n=stoi(value);require(n>=1&&n<=4,"Politica RD26 fuera de rango");o.policy26=unsigned(n);}
        else if(key=="--fuerza20"){o.strength20=stoi(value);require(o.strength20>=1&&o.strength20<=3,"Fuerza fuera de rango");}
        else if(key=="--nivel17"){o.balance17=stoi(value);require(o.balance17>=1&&o.balance17<=3,"Nivel 17 fuera de rango");}
        else if(key=="--hilos")o.threads=stoi(value);
        else if(key=="--repetir"){o.repeat=stoi(value);repeatExplicit=true;}
        else if(key=="--qp"){qp=true;o.qp=stoi(value);}
        else if(key=="--kbps"){o.bitrate=true;o.kbps=stoi(value);}
        else throw runtime_error("Opcion desconocida "+key);
    }
    require(!directAudit||o.direct,"--auditar-directo requiere --directo N, --lotes N o --continuo N");
    require(o.adaptive9||o.stagesMask==15,"--etapas requiere --adaptativo");
    require(!o.balance17||(selected17&&o.qp>=0&&o.qp<=63),"Usa --nivel17 con --balance17");
    require(!o.rd28||(o.policy26==5&&o.mode=="vulkan"&&o.segments==1&&o.repeat==1),"RD28 requiere Vulkan y un segmento");
    require(!diag28::tracing||o.rd28,"El diagnostico requiere --rd28");
    require(!o.policy26||(o.deep25&&o.rd22),"--politica26 requiere RD26");
    require(!o.compact25||o.rd22,"--compactar25 requiere --rd22 o --rd25");
    require(!o.rapid16||(o.mode=="vulkan"&&!o.verify12&&!o.stress16&&!o.bitrate&&o.repeat==1),"Rapido16 cambia decisiones y requiere --modo vulkan con QP fijo, sin auditoria exacta");
    if(o.direct)require(o.tzMin==1&&o.perPicture==0&&o.dmvr==(o.tzLimit?unsigned(o.tzLimit):0xffffffffu)&&!o.fuse&&(o.mode=="vulkan"||o.mode=="comparar")&&!o.inter&&!o.hierarchy&&!o.fieldME&&!o.dynamicMode&&!o.sao&&!o.offset&&!o.stripes&&!o.subpel&&!o.alf&&!o.transform&&!o.transform16&&!o.transform32&&!o.pyramid&&!o.frac&&!o.serialControl&&o.segments==1&&o.audit==o.filterAudit,"Directo requiere vulkan o comparar sin otros motores. Usa --auditar-directo para comprobar.");
    require(!(o.stripes&&o.subpel),"Elige --franjas o --subpel");
    require(!o.narrow||o.stripes,"--i16 requiere --franjas");
    if(o.fuse&&!o.transform&&!o.transform16&&!o.transform32)o.transform=128;
    require(!o.mctf23||((o.mode=="vulkan"||o.mode=="comparar")&&o.segments==1&&(!o.fieldME||o.rd22)&&!o.pyramid&&!o.frac&&!o.stripes&&(!o.tz||o.rd22)),"MCTF23 requiere vulkan o comparar y un segmento, sin otros filtros MCTF");
    bool trio=o.mode=="trio";
    if(trio){
        require(!o.tz&&!o.subpel&&!o.serialControl&&!o.fuse&&!o.filterAudit&&!o.dynamicMode&&!o.pyramid&&!o.frac&&!o.dmvr&&!o.offset&&!o.transform&&!o.transform16&&!o.transform32&&!o.alf&&!o.sao&&o.seconds>0&&o.seconds<=30,"Trio requiere un corte de hasta 30 s sin otros filtros");
        if(!repeatExplicit)o.repeat=3;
    }
    bool bench=o.mode=="banco";
    if(bench){
        require(!o.tz&&!o.vkdecode&&!o.serialControl&&!o.filterAudit&&!o.classic&&o.seconds>0&&o.seconds<=4,
                "Banco requiere un corte de hasta 4 s y controla los decodificadores y sondeos");
        o.pipeline=o.fastRaster=o.dynamicMode=true;
        if(!repeatExplicit)o.repeat=2;
    }
    if(o.dynamicMode && !(o.stripes||o.subpel||o.alf||o.offset||o.transform16||o.transform32||o.transform||o.sao||o.frac||o.dmvr)){
        o.frac=256;o.dmvr=o.transform=o.transform16=o.transform32=o.sao=o.offset=o.alf=512;
    }
    require(!(o.nvdec&&o.vkdecode),"Selecciona un solo decodificador");
    bool automatic=o.mode=="auto";
    require(!(o.refresh||o.noCache)||(automatic&&!(o.refresh&&o.noCache)),"Cache solo para auto");
    require(!o.tuneRTX||(automatic&&!o.tz&&!o.audit&&!o.filterAudit),"--ajustar-rtx requiere --modo auto sin auditoria ni TZ manual");
    if(automatic&&!repeatExplicit)o.repeat=3;
    bool cmp=trio||bench||o.mode=="comparar";
    require(!(o.stripes||o.subpel||o.pyramid||o.transform16||o.transform32||o.alf||o.offset||o.frac||o.dmvr||o.transform||o.sao)||o.mode!="cpu","Los filtros requieren Vulkan");
    require(!o.resident||o.frac,"--vram requiere --frac N");
    require(!o.filterAudit||o.stripes||o.subpel||o.pyramid||o.transform16||o.transform32||o.alf||o.offset||o.frac||o.dmvr||o.transform||o.sao,"Falta filtro");
    if(o.planner)require(qp&&!o.bitrate,"Plan7 requiere QP fijo");
    require(o.cache13<=8||o.autonomous,"16 y 32 requieren --autonomo");
    require(!o.cache13||o.multi,"--cache-vram requiere --multi");
    require(!o.persistent12||(!o.meter&&!o.study&&!o.fieldAudit&&!o.limits&&!o.retainVk),"Persistente requiere una prueba independiente");
    require(!o.meter||o.regional10||o.regionalCpu,"--pixeles requiere regional o cotas");
    require(!(o.meter||o.limits)||(!o.study&&!o.fieldAudit),"Separa los estudios regionales");
    require(!o.retainVk||o.regional10,"--reusar-vk requiere --regional o --investigar");
    require(!o.regional10||(!o.fieldFast&&!o.planner&&!o.scenes&&!o.serialControl&&!o.bitrate),"Regional usa QP fijo y busqueda exacta");
    require(!o.regionalCpu||(o.mode=="cpu"&&!o.fieldME&&!o.bitrate&&!o.tz&&o.segments==1),"Control regional requiere CPU y QP fijo");
    require(!o.lotes173||(o.balance17&&o.threads>1&&(!o.subpel||o.subpel%3==0)),"--lotes173 requiere Balance, varios hilos y --subpel en multiplos de tres si se fija una cuota");
    if(o.fieldME){
        const bool manual172=o.subpel||o.dmvr||o.transform||o.transform16||o.transform32;
        require((o.mode=="vulkan"||o.mode=="comparar")&&!o.tz&&!o.dynamicMode&&!o.serialControl&&!o.stripes&&!o.frac&&!o.pyramid&&(!manual172||(o.balance17&&!o.fuse))&&!o.alf&&!o.offset&&!o.sao&&o.segments==1,"Campo requiere vulkan o comparar sin otros motores");
        require(!o.fieldFast||(o.mode=="vulkan"&&o.repeat==1),"Turbo modifica decisiones, usa --modo vulkan y una pasada");
    }
    require(!o.fastRaster||!o.tz,"Elige raster SIMD o TZ Vulkan");
    require(!o.serialControl||(cmp&&o.pipeline),"--control-serie requiere --flujo --modo comparar");
    require(!o.tz||(o.mode!="cpu"&&o.slots>=1&&o.slots<=2&&o.tzMin>=1&&o.tzMin<=32768&&o.tzLimit>=0&&o.perPicture>=0&&o.perPicture<=65536),"Parametros TZ incorrectos");
    require(automatic||cmp||o.mode=="cpu"||o.mode=="vulkan","Modo incorrecto");
    require(o.start>=0&&o.start<1e7&&o.seconds>=0&&o.seconds<1e6&&o.threads>0&&o.threads<=64&&o.repeat>=1&&o.repeat<=20&&o.qp>=0&&o.qp<=63&&o.kbps>0&&o.kbps<1000000,"Valor fuera de rango");
    require(!(o.bitrate&&(automatic||cmp||qp)),"Usa QP fijo al comparar");
    if(!automatic&&!cmp&&!qp&&!o.regional10&&!o.regionalCpu)o.bitrate=true;
    require(!o.frameLimit||(!o.bitrate&&o.frameLimit<=o.threads&&o.segments==1),"Cuadros requiere QP fijo, un segmento e hilos suficientes");
    require(o.segments>=1&&o.segments<=4&&o.segments<=o.threads,"Numero de segmentos incorrecto");
    if(o.fragment||o.segments>1)require(!cmp&&!automatic&&!o.bitrate&&o.repeat==1,"Segmentos requieren --modo cpu o vulkan con --qp fijo");
    if(port){o.port=port;o.seconds=0;convert(o,o.mode=="vulkan",{});return 0;}
    if(o.fragment)return writeFragment(o);
    auto js=o.dst;js.replace_extension(".json");
    auto csv=o.dst;csv.replace_extension(".csv");
    auto html=o.dst;html.replace_extension(".html");
    require(!fs::exists(html),"El informe HTML ya existe");
    require(o.dst.extension()==".mkv"&&!fs::exists(o.dst)&&!fs::exists(js)&&!fs::exists(csv)&&!fs::exists(html),"Usa un nombre MKV nuevo sin JSON ni CSV previos");
    fs::create_directories(o.dst.parent_path());
    Scratch temp(o.dst.parent_path());
    json report={{"framework","VKCF 2.0.0-preview"},{"codec","vvc"},{"version","30.0.0-rc1"},{"profile",o.profile},{"preset",o.preset},{"threads",o.threads},{"start_seconds",o.start},
        {"rate",o.bitrate?to_string(o.kbps)+" kbps":"QP "+to_string(o.qp)},{"runs",json::array()}};
    Encoded last;string initial;bool equal=true;
    if(o.segments>1)last=parallelEncode(o,temp.root,report,argc,argv);
    else if(automatic){
        last=tune(o,temp.root,report);
        report["threads"]=last.report.at("threads");
        report["runs"].push_back(last.report);
    }else for(int r=0;r<o.repeat;r++)for(int k=0;k<(trio?3:bench?4:cmp?2:1);k++){
        int route=trio?(r+k)%3:bench?(r%2?3-k:k):0;
        bool gpu=trio?route==2:bench?route>=2:cmp?((r+k)%2==1):o.mode=="vulkan";
        auto pass=o;
        const char* labels[]={"CPU integral","CPU + NVDEC","Vulkan clasico + NVDEC","Vulkan adaptativo + NVDEC"};
        if(bench){pass.nvdec=route!=0;pass.classic=route==2;}
        const char* three[]={"CPU original","CPU SIMD","Vulkan 5.0"};
        if(trio){
            pass.pipeline=pass.fastRaster=route!=0;
            pass.stripes=gpu?(o.stripes?o.stripes:32):0;
            pass.dynamicMode=gpu;
        }
        string name=trio?three[route]:bench?labels[route]:gpu?"Vulkan":"CPU";
        cout<<name<<" ronda "<<r+1<<endl;
        auto started=Clock::now();
        try{
            last=convert(pass,gpu,temp.root/"video.266");
        }catch(const RD25Exhausted& why){
            if(!gpu||!pass.rd22||pass.mode!="vulkan"||pass.segments!=1)throw;
            checkCancel();
            // Never mux samples from a failed device or mix two coding profiles.
            const double lost=elapsed(started);
            cerr<<why.what()<<". Repitiendo la conversion completa en CPU SIMD."<<endl;
            Options cpu;
            cpu.src=pass.src;cpu.dst=pass.dst;cpu.app=pass.app;cpu.mode="cpu";
            cpu.threads=pass.threads;cpu.qp=pass.qp;cpu.preset=pass.preset;
            cpu.start=pass.start;cpu.seconds=pass.seconds;cpu.profile=pass.profile;
            cpu.pipeline=pass.pipeline;cpu.frameLimit=pass.frameLimit;
            last=convert(cpu,false,temp.root/"video.266");
            name="CPU SIMD (recuperacion RD25)";
            last.report["recovery25"]={{"reason",why.what()},{"lost_ms",lost},
                {"combined_ms",elapsed(started)},{"restarts",1}};
            report["fallback25"]=true;
        }
        last.report["variant"]=name;
        last.report["round"]=r+1;
        if(initial.empty())initial=last.hash;
        equal=equal&&initial==last.hash;
        report["runs"].push_back(last.report);
    }
    if(cmp){
        vector<string> order;
        map<string,vector<double>> costs;
        for(auto& row:report["runs"]){
            auto label=row["variant"].get<string>();
            if(!costs.count(label))order.push_back(label);
            costs[label].push_back(row["wall_ms"].get<double>());
        }
        double ref=0;
        for(auto& label:order){
            auto& t=costs[label];sort(t.begin(),t.end());
            double med=(t[(t.size()-1)/2]+t[t.size()/2])/2;
            if(!ref)ref=med;
            report["comparison"].push_back({{"name",label},{"median_ms",med},{"min_ms",t.front()},
                {"max_ms",t.back()},{"runs",t.size()},{"delta_pct",100*(med/ref-1)}});
            cout<<label<<" mediana "<<med/1000<<" s"<<endl;
        }
    }
    if(o.segments==1)report["identical"]=equal;
    report["backend"]=report.value("fallback25",false)?"CPU SIMD (recuperacion RD25)":o.rd30?"RD30":o.rd29?"RD29":o.rd28?"RD28":o.policy26>=5?"RD27":o.policy26?"RD26":o.deep25?(o.rd22?"RD22+MCTF25":"MCTF25"):o.overlap24?(o.rd22?"RD22+MCTF24":"MCTF24"):o.mctf23?(o.rd22?"RD22+MCTF23":"MCTF23"):o.rd22?"RD22":o.rd21?"RD21":o.rd20?"RD20":o.rd19?(o.quick19?"RD19Quick":"RD19"):o.rd18?"RD18":o.balance17?"Balance17":o.sprint16?"Sprint16":o.rapid16?"Rapido16":o.pool16?"Pool16":o.sync15?"Hibrido15":o.autonomous?"Autonomo":o.multi?"Multirreferencia":o.persistent12?"Persistente":o.limits?(o.regionalCpu?"Cotas CPU":"Cotas Vulkan"):o.regional10?"Regional":o.regionalCpu?"Regional CPU":o.adaptive9?"Adaptativo":o.continuous?"Continuo":o.batched?"Lotes":o.direct?"Directo":o.planner?"Plan7":o.scenes?"Escenas":o.fieldME?(o.fieldFast?"Campo Turbo":"Campo exacto"):automatic?report["tuning"]["selected"].get<string>():o.tz?"TZ":"MCTF";
    checkCancel();
    auto tmp=temp.root/"output.mkv";
    if(equal){
        auto t=Clock::now();int tracks=mux(o,last,tmp);report["mux_ms"]=elapsed(t);
        t=Clock::now();verifyOutput(tmp,int(last.units.size()),tracks);report["verify_ms"]=elapsed(t);
        report["tracks"]=tracks;report["output_bytes"]=fs::file_size(tmp);
    }
    ofstream jsonout(js);jsonout<<report.dump(2)<<endl;require(bool(jsonout),"Informe JSON");
    ofstream table(csv);
    table<<"run,mode,stage,calls,thread_ms,percent\n";
    int index=0;for(auto& run:report["runs"]){
        ++index;
        for(auto& s:run["stages"])table<<index<<','<<run["mode"].get<string>()<<','<<s["stage"].get<string>()<<','
            <<s["calls"]<<','<<s["thread_ms"]<<','<<s["percent"]<<'\n';
    }
    table.close();require(bool(table),"Informe CSV");
    dashboard(html,report);
    require(equal,"Flujos distintos. Solo se escribieron los informes.");
    checkCancel();
    fs::rename(tmp,o.dst);
    cout<<"MKV verificado. Informes JSON y CSV guardados."<<endl;
    return 0;
}catch(const exception& e){cerr<<"Error: "<<e.what()<<endl;return 1;}

// Keep the warm caches for --cola15, release them before CRT static teardown.
namespace filters {void shutdown27();}
namespace raster {void shutdown27();}
namespace multi13 {void shutdown27();}
struct Shutdown27 {
    ~Shutdown27(){raster::shutdown27();filters::shutdown27();multi13::shutdown27();}
};
int vkcf_worker_encode(vkcf::Port& port){
    Shutdown27 shutdown;
    auto c=port.channel->config;
    vector<wstring> words={L"vkcf",L"frames.yuv",L"packets.mkv",L"--modo",c.backend?L"vulkan":L"cpu",
        L"--hilos",to_wstring(c.threads),L"--qp",to_wstring(c.qp),L"--preset",L"faster",L"--flujo",L"--sin-perfil"};
    if(c.backend)words.emplace_back(L"--rd30");
    vector<wchar_t*> args;
    for(auto& a:words)args.push_back(a.data());
    return convertOne(int(args.size()),args.data(),&port);
}
int vkcf_vvc_main(int argc,wchar_t** argv)try{
    struct RestoreLog { int level=av_log_get_level(); ~RestoreLog(){av_log_set_level(level);} } restoreLog;
    diag28::mode="off"; diag28::tracing=false; diag28::compact29=false;
    diag28::owners=0; diag28::children=0; diag28::callbacks=0;
    diag28::manifestIssues=0; diag28::errors=0; diag28::warnings=0;
    diag28::submits=0; diag28::copies=0; diag28::bands=0; diag28::faults=0;
    Shutdown27 shutdown;
    if(argc<2||wstring(argv[1])!=L"--cola15"){
        int rc=convertOne(argc,argv);
        if(diag28::tracing||diag28::faults||diag28::errors){
            raster::shutdown27();filters::shutdown27();multi13::shutdown27();
            std::fprintf(stderr,"[vk28:end] owners=%u children=%u errors=%u warnings=%u faults=%llu callbacks=%u\n",
                diag28::owners.load(),diag28::children.load(),diag28::errors.load(),diag28::warnings.load(),
                (unsigned long long)diag28::faults.load(),diag28::callbacks.load());
        }
        return (diag28::errors||diag28::faults)?2:rc;
    }
    require(argc==3,"Uso: vkcf --cola15 lista.json");
    auto path=fs::absolute(argv[2]);
    ifstream input(path);
    require(bool(input),"No se pudo abrir la cola");
    auto jobs=json::parse(input);
    require(jobs.is_array()&&!jobs.empty(),"Cola vacia");
    for(const auto& job:jobs){
        auto src=path.parent_path()/fs::u8path(job.at("entrada").get<string>());
        auto dst=path.parent_path()/fs::u8path(job.at("salida").get<string>());
        const auto plan=job.value("motor",std::string("hibrido15"));
        require(plan=="hibrido15"||plan=="pool16"||plan=="rapido16"||plan=="balance17"||plan=="rd18"||plan=="rd22"||plan=="rd21"||plan=="rd20"||plan=="rd19"||plan=="rd19-rapido"||plan=="sprint16"||plan=="intensivo16","Motor de cola desconocido");
        const bool verify=job.value("auditar",false);
        require(!verify||plan=="hibrido15"||plan=="pool16"||plan=="rd18"||plan=="rd19"||plan=="rd22"||plan=="rd21"||plan=="rd20","Audita hibrido15, pool16, rd18, rd19, rd20, rd21 o rd22");
        vector<wstring> args={argv[0],src.wstring(),dst.wstring(),L"--modo",
            verify&&plan!="rd18"&&plan!="rd19"&&plan!="rd22"&&plan!="rd21"&&plan!="rd20"?L"comparar":L"vulkan",
            verify&&plan=="rd22"?wstring(L"--auditar22"):verify&&plan=="rd21"?wstring(L"--auditar21"):verify&&plan=="rd20"?wstring(L"--auditar20"):verify&&plan=="rd19"?wstring(L"--auditar19"):verify&&plan=="rd18"?wstring(L"--auditar18"):wstring(verify?L"--verificar-":L"--")+wstring(plan.begin(),plan.end()),
            L"--inicio",to_wstring(job.value("inicio",0.0)),L"--segundos",to_wstring(job.value("segundos",0)),
            L"--hilos",to_wstring(job.value("hilos",8)),L"--qp",to_wstring(job.value("qp",30)),L"--sin-perfil"};
        if(plan=="rd20"||plan=="rd22"||plan=="rd21"){
            args.insert(args.end(),{L"--fuerza20",to_wstring(job.value("fuerza",2))});
            if(job.value("fijo",false))args.push_back(L"--fijo20");
        }
        if(plan=="rd18"||plan=="rd22"||plan=="rd21"||plan=="rd20"||plan=="rd19"||plan=="rd19-rapido"){
            int level=job.value("nivel",2);
            args.insert(args.end(),{L"--nivel17",to_wstring(level),L"--lotes173",level==3?L"2048":L"1024",L"--dmvr",L"2048"});
        }
        vector<wchar_t*> a;
        for(auto& s:args)a.push_back(s.data());
        int rc=convertOne(int(a.size()),a.data());
        if(rc)return rc;
    }
    return 0;
}catch(const exception& e){cerr<<"Cola: "<<e.what()<<endl;return 1;}

