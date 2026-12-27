#pragma once
#include "diagnostic28.hpp"
#include "slot28.hpp"
#include "pool16.hpp"
#include "subpel172.hpp"
#include "lotes173.hpp"
#include "rd18.hpp"
#include "recon19.hpp"
#include "mctf23.hpp"
#include "pipeline.hpp"
#include "filters.hpp"
#include "candidates.hpp"
#include "tz.hpp"
#include "field.hpp"
#include "energy.hpp"
#include "ctumeter.hpp"
#include <future>
#include <sstream>
inline void checkCancel(){
    static const wchar_t* file=_wgetenv(L"VULKANVVC_CANCEL");
    if(file&&*file&&fs::exists(file))throw runtime_error("Cancelado");
}
struct Encoder{
    vvencEncoder* handle=vvenc_encoder_create();
    vvencYUVBuffer* buf=vvenc_YUVBuffer_alloc();
    int parallelFrames=0;
    vvencAccessUnit* au=vvenc_accessUnit_alloc();
    ~Encoder(){
        if(handle)vvenc_encoder_close(handle);
        vvenc_YUVBuffer_free(buf,true);
        vvenc_accessUnit_free(au,true);
    }
    void verify(int rc){
        if(rc){auto e=vvenc_get_last_error(handle);throw runtime_error(string("VVenC ")+to_string(rc)+" "+(e?e:""));}
    }
    void init(const Options& o,Input& in,int limit){
        auto* v=in.v->codecpar;
        map<string,vvencPresetMode> modes={{"faster",VVENC_FASTER},{"fast",VVENC_FAST},{"medium",VVENC_MEDIUM},{"slow",VVENC_SLOW}};
        require(modes.count(o.preset)>0,"Preset no valido");
        require(v->width%2==0&&v->height%2==0&&v->width<=8192&&v->height<=8192,"Dimensiones no admitidas");
        vvenc_config c{};
        verify(vvenc_init_default(&c,v->width,v->height,int(round(av_q2d(in.fps))),o.bitrate?o.kbps*1000:VVENC_RC_OFF,
                                  o.bitrate?VVENC_AUTO_QP:o.qp,modes.at(o.preset)));
        c.m_FrameRate=in.fps.num;c.m_FrameScale=in.fps.den;c.m_TicksPerSecond=-1;
        c.m_numThreads=o.threads;c.m_IntraPeriod=120;c.m_framesToBeEncoded=limit;c.m_RCNumPasses=1;
        if(o.frameLimit)c.m_maxParallelFrames=o.frameLimit;
        if(o.balance17){
            c.m_IBCMode=0;
            if(o.balance17>=2){
                c.m_MinQT[1]=8;
                c.m_ccalf=false;
                if(o.balance17==3){
                    // Keep fine intra detail. At UHD retain decoder refinement
                    // but bound the number of very small inter partitions.
                    if(v->width>=3840)c.m_MinQT[1]=16;
                    else c.m_DMVR=false;
                }
            }
        }
        if(o.rd20){
            c.m_SearchRange=64;c.m_minSearchWindow=40;
            c.m_MinQT[0]=8;
            if(o.strength20>=3&&v->width<3840)c.m_MinQT[1]=16;
        }
        // RD22's faster profile limits regular merge trials. Leave other
        // presets and the conservative strength at the chosen VVenC defaults.
        if(o.rd22 && o.strength20>=2 && modes.at(o.preset)==VVENC_FASTER && !c.m_Geo)
            c.m_maxNumMergeCand=3;
        if(o.policy26>=4){
            c.m_MinQT[0]=4;
            c.m_MinQT[1]=(o.policy26==5&&v->width>=3000)?8:16;
            if(o.policy26==5 && v->width>=3000)c.m_maxNumMergeCand=4;
        }
        c.m_verbosity=VVENC_ERROR;
        for(int i=0;i<2;i++)c.m_inputBitDepth[i]=c.m_internalBitDepth[i]=10;
        if(v->color_trc==AVCOL_TRC_SMPTE2084){
            require(v->color_space==AVCOL_SPC_BT2020_NCL,"HDR requiere BT.2020 PQ");
            c.m_HdrMode=VVENC_HDR_PQ_BT2020;
            for(int i=0;i<v->nb_coded_side_data;i++){
                auto& sd=v->coded_side_data[i];
                if(sd.type==AV_PKT_DATA_MASTERING_DISPLAY_METADATA&&sd.size>=sizeof(AVMasteringDisplayMetadata)){
                    auto& m=*(AVMasteringDisplayMetadata*)sd.data;
                    if(m.has_luminance&&m.has_primaries){
                        for(int k=0;k<6;k++)c.m_masteringDisplay[k]=unsigned(lround(av_q2d(m.display_primaries[(k/2+1)%3][k%2])*50000));
                        for(int k=0;k<2;k++)c.m_masteringDisplay[6+k]=unsigned(lround(av_q2d(m.white_point[k])*50000));
                        c.m_masteringDisplay[8]=unsigned(lround(av_q2d(m.max_luminance)*10000));
                        c.m_masteringDisplay[9]=unsigned(lround(av_q2d(m.min_luminance)*10000));
                    }
                }
            }
        }else require(v->color_trc==AVCOL_TRC_BT709||v->color_trc==AVCOL_TRC_UNSPECIFIED,"Solo SDR BT709 o HDR10 PQ");
        verify(vvenc_encoder_open(handle,&c));
        verify(vvenc_get_config(handle,&c));parallelFrames=c.m_maxParallelFrames;
        verify(vvenc_init_pass(handle,0,nullptr));
        vvenc_YUVBuffer_alloc_buffer(buf,VVENC_CHROMA_420,v->width,v->height);
        vvenc_accessUnit_alloc_payload(au,4*v->width*v->height+65536);
        verify(vvenc_get_headers(handle,au));
        require(au->payloadUsedSize>0,"Falta cabecera VVC");
    }
};
#include "frame_loop.hpp"
inline json profileReport(){
    const char* names[]={
#include "labels.inc"
    };
    auto data=trace::totals();
    vector<int> indices;double sum=0;
    for(int i=0;i<trace::Count;i++)if(i!=trace::P_IGNORE&&data[i].ns){
        indices.push_back(i);sum+=data[i].ns;
    }
    sort(indices.begin(),indices.end(),[&](int a,int b){return data[a].ns>data[b].ns;});
    json out=json::array();
    for(int i:indices)out.push_back({{"stage",names[i]},{"calls",data[i].calls},{"thread_ms",data[i].ns/1e6},{"percent",100.0*data[i].ns/sum}});
    return out;
}
struct RD25Exhausted:std::runtime_error{using std::runtime_error::runtime_error;};
inline Encoded convert(const Options& opt,bool gpu,const fs::path& raw){
    checkCancel();
    energy::Monitor monitor(opt.energy,gpu&&opt.scenes&&!opt.planner&&opt.energy,opt.threads);
    auto begin=Clock::now();
    trace::start(opt.profile);ctumeter::reset();
    rd30::reset(gpu&&opt.rd30,opt.meter30);
    trace::batches.clear();
    trace::vkdata={};trace::vkdata.enabled=gpu&&!opt.mctf23&&!opt.tz&&!opt.fieldME;
    field::adaptive=gpu&&opt.scenes;
    field::planner=gpu&&opt.planner;field::planQP=opt.qp;
    coop::reset(gpu&&opt.continuous,opt.pictureQuota,opt.adaptive9,opt.stagesMask);
    regional::reset((gpu&&opt.regional10)||opt.regionalCpu,gpu&&opt.regional10,opt.fieldAudit);
    regional::study=regional::device&&opt.study;
    regional::retain=regional::device&&opt.retainVk;
    regional::pixels=regional::active&&(opt.meter||opt.checkLimits);
    bounds::reset(regional::active&&opt.limits,regional::device&&opt.limits,regional::active&&opt.checkLimits);
    resident12::Session persistent(gpu&&opt.persistent12&&!opt.multi,opt.verify12);
    if(resident12::active)regional::audit=opt.verify12;
    regional::Schedule schedule;
    field::Session analysis(gpu&&!opt.persistent12&&(opt.fieldME||opt.continuous)&&coop::stage(8),opt.fieldFast,opt.fieldAudit||(coop::enabled&&opt.audit));
    raster::fastRaster=(opt.tz||opt.fastRaster)&&(gpu||!opt.serialControl);
    raster::dense=gpu&&opt.dense;raster::inter=gpu&&opt.inter;raster::resident=gpu&&(opt.frameCache||opt.continuous||opt.persistent12);
    multi13::autonomous=gpu&&opt.autonomous;
    multi13::shared15=coop::sync15=gpu&&opt.sync15;
    multi13::laneReady=false;
    multi13::rapid=gpu&&opt.rapid16;multi13::sprint=gpu&&opt.sprint16;
    multi13::balance=gpu?opt.balance17:0;
    multi13::directPixels=multi13::averagePixels=0;
    multi13::audit17=gpu&&opt.audit17;
    diag28::compact29=recon19::compact29=gpu&&opt.rd29;
    multi13::policy26=gpu?opt.policy26:0;
    multi13::integer26=multi13::skip26=multi13::merge26=multi13::leaf26=multi13::search26=0;
    multi13::complex27=multi13::queued27=multi13::alternatives26=multi13::confident26=0;
    for(auto& d:multi13::directions26)d=0;
    rd18::start(gpu&&opt.rd18,opt.qp);
    multi13::bank20=recon19::v20=gpu&&opt.rd20;
    recon19::v22=gpu&&opt.rd22;
    recon19::v21=gpu&&opt.rd21;
    recon19::fixed20=opt.fixed20;recon19::level20=opt.strength20;
    subpel172::begin(multi13::balance!=0,multi13::audit17);
    multi13::quant17=unsigned(std::clamp(std::lround(16.0*std::exp2((opt.qp-4)/6.0)),4L,2048L));
    raster::reset();raster::active=gpu&&(opt.tz||opt.autonomous)&&coop::stage(1);
    raster::audit=opt.audit||(multi13::autonomous&&opt.verify12);
    raster::perPicture=coop::enabled?opt.pictureQuota:opt.perPicture;
    raster::batchLimit=opt.batch;
    raster::hierarchical=opt.hierarchy;raster::slots=coop::enabled?1:opt.slots;raster::threshold=opt.tzMin;raster::limit=opt.tzLimit;
    for(auto& n:filters::dispatches)n=0;
    filters::stripePolicy.reset();
    filters::narrowStripe=opt.narrow;
    filters::stripeIssued=0;filters::stripeErrors=0;filters::stripeChecked=0;
    filters::stripes={};filters::stripeLimit=gpu?opt.stripes:0;
    filters::beginPass();filters::classic=opt.classic;
    filters::fuse=gpu&&opt.fuse;
    filters::quantUsed=0;filters::quantLevels=0;filters::quantErrors=0;
    filters::dynamicMode=gpu&&opt.dynamicMode;
    filters::meters[filters::Fraction].period=128;
    filters::pyramidLimit=gpu?opt.pyramid:0;
    filters::pyramidJobs=0;filters::pyramidFailures=0;filters::pyramidValues=0;filters::pyramidChecks=0;
    filters::resident=gpu&&opt.resident;
    filters::uploaded=filters::reused=0;
    filters::audit=opt.filterAudit||multi13::audit17;
    const unsigned trials172=multi13::balance?(multi13::audit17?96u:8u):0;
    lotes173::reset(gpu?opt.lotes173:0,opt.subpel);
    filters::meters[filters::Subpel].reset(lotes173::capacity?0:gpu&&opt.subpel?opt.subpel:trials172);
    filters::meters[filters::Fraction].reset(gpu?opt.frac:0);
    filters::dmvrWinners=0;filters::dmvrVerified=0;
    filters::meters[filters::SaoAll].reset(gpu&&opt.direct&&coop::stage(4)?opt.dmvr:0);
    filters::meters[filters::Dmvr].reset(gpu&&coop::stage(2)&&opt.dmvr?opt.dmvr:trials172);
    filters::meters[filters::Transform].reset(gpu&&opt.transform?opt.transform:trials172);
    unsigned samples17=multi13::balance?(multi13::audit17?64u:8u):0;
    filters::meters[filters::Sao].reset(gpu&&opt.sao?opt.sao:samples17);
    filters::meters[filters::Cov17].reset(samples17);
    filters::meters[filters::Tr16].reset(gpu&&opt.transform16?opt.transform16:trials172);
    filters::meters[filters::Tr32].reset(gpu&&opt.transform32?opt.transform32:trials172);
    filters::meters[filters::Alf].reset(gpu?opt.alf:0);
    filters::meters[filters::Offset].reset(gpu?opt.offset:0);
    if(multi13::autonomous){
        multi13::quota=multi13::shared15?8:2;multi13::adjustments=0;
        raster::perPicture=2;raster::threshold=1024;raster::limit=0;raster::slots=1;
        raster::inter=false;raster::hierarchical=false;
    }
    raster::overlap=gpu&&opt.batched;raster::prefixWork=0;
    filters::group173=lotes173::capacity && opt.dmvr>=64;
    filters::defer173=lotes173::capacity && filters::audit;
    Decoder d(opt);
    mctf23::Session temporal(gpu&&opt.mctf23,opt.audit23,opt.overlap24,opt.deep25);
    slot28::reset();
    if(!gpu||!opt.rd28)slot28::draining=true;
    multi13::Session multi(gpu&&opt.multi,opt.verify12,multi13::balance&&!opt.cache13?16:opt.cache13,d.in.v->codecpar->width,d.in.v->codecpar->height);
    if(multi13::active)regional::audit=opt.verify12;
    filters::FlowSession flowSession((raster::overlap&&coop::stage(6))||filters::group173||filters::defer173);
    std::future<bool> init173;
    if(lotes173::capacity)init173=std::async(std::launch::async,[]{
        std::vector<int> unused;
        return filters::refine({},0,unused);
    });
    std::future<void> filterInit;
    if(gpu&&((opt.direct&&coop::stage(6))||opt.subpel||opt.fuse||opt.lotes173))filterInit=std::async(std::launch::async,filters::prepareFilters);
    recon19::compact25=recon19::v22&&(recon19::compact29||(opt.policy26<5&&opt.compact25))&&d.in.v->codecpar->width%48==0;
    const bool uhdGuard27=recon19::v22&&int64_t(d.in.v->codecpar->width)*d.in.v->codecpar->height>=6000000;
    recon19::uhd27=uhdGuard27;
    recon19::shared28=gpu&&opt.rd28;
    const auto basePoolResets=diag28::poolResets.load();
    const auto baseBands28=diag28::bands.load();
    const auto baseCopies28=diag28::copies.load();
    recon19::isolated25=false;
#ifdef VVC_TEST_ISOLATED_MAPS
    recon19::isolated25=uhdGuard27&&!recon19::shared28;
#endif
    recon19::Session reconstructed(gpu&&opt.rd19,opt.quick19,opt.check19);
    pool16::Session tasks(gpu&&opt.pool16,gpu&&opt.stress16,opt.threads);
    raster::Session scheduler;
    int goal=opt.seconds?max(1,int(llround(av_q2d(d.in.fps)*opt.seconds))):0;
    Encoder enc;enc.init(opt,d.in,goal);
    if(opt.port){serveFrames(*opt.port,enc,gpu);return {};}
    Encoded e;e.raw=raw;
    e.headers.assign(enc.au->payload,enc.au->payload+enc.au->payloadUsedSize);
    ofstream out(raw,ios::binary);
    out.exceptions(ios::failbit|ios::badbit);
    unique_ptr<AVSHA,decltype(&av_free)> hash(av_sha_alloc(),av_free);
    av_sha_init(hash.get(),256);
    bool done=false,drain=false;
    double encoding=0,writing=0,setup=elapsed(begin);
    auto tick=Clock::now();
    d.fastInput=opt.pipeline && (gpu||!opt.serialControl);
    unique_ptr<FramePipe> pipe;
    if(d.fastInput)pipe=make_unique<FramePipe>(d,goal,opt.buffers);
    int fed=0;
    double waitInput=0;
    while(!done){
        checkCancel();
        auto started=Clock::now();
        vvencYUVBuffer* input=nullptr;
        if(!drain){
            if(pipe)input=pipe->get();
            else if((!goal||fed<goal)&&d.next(enc.buf))input=enc.buf;
            drain=input==nullptr;
            if(drain)slot28::draining=true;
            if(input&&regional::device&&!opt.persistent12){
                const auto& p=input->planes[0];
                schedule.feed(fed,p,[&](const int16_t* prev){
                    field::Plane ref{prev,p.width,fed-1};
                    field::submit(p.width,p.height,{p.ptr,p.stride,fed},&ref,1);
                });
            }
            if(input&&!pipe&&multi13::rapid){
                const auto& p=input->planes[0];
                multi13::ahead(fed,{p.ptr,p.stride,p.width,p.height});
            }
            if(input)++fed;
        }
        waitInput+=elapsed(started);
        require(fed>0,"Tramo sin fotogramas");
        auto t=Clock::now();
        enc.au->payloadUsedSize=0;
        enc.verify(vvenc_encode(enc.handle,input,enc.au,&done));
        encoding+=elapsed(t);
        if(pipe&&input)pipe->release();
        monitor.tick();
        auto& u=*enc.au;
        if(u.payloadUsedSize){
            t=Clock::now();
            out.write((char*)u.payload,u.payloadUsedSize);
            av_sha_update(hash.get(),u.payload,u.payloadUsedSize);
            require(u.ctsValid && u.dtsValid && u.cts==int64_t(u.poc),"Tiempos de VVenC no validos");
            e.units.push_back({u.payloadUsedSize,u.cts,u.dts,u.rap});
            writing+=elapsed(t);
        }
        if(elapsed(tick)>2000){cout<<"  "<<fed<<" leidos, "<<e.units.size()<<" codificados"<<endl;tick=Clock::now();}
    }
    if(mctf23::overlap)mctf23::drain();
    pipe.reset();
    out.close();
    int rc=vvenc_encoder_close(enc.handle);enc.handle=nullptr;
    require(!rc&&d.n==int(e.units.size()),"Cuenta de fotogramas incorrecta");
    require(!goal||goal==d.n,"Tramo mas largo que la entrada");
    vector<bool> seen(d.n);
    for(auto u:e.units){
        require(u.pts>=0&&u.pts<d.n&&!seen[u.pts]&&u.dts<=u.pts,"Orden VVC inesperado");
        seen[u.pts]=true;
    }
    persistent.finish();multi.finish();
    auto& v=trace::vkdata;
    flowSession.finish();
    scheduler.finish();
    auto gridSubmissions=v.calls;
    if(multi13::active)multi13::mergeTelemetry();
    analysis.finish();
    monitor.tick(true);
    auto fsME=field::result();
    if(field::enabled){
        require(!fsME.failed&&!fsME.wrong&&(!opt.fieldAudit||fsME.checked),"Error de preanalisis Vulkan");
        if(regional::device)cout<<"Regional "<<fsME.blocks*4<<" regiones, "<<regional::hits.load()<<" predicciones, "<<regional::bound.load()<<" limites mejorados, "<<fsME.validated<<" comprobaciones."<<endl;
        else cout<<"Campo "<<fsME.maps<<" mapas, "<<fsME.sends<<" envios, "<<field::seeds.load()<<" predicciones, "<<field::reduced.load()<<" barridos reducidos, "<<field::splits.load()<<" particiones omitidas"<<endl;
    }
    if(filterInit.valid())filterInit.get();
    if(init173.valid())require(init173.get(),"Inicio de lotes Vulkan");
    auto tz=raster::snapshot();
    if(raster::active){
        cout<<"TZ: "<<tz.grids<<" barridos, "<<tz.candidates<<" candidatos, "<<gridSubmissions<<" envios, "<<tz.audited<<" comprobados, "<<tz.mismatch<<" errores. Histograma:";
        for(auto x:tz.histogram)cout<<" "<<x;
        cout<<endl;
        require(!tz.failed&&!tz.mismatch&&(!raster::audit||tz.audited==tz.candidates),"Error en TZ Vulkan");
        if(!v.calls&&!opt.audit&&opt.mode!="auto")cout<<"Sin barridos elegibles, se uso SIMD."<<endl;
        else require(v.calls>0,"Ningun barrido elegible. Baja --tz-min o elige otro tramo.");
    }else if(gpu&&!opt.mctf23&&!opt.fieldME&&!opt.adaptive9)require(!v.failed&&v.calls,"El shader no se activo. Usa un tramo mas largo o --modo cpu");
    uint8_t digest[32];av_sha_final(hash.get(),digest);
    ostringstream hexstr;for(auto b:digest)hexstr<<hex<<setw(2)<<setfill('0')<<int(b);
    e.hash=hexstr.str();e.first=d.first;
    if(mctf23::active)setup+=mctf23::stats.init;
    double wall=elapsed(begin);
    e.report={{"mode",gpu?((opt.tz||opt.fieldME)&&!opt.mctf23&&!v.calls&&!fsME.sends&&!filters::dispatches[filters::Dmvr]&&!filters::dispatches[filters::SaoAll]?"cpu-simd":"vulkan"):"cpu"},{"frames",d.n},{"fps",1000*d.n/wall},{"sha256",e.hash},
        {"max_parallel_frames",enc.parallelFrames},{"threads",opt.threads},{"input_buffers",d.fastInput?opt.buffers:0},{"batch_limit",opt.batch},
        {"width",d.in.v->codecpar->width},{"height",d.in.v->codecpar->height},{"direct_vk_frames",d.directFrames},{"decoder",d.videoVk?"Vulkan Video":d.ctx->codec->name},
        {"raster_simd",raster::fastRaster},{"pipeline",d.fastInput},{"input_wait_ms",waitInput},{"simd_frames",d.packedFrames},
        {"video_bytes",fs::file_size(raw)},{"wall_ms",wall},{"setup_ms",setup},{"steady_ms",wall-setup},{"steady_fps",wall>setup?1000*d.n/(wall-setup):0.0},{"decode_ms",d.decodeMs},
        {"copy_convert_ms",d.convertMs},{"encode_api_ms",encoding},{"write_hash_ms",writing},
        {"gpu",{{"device",v.gpu},{"batches",v.calls},{"blocks",v.blocks},{"init_ms",v.setup},{"upload_ms",v.upload},
            {"submit_wait_ms",v.submitWait},{"read_ms",v.download},{"timed_batches",v.queries},{"shader_ms",v.device}}},
        {"stages",profileReport()}};
    if(mctf23::active){
        auto& a=mctf23::stats;
        if(!a.frames)cout<<"VVenC no selecciono cuadros para filtrado temporal en este tramo."<<endl;
        if(!a.refs&&!opt.rd22)e.report["mode"]="cpu-simd";
        e.report["mctf23"]={{"device",a.name},{"bytes",a.bytes},{"local",a.local},{"shared_queue",a.sharedQueue},{"uploads",a.uploads},{"hits",a.hits},
            {"refs",a.refs},{"blocks",a.blocks},{"filtered",a.frames},{"pixels",a.pixels},{"submits",a.submits},
            {"dispatches",a.dispatches},{"audit",opt.audit23},{"mv_diff",a.mvDiff},{"metric_diff",a.metricDiff},
            {"y_diff",a.diff[0]},{"u_diff",a.diff[1]},{"v_diff",a.diff[2]},{"max_diff",a.maxDiff},
            {"timed",a.timed},{"pyramid_gpu_ms",a.times[0]},{"integer_gpu_ms",a.times[1]},{"fractional_gpu_ms",a.times[2]},
            {"neighbors_gpu_ms",a.times[3]},{"metrics_gpu_ms",a.times[4]},{"blend_gpu_ms",a.times[5]},
            {"init_ms",a.init},{"search_ms",a.search},{"blend_ms",a.blend},{"wait_ms",a.wait}};
        if(mctf23::overlap){
            require(a.ahead==a.consumed+a.discarded,"MCTF24: lotes pendientes");
            if(mctf23::deep)e.report["async25"]={{"peak",a.peak},{"lanes",a.lanes},{"diagonals_saved",a.skipped},
                {"vector_bytes",12*a.packed},{"vector_bytes_saved",4*a.packed}};
            e.report["overlap24"]={{"prefetched",a.ahead},{"consumed",a.consumed},{"discarded",a.discarded},
                {"ready",a.ready},{"deferred_blends",a.lateBlend},{"ready_blends",a.readyBlend},
                {"planned_blends",a.plannedBlends},{"reused_blends",a.reusedBlends},
                {"polls",a.polls},{"poll_ms",a.pollMs},{"search_lead_ms",a.leadMs},{"blend_lead_ms",a.blendLeadMs},
                {"search_wait_ms",a.searchWait},{"blend_wait_ms",a.blendWait}};
        }
        if(!opt.rd22){
            auto& base=e.report["gpu"];
            base["device"]=a.name;base["batches"]=a.submits;base["blocks"]=a.blocks;base["init_ms"]=a.init;
            base["timed_batches"]=a.timed;base["shader_ms"]=a.times[0]+a.times[1]+a.times[2]+a.times[3]+a.times[4]+a.times[5];
            base["submit_wait_ms"]=a.wait;
        }
        if(opt.audit23)cout<<"Diferencias MCTF23: vectores "<<a.mvDiff<<", metricas "<<a.metricDiff<<", YUV "<<a.diff[0]+a.diff[1]+a.diff[2]<<endl;
        cout<<(mctf23::deep?"MCTF25 ":mctf23::overlap?"MCTF24 ":"MCTF23 ")<<a.name<<", "<<a.frames<<" filtrados, "<<a.refs<<" referencias, "<<a.submits<<" envios"<<endl;
    }
    if(field::planner){
        auto& z=fsME;
        require(z.accepted&&(!opt.fieldAudit||z.validated),"Faltan mapas Plan7");
        e.report["plan7"]={{"actions",z.actions},{"modes",z.modes},{"filters",z.filters},{"shapes",z.shapes},
            {"quick",z.quick},{"paired",z.paired},{"checked",z.validated},{"queries",field::decisions.load()}};
    }
    if(opt.energy)e.report["energy"]={{"cpu_seconds",monitor.cpu},{"samples",monitor.samples},
        {"gpu_joules",monitor.joules},{"gpu_sampled_s",monitor.seconds},{"gpu_watts",monitor.seconds?monitor.joules/monitor.seconds:0},
        {"adaptive",monitor.govern},{"changes",monitor.changes}};
    if(opt.rd30){
        require(!rd30::mismatch,"RD30 SSE mismatch");
        e.report["rd30"]={{"rotate",rd30::rotate},{"pairs",rd30::pairs},{"peer_bytes",rd30::peerBytes},{"peer_jobs",rd30::peerJobs},
            {"both_pending",rd30::dualPending},{"prediction_reads",rd30::hints.load()},{"same_tile",rd30::same.load()},
            {"sse_built",rd30::tiles.load()},{"sse_reuse",rd30::reuse.load()},{"sse_related",rd30::related.load()},{"errors",rd30::mismatch.load()}};
    }
    if(opt.meter30){
        auto& m=e.report["dependencies30"];
        m={{"ctus",rd30::ctus.load()},{"stalled",rd30::stalled.load()},{"switches",rd30::changes.load()},
           {"max_ms",rd30::slowest.load()/1e6},{"encoding_ms",rd30::encodeNs.load()/1e6},
           {"source_waits",rd30::planWaits.load()},{"source_wait_ms",rd30::planNs.load()/1e6}};
        const char* names[]={"left","reference","above","above_right"};
        for(int i=0;i<4;i++)m[names[i]]={{"polls",rd30::polls[i].load()},{"ms",rd30::elapsed[i].load()/1e6}};
    }
    if(opt.profile){
        auto& list=ctumeter::records;
        std::sort(list.begin(),list.end(),[](auto& a,auto& b){return a.wait>b.wait;});
        auto& dep=e.report["ctu_dependencies"];
        dep={{"count",ctumeter::total},{"wait_ms",ctumeter::waited},{"encode_ms",ctumeter::encoded},
             {"left",ctumeter::reasons[0]},{"reference",ctumeter::reasons[1]},{"above",ctumeter::reasons[2]},
             {"above_right",ctumeter::reasons[3]},{"sampled",list.size()}};
        for(size_t i=0;i<std::min<size_t>(list.size(),100);i++){
            auto& s=list[i];
            dep["longest"].push_back({{"poc",s.poc},{"ctu",s.addr},{"first",s.reason},{"polls",s.polls},{"wait_ms",s.wait},{"encode_ms",s.encode}});
        }
    }
    e.report["field"]={{"enabled",field::enabled},{"turbo",field::turbo},{"pictures",fsME.accepted},{"maps",fsME.maps},
        {"rd_candidates",9ull*fsME.blocks*unsigned(field::enabled)},{"rtx50_subgroups",fsME.blackwell},{"guarded",fsME.guarded},{"preplanned",fsME.ahead},{"max_lead",fsME.maxLead},{"tree_nodes",fsME.nodes},{"tree_splits",fsME.branches},{"busy",fsME.dropped},{"device_local",fsME.local},{"scenes",std::vector<uint64_t>(fsME.scenes,fsME.scenes+3)},{"fanout",std::vector<uint64_t>(fsME.fanout,fsME.fanout+4)},{"classes",std::vector<uint64_t>(fsME.classes,fsME.classes+4)},{"temporal",fsME.temporal},{"direct",fsME.direct},{"uploads",fsME.uploads},{"hits",fsME.hits},{"bytes",fsME.bytes},
        {"snapshot_ms",fsME.copyMs},{"checked",fsME.checked},{"wrong",fsME.wrong},{"seeds",regional::device?regional::hits.load():field::seeds.load()},
        {"tighter",regional::device?regional::bound.load():field::tightened.load()},{"fallback",field::fallback.load()},{"short_scans",field::reduced.load()},{"split_skips",field::splits.load()},{"rd_reused",field::rd.load()},{"leaves",field::leaves.load()},{"directional",field::directional.load()}};
    if(!fsME.preview.empty()){
        auto& map=e.report["field"]["preview"];
        map={{"poc",fsME.sample},{"reference",fsME.reference},{"cols",fsME.cols},{"rows",fsME.rows},{"moving",fsME.moving}};
        auto& vectors=map["vectors"];vectors=json::array();
        for(auto mv:fsME.preview)vectors.push_back({mv.x,mv.y,mv.sad,mv.still});
    }
    auto& policy=filters::stripePolicy;
    auto stripe=filters::stripes;
    if(lotes173::capacity){
        require(!filters::stripeErrors && stripe.blocks==lotes173::consumed.load() &&
            (!filters::audit||filters::stripeChecked==stripe.candidates),"Falló la validación por lotes MCTF");
        e.report["lotes173"]={{"capacity",lotes173::capacity},{"blocks",stripe.blocks},{"subpel_jobs",3*stripe.blocks},
          {"candidates",stripe.candidates},{"submissions",stripe.batches},{"checked",filters::stripeChecked.load()},
          {"ready",lotes173::readyRows.load()},{"late",lotes173::lateRows.load()},
          {"dmvr_peak",filters::group173?filters::perf.dmvrPeak:0u},
          {"dmvr_packets",filters::group173?filters::perf.dmvr:0u},
          {"dmvr_ready",filters::group173?filters::perf.readyDmvr.load():0ull},
          {"transform_audit_peak",filters::defer173?filters::perf.transformPeak:0u},
          {"worker_wait_ms",lotes173::waitNs.load()/1e6},{"producer_ms",lotes173::producerNs.load()/1e6}};
    }
    if(gpu&&opt.stripes){
        cout<<"Franjas "<<stripe.batches<<" bloques "<<stripe.blocks<<" candidatos "<<stripe.candidates<<" errores "<<filters::stripeErrors.load()<<endl;
        require(!filters::stripeErrors&&(!opt.filterAudit||(stripe.batches&&filters::stripeChecked==stripe.candidates)),"Error en franjas MCTF");
    }
    e.report["stripes"]={{"stride",policy.stride.load()},{"busy",policy.busy.load()},{"samples",policy.samples},{"cpu_us",1000*policy.cpu},{"gpu_us",1000*policy.gpu},{"temporary_bits",opt.narrow?16:32},{"batches",stripe.batches},{"blocks",stripe.blocks},{"candidates",stripe.candidates},{"peak",stripe.peak},
        {"local",stripe.local},{"upload_bytes",stripe.uploaded},{"read_bytes",stripe.read},{"legacy_input_bytes",stripe.legacy},
        {"dispatch_ms",stripe.dispatchMs},{"checked",filters::stripeChecked.load()},{"errors",filters::stripeErrors.load()}};
    e.report["fusion"]={{"levels",filters::quantLevels.load()},{"used",filters::quantUsed.load()},{"errors",filters::quantErrors.load()}};
    require(!filters::quantErrors,"Error de precuantizacion");
    const char* labels[]={"","fraction","dmvr","transform8","sao","transform16","transform32","alf","offset","subpel","sao_all","cov17"};
    if(regional::active){
        if(multi13::active){
            const auto& z=multi13::stats;
            require(!z.failed&&!z.errors,"Error de busqueda multi");
            if(opt.verify12)require(z.checked&&regional::hits&&regional::hits==regional::samples.load(),"Sin predicciones multi verificables");
            e.report["multi"]={{"requested",opt.cache13},{"slots",z.slots},{"occupied",z.occupied},{"peak_slots",z.live},
                {"buffer",z.allocated},{"readback",8388608},{"heap",z.heap},{"budget",z.budget},{"usage_before",z.usage},
                {"local",z.local},{"bytes",z.bytes},{"built",z.uploads},{"reused",z.reuse},{"evicted",z.evicted},{"reloads",z.reloads},
                {"submissions",z.batches},{"references",z.refs},{"peak_refs",z.peak},{"grids",z.grids},{"checked",z.checked},{"errors",z.errors},
                {"used",regional::hits.load()},{"late",multi13::late.load()},{"missing",multi13::missing.load()},
                {"dropped",multi13::drops.load()},{"queries",multi13::queries.load()},{"saved",multi13::saved.load()},
                {"matched",multi13::exact.load()},{"small",multi13::hits[0].load()},{"large",multi13::hits[1].load()},{"rect",multi13::hits[2].load()}};
            if(multi13::autonomous){
                if(opt.verify12)require(tz.audited&&tz.grids,"Sin barridos TZ completos para verificar");
                e.report["autonomous"]={{"copy_batches",z.grows+z.shrinks},{"initial",z.initial},{"high",z.high},{"peak_bytes",z.peakBytes},
                    {"budget_polls",z.checks},{"min_free",z.minBudget},{"grows",z.grows},{"shrinks",z.shrinks},
                    {"denied",z.denied},{"original_raw",z.original},{"original_sent",z.packed},
                    {"reused_sads",z.reusedSads},{"final_quota",multi13::quota.load()},{"adjustments",multi13::adjustments.load()},{"tz_batches",gridSubmissions},{"tz_grids",tz.grids},
                    {"tz_candidates",tz.candidates},{"tz_checked",tz.audited}};
            }
            if(pool16::capacity){
                require(pool16::parked==pool16::continued.load()&&!pool16::live.load()&&pool16::leases==pool16::returned.load(),"CTU sin completar");
                if(multi13::balance){
                    if(recon19::v20){
                        if(recon19::v22){
                            const auto& z=recon19::s22;
                            if(opt.rd29){
                                require(recon19::bytes28<=recon19::baseline29 && !recon19::material27 && !recon19::hits27,"RD29 map layout");
                                e.report["rd29"]={{"equivalent28",recon19::baseline29},{"read",recon19::bytes28},
                                    {"predictions",recon19::eligible29.load()},{"local_copies",recon19::local29.load()},
                                    {"timeline",recon19::timeline29},{"peak",slot28::peak29.load()},{"tunes",slot28::tunes29.load()},
                                    {"tree_skips",recon19::avoidedTrees29},{"host_waits",recon19::waits29}};
                            }
                            if(opt.rd28){
                                require(!mctf23::stats.submits||mctf23::stats.sharedQueue,"MCTF28 queue mismatch");
                                require(diag28::owners==1 && !diag28::faults && !diag28::errors && !z.restarts25,
                                    "RD28 device or validation failure");
                                e.report["rd28"]={{"validation",diag28::mode},{"errors",diag28::errors.load()},
                                    {"loader_manifest_issues",diag28::manifestIssues.load()},{"warnings",diag28::warnings.load()},{"devices",diag28::owners.load()},
                                    {"children",diag28::children.load()},{"queue0_shared",true},{"paced_maps",uhdGuard27},
                                    {"offered",slot28::offered.load()},{"ran",slot28::ran.load()},
                                    {"cancelled",slot28::expired.load()},{"bypassed",slot28::bypassed.load()},{"nvtx_compiled",diag28::nvtxAvailable()},{"reads",recon19::bytes28},
                                    {"pool_resets",diag28::poolResets.load()-basePoolResets},{"bands",diag28::bands.load()-baseBands28},{"copies",diag28::copies.load()-baseCopies28}};
                            }
                            e.report["rd22"]={{"uhd_guard",uhdGuard27&&!recon19::isolated25&&!recon19::shared28},{"isolated25",recon19::isolated25},{"restarts25",z.restarts25},{"packed25",recon19::compact25},{"upload_saved25",z.saved25},{"reference_hits",z.hits},{"winners",z.winners},{"checked_winners",z.checked},
                                {"fallback",z.missed.load()},{"identity",z.direct.load()},{"identity_checked",z.idChecks.load()},
                                {"cpu_while_pending",z.pending.load()},{"overlap_maps",z.overlap.load()},
                                {"deferred",z.copies.load()},{"materialized",z.restored.load()},
                                {"gpu_tu",z.tus},{"gpu_pixels",z.samples},{"verified_pixels",z.verified},{"residual_ms",z.residualMs}};
                        }
                        if(recon19::v21){
                            const auto& z=recon19::s21;
                            e.report["rd21"]={{"quarter",z.quarter.load()},{"saved",z.eligible.load()},{"replayed",z.reused.load()},
                                {"replayed_fractional",z.fractional.load()},{"replayed_gpu",z.fromGpu.load()},{"restored",z.restored.load()},{"checked",z.verified.load()},
                                {"protected",z.protectedRD.load()},{"votes",z.votes.load()},{"trees",z.trees},{"checked_trees",z.tested},{"slots",z.capacity}};
                        }
                        const auto& z20=recon19::s20;
                        e.report["rd20"]={{"bank_mask",recon19::bankMask()},{"resident",recon19::resident20()},
                            {"fast_matches",z20.bypass.load()},{"fractional_used",z20.frac.load()},{"guided",z20.guided.load()},
                            {"leaves",z20.leaves.load()},{"veto",z20.quantVeto.load()},{"skipped",z20.skipped.load()},
                            {"trial_maps",z20.probes.load()},{"avoided",z20.avoided.load()},{"checked",z20.audited},
                            {"ema_ms",z20.avgMs.load()},{"strength",opt.strength20},{"fixed",opt.fixed20}};
                    }
                    if(recon19::enabled){
                        auto& r=recon19::stats;
                        e.report["rd19"]={{"submissions",r.submissions},{"tiles",r.tiles},{"upload",r.upload},{"download",r.download},
                            {"leaves",r.leaves.load()},{"late",r.late.load()},{"waits",r.waits.load()},{"saved",r.saved},{"copy_ms",r.copyMs},{"device_ms",r.deviceMs},
                            {"wait_ms",r.waitMs},{"prep_ms",r.prepMs},{"matches",r.hits.load()},{"rejected",r.miss.load()},{"pixels",r.samples.load()},
                            {"reuse",r.reuse.load()},{"fast",r.fast.load()},{"errors",r.errors.load()},{"checked",r.checked.load()}};
                        if(recon19::exhausted25&&!opt.check19&&!opt.audit23&&!opt.audit17&&!opt.filterAudit)
                            throw RD25Exhausted("RD25: dispositivo perdido tras reintento");
                        if(r.errors)throw runtime_error(string("RD: error en calculo o auditoria ")+e.report["rd19"].dump());
                    }
                    if(rd18::enabled){
                        const auto& r=rd18::totals;
                        if(multi13::policy26){
                            const auto n=multi13::alternatives26;
                            const auto& dirs=multi13::directions26;
                            const auto quarter=dirs[5]+dirs[6]+dirs[7]+dirs[8];
                            const auto trials=r.grids*4+(multi13::policy26>=5?32:16)*n;
                            require(r.grids&&dirs[0]+dirs[1]+dirs[2]+dirs[3]+dirs[4]+quarter==r.grids,"RD26 incompleto");
                            e.report["rd26"]={{"policy",multi13::policy26},{"expanded",n},{"blocks",r.grids},
                                {"options",trials},{"fractional",r.grids-dirs[0]},{"directions",dirs},
                                {"checked_options",multi13::audit17?trials:0},{"confident",multi13::confident26},
                                {"quarter",quarter},{"protected_complex",multi13::complex27},{"peak_queue",multi13::queued27},
                                {"integer_confirmed",multi13::integer26.load()},{"merge_short",multi13::merge26.load()},{"skip_residual",multi13::skip26.load()},
                                {"search_short",multi13::search26.load()},{"extra_leaf",multi13::leaf26.load()}};
                        }
                        if(recon19::rd27)e.report["rd27"]={{"payload_hits",recon19::hits27.load()},
                            {"restored",recon19::material27.load()},{"tested_payloads",recon19::tested27.load()},
                            {"exact_zero",recon19::exact27.load()},{"protected",recon19::protected27.load()},
                            {"tree_nodes",recon19::s21.trees*21}};
                        auto t=subpel172::totals();
                        require(!r.errors && (!multi13::audit17 || r.checks==4*r.grids),"RD18 no coincide con CPU");
                        e.report["rd18"]={{"maps",r.frames},{"blocks",r.grids},{"options",4*r.grids},{"peak_blocks",r.peak},
                          {"zero",r.choices[0]},{"dct2",r.choices[1]},{"dst7",r.choices[2]},{"dct8",r.choices[3]},
                          {"changed",r.changed},{"checked",r.checks},{"errors",r.errors},{"peak_scores_bytes",16*r.peak},
                          {"tu_prepared",t.rdPrepared},{"tu_reused",t.rdReused},{"single",t.rdSingle},{"hint_reads",t.rdVisits},
                          {"single_by_side",t.rdShape},{"scores_device_local",r.local}};
                    }
                    auto c172=subpel172::totals();
                    e.report["subpel172"]={{"dmvr_grids",c172.dmvr},{"dmvr_interior",c172.interior},{"mctf_zero",c172.zero},{"mctf_columns",c172.grid},{"inverse_dc",c172.dc},{"forward_vk",c172.transforms},{"mctf_saved_bytes",c172.savedMctf},{"transform_saved_bytes",c172.savedTr}};
                    e.report["balance17"]={{"level",multi13::balance},{"average_pixels",multi13::averagePixels.load()},{"dmvr_direct_pixels",multi13::directPixels.load()},{"map_read_bytes",z.mapBytes},{"satd_trials",z.trials},{"rd_options",z.trials*2},{"audit",multi13::audit17},{"checked",z.checked},{"preserved",multi13::protectedBlocks.load()},
                        {"searches",multi13::protectedSearch.load()},{"rd",multi13::protectedRD.load()}};
                }
                e.report["pool16"]={{"sprint",multi13::sprint},{"histograms",multi13::observedFrames.load()},
                    {"alf_skips",multi13::alfFrames.load()},{"sao_skips",multi13::saoFrames.load()},{"single_rd",multi13::singleRD.load()},{"skip_pass",multi13::skipPass.load()},
                    {"reduced_me",multi13::reducedME.load()},{"seeds",multi13::seeds.load()},{"intra",multi13::intraSkips.load()},{"rapid",multi13::rapid},{"shortcuts",multi13::shortcut.load()},{"merge",multi13::reuseMerge.load()},
                    {"splits",multi13::prunedSplits.load()},{"peak_map_blocks",multi13::peakWork.load()},{"groups",pool16::groups.load()},{"max_groups",pool16::maxGroups.load()},{"contexts",pool16::capacity},{"leases",pool16::leases.load()},{"peak",pool16::peak.load()},
                    {"full",pool16::misses.load()},{"parked",pool16::parked.load()},{"continued",pool16::continued.load()},
                    {"peak_pending",pool16::peakPending.load()},{"migrated",pool16::migrated.load()},{"wins",pool16::wins.load()},{"reused",pool16::reused.load()}};
            }
            if(multi13::shared15){
                require(multi13::laneReady&&!tz.failed&&coop::suspended==coop::resumed.load(),"Error de coordinacion TZ");
                json bands=json::array();
                for(const auto& h:raster::latency)
                    bands.push_back({{"cpu_ns",h.cpu.load()},{"gpu_ns",h.gpu.load()},{"samples",h.sampled.load()},
                        {"completed",h.completed.load()},{"cpu_selected",h.routedCPU.load()}});
                e.report["sync15"]={{"shared_device",true},{"warm",multi13::warm},{"queues",multi13::queueCount},
                    {"map_interval",multi13::mapInterval.load()},{"map_changes",multi13::mapChanges},{"maps_skipped",multi13::bypassedMaps.load()},
                    {"copies",z.transfers},{"suspended",coop::suspended.load()},{"resumed",coop::resumed.load()},
                    {"filters",coop::tzHelp.load()},{"blocked_ms",coop::blockedNs.load()/1e6},{"bands",bands}};
            }
            cout<<"Multi "<<z.slots<<" plazas, "<<z.batches<<" envios, "<<z.reuse<<" reutilizaciones, "<<regional::hits.load()<<" predicciones."<<endl;
        }
        if(resident12::active){
            const auto& z=resident12::stats;
            require(!z.failed&&!z.errors,"Error de busqueda persistente");
            if(opt.verify12)require(z.checked&&resident12::hits&&regional::hits==regional::samples.load(),"Sin predicciones verificables");
            e.report["persistent"]={{"submissions",z.submissions},{"grids",z.grids},{"peak",z.peak},{"slots",z.grids*64},
                {"pruned",z.pruned},{"built",z.builds},{"reused",z.reuse},{"bytes",z.bytes},{"checked",z.checked},
                {"errors",z.errors},{"local",z.local},{"drain_ms",z.drain},{"used",resident12::hits.load()},
                {"late",resident12::pending.load()},{"different",resident12::other.load()},{"dropped",resident12::drops.load()},
                {"queries",resident12::lookup.load()}};
            cout<<"Persistente "<<z.submissions<<" envios, "<<z.grids<<" cuadriculas, "<<resident12::hits.load()<<" predicciones."<<endl;
        }
        require(!bounds::errors,"Discrepancia en cotas Vulkan");
        if(bounds::verify)require(bounds::checked&&!bounds::fail,"Falta validar cotas");
        if(bounds::enabled||regional::pixels){
            auto counts=[](const regional::Counts& c)->json{
                return {{"pairs",c.pairs.load()},{"full",c.full.load()},{"calls",c.calls.load()},{"early",c.early.load()}};
            };
            e.report["bounds"]={{"active",bounds::enabled},{"grids",bounds::grids.load()},{"candidates",bounds::tested.load()},
                {"skipped_groups",bounds::skip.load()},{"skipped_candidates",bounds::skippedLanes.load()},
                {"gpu_grids",bounds::sent.load()},{"gpu_candidates",bounds::evaluated.load()},{"checked",bounds::checked.load()},
                {"busy",bounds::busy.load()},{"device_local",bool(bounds::local.load())},{"errors",bounds::errors.load()},
                {"worker_ms",bounds::elapsed.load()/1e6},{"failed",bounds::fail.load()},{"bytes",bounds::upload.load()},
                {"sad",counts(regional::actual)},{"baseline",counts(regional::control)}};
        }
        require(!regional::pairedErrors,"Discrepancia en busqueda regional");
        if(opt.fieldAudit)require(fsME.validated==fsME.blocks*4&&fsME.blocks,"Auditoria de regiones incompleta");
        e.report["regional"]={{"device",regional::device},{"pairs",regional::snapshots.load()},
            {"regions",fsME.blocks*4},{"candidates",fsME.blocks*64},{"peak",regional::peak.load()},
            {"checked",fsME.validated},{"hits",regional::hits.load()},{"misses",regional::misses.load()},
            {"tighter",regional::bound.load()},{"samples",regional::samples.load()},{"wins",regional::wins.load()},
            {"errors",regional::pairedErrors.load()},{"plain_ms",regional::plain.load()/1e6},
            {"seeded_ms",regional::seeded.load()/1e6},{"host_ms",regional::host.load()/1e6},
            {"dispatch_ms",regional::dispatch.load()/1e6},{"interval",regional::period},{"changes",regional::changes}};
        auto& report=e.report["regional"];
        report["reused"]=fsME.reusedEngine;
        report["first_dispatch_ms"]=fsME.firstSend;
        const char* phases[]={"loader","instance","enumeration","device","buffers","layout_shader","pipeline","commands"};
        for(int i=0;i<8;i++)report["startup_ms"][phases[i]]=fsME.startup[i];
        if(regional::study){
            const char* variants[]={"plain","child16","parent32","zero","incumbent"};
            const char* ages[]={"current","1-3","4-11"};
            for(int a=0;a<3;a++)for(int i=0;i<5;i++){
                const auto& v=regional::trials[a][i];
                report["trials"][ages[a]][variants[i]]={{"count",v.count.load()},{"tight",v.tight.load()},
                    {"exact",v.exact.load()},{"quartets",v.quartets.load()},{"faster",v.faster.load()},{"ns",v.time.load()}};
                if(i==0)report["oracle"][ages[a]]={{"quartets",v.idealGroups.load()},{"improvable",v.improvable.load()}};
            }
        }
    }
    if(coop::adaptive){
        auto& a=e.report["adaptive"];
        a={{"mask",coop::mask},{"filter_hints",coop::queued.load()},{"queue_pops",coop::attempts.load()},
           {"shared_grids",coop::shared.load()},{"shared_window_bytes",coop::bytes.load()},
           {"complete_grids",coop::regions.load()}};
        const char* labels9[]={"tz","dmvr","sao"};
        for(unsigned i=0;i<3;i++){
            const auto& c=coop::control[i];
            a[labels9[i]]={{"limit",c.limit.load()},{"samples",c.samples.load()},{"changes",c.changes.load()}};
        }
    }
    if(coop::enabled){
        e.report["continuous"]={{"budget",opt.pictureQuota},{"tz_help",coop::tzHelp.load()},
            {"dmvr_help",coop::dmvrHelp.load()},{"tz_park",coop::tzPark.load()},{"dmvr_park",coop::dmvrPark.load()},
            {"dmvr_cross",coop::cross.load()},{"dmvr_ahead",coop::lead.load()},{"frame_dispatch",fsME.sends},
            {"frame_blocks",fsME.blocks},{"frame_shader_ms",fsME.shaderMs},
            {"dispatch_total",v.calls+fsME.sends+filters::dispatches[filters::Dmvr]+filters::dispatches[filters::SaoAll]}};
    }
    if(opt.batched&&gpu){
        const auto& p=filters::perf;
        require(p.yielded==p.resumed,"SAO pendiente");
        e.report["overlap"]={{"tz_prefix_candidates",raster::prefixWork.load()},{"sao_yield",p.yielded.load()},
            {"sao_resume",p.resumed.load()},{"dmvr_prefix_blocks",p.host.load()},{"dmvr_ready",p.readyDmvr.load()},
            {"dmvr_packets",p.dmvr},{"merged_packets",p.merged},{"peak_filter_jobs",p.peak}};
    }
    if(opt.direct&&gpu)e.report["direct"]={{"dmvr_winners",filters::dmvrWinners.load()},{"dmvr_verified",filters::dmvrVerified.load()},{"unlimited",!opt.tzLimit&&!opt.pictureQuota}};
    for(int i=1;i<filters::Size;i++){
        auto& m=filters::meters[i];
        if(!m.limit)continue;
        cout<<labels[i]<<" valores "<<m.values<<" comprobados "<<m.checked<<" errores "<<m.errors<<endl;
        if((opt.dynamicMode||opt.direct)&&!m.values&&!m.errors&&!opt.filterAudit)continue;
        if(multi13::balance && (i==filters::Cov17||i==filters::Sao||i==filters::Subpel||i==filters::Dmvr||i==filters::Transform||i==filters::Tr16||i==filters::Tr32) && !m.values&&!m.errors&&!m.issued)continue;
        require(m.values&&m.errors==0&&(!filters::audit||m.checked),string("Filtro sin actividad o con errores: ")+labels[i]);
        e.report["filters"][labels[i]]={{"batches",filters::dispatches[i]},{"jobs",min(m.limit,m.issued.load())},{"values",m.values.load()},
            {"eligible",opt.classic?uint64_t(m.eligible.load()):filters::totalCount(i)},{"cooldown",opt.classic?1u:m.cooldown.load()},{"samples",m.samples.load()},
            {"decision",!opt.dynamicMode?"fixed":m.samples<8?"sampling":m.preferGpu?"gpu":"cpu"},
            {"cpu_us",m.cpuNs/1000},{"gpu_us",m.gpuNs/1000},{"checked",m.checked.load()},{"errors",m.errors.load()},{"ms",m.ms},{"shader_ms",m.shaderMs},{"worker_ms",m.waitNs.load()/1e6}};
    }
    if(filters::pyramidLimit){
        require(filters::pyramidValues>0&&!filters::pyramidFailures,"Piramide Vulkan sin actividad o con diferencias");
        e.report["pyramid"]={{"frames",min(opt.pyramid,filters::pyramidJobs.load())},{"samples",filters::pyramidValues.load()},{"checked",filters::pyramidChecks.load()}};
    }
    e.report["references"]={{"bytes",filters::uploaded},{"rows_reused",filters::reused}};
    if(filters::resident)require(filters::uploaded>0,"No hay referencias completas en VRAM");
    auto counts=trace::counts();
    e.report["tz_gpu"]={{"enabled",raster::active},{"min",raster::threshold},{"limit",raster::limit},
        {"cross_trials",tz.probes},{"cross_improved",tz.better},{"cross_matched",tz.correct},{"ahead",tz.ahead},{"used_ahead",tz.usedAhead},{"dense",raster::dense},{"frame_uploads",tz.uploads},{"frame_grids",tz.residentGrids},{"inter",raster::inter},{"multi_ctu_batches",tz.distinctBatches},{"empty_groups_saved",tz.paddedSaved},{"ctu_planned",tz.planned},{"ctu_selected",tz.regional},{"concurrent_pictures",tz.parallelPictures},{"speculative_candidates",tz.guesses},{"multi_batches",tz.multi},{"grouped_regions",tz.regions},{"timeline",tz.timeline},{"subgroup32",tz.wave},{"simd_busy",tz.bypass},{"per_picture",raster::perPicture},{"pictures",tz.frames},{"grids",tz.grids},{"candidates",tz.candidates},{"peak_grids",tz.peak},{"input_bytes",tz.inputBytes},
        {"output_bytes",tz.outputBytes},{"cached_readback",tz.cached},{"worker_ms",tz.waitedMs},{"checked",tz.audited},
        {"hierarchy",opt.hierarchy},{"pruned",tz.pruned},{"slots",raster::slots},{"overlapping_batches",tz.parallel},{"reuse_bytes",tz.saved},{"row_hits",tz.hits},{"row_misses",tz.misses},{"device_local",tz.local},{"errors",tz.mismatch},{"histogram",tz.histogram}};
    e.report["tz_sad"]={{"single_calls",counts.single},{"four_calls",counts.four},{"candidates",counts.single+4*counts.four}};
    trace::active=false;
    cout<<e.report["mode"]<<" "<<d.n<<" frames, "<<wall/1000<<" s, "<<d.n*1000/wall<<" fps"<<endl;
    return e;
}

