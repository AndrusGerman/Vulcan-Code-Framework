#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "hooks.h"
#include "activity.hpp"
#include "tip-rows.hpp"
#include "field.hpp"
#include "cdef-map.hpp"
#include "joint.hpp"
#include "recon-window.hpp"
#include "gate.hpp"
#include "gdf.hpp"
#include "temporal.hpp"
#include "open-me.hpp"
#include <unordered_map>
#include <shared_mutex>
#include <mutex>
#include "../../compute/motion/search.hpp"
#include "../../core/scheduler/batch.hpp"
#include <windows.h>
#include <psapi.h>
#include "picture-storage.hpp"
#ifdef MemoryBarrier
#undef MemoryBarrier
#endif
#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <cstdio>
#include <exception>

using namespace vkcf;
using Counter=std::atomic<uint64_t>;
using Json=nlohmann::json;
uint64_t vkcf_me_clock(){
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
namespace {
struct Profile {
    Counter count{0},ns{0};
    void add(uint64_t t){ns+=vkcf_me_clock()-t;++count;}
    Json dump()const{return {{"calls",count.load()},{"ms",ns.load()/1e6}};}
};
struct Bucket {
    Counter samples{0},cpu{0},gpu{0},errors{0};
    std::atomic_flag probing=ATOMIC_FLAG_INIT;
};
struct alignas(64) Decisions {
    Counter calls{0},first{0},last{0},ns[5]{};
    Json dump()const{
        return {{"blocks",calls.load()},{"generated",first.load()},{"finalists",last.load()},
            {"setup_mv_ms",ns[0].load()/1e6},{"shortlist_ms",ns[1].load()/1e6},
            {"refine_ms",ns[2].load()/1e6},{"final_rd_ms",ns[3].load()/1e6},{"winner_ms",ns[4].load()/1e6}};
    }
};
struct alignas(64) CandidateProfile {
    Counter values[7]{};
    Json dump()const{
        return {{"tested",values[0].load()},{"pruned",values[1].load()},
                {"prediction_ms",values[2].load()/1e6},{"distortion_ms",values[3].load()/1e6},
                {"decision_ms",values[4].load()/1e6},{"pruned_ms",values[5].load()/1e6},
                {"pixels",values[6].load()}};
    }
};
struct Session {
    const bool mappedPictures=[](){
        char b[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_MAPPED",b,2)==1&&b[0]=='1';
    }();
    const bool frameStorage=mappedPictures&&[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_FRAME_STORAGE",v,2)==1&&v[0]=='1';
    }();
    struct FrameTable {Counter count{0},bytes{0};};
    const bool workerStorage=frameStorage&&[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_WORKER_STORAGE",v,2)==1&&v[0]=='1';
    }();
    static constexpr unsigned workerBase=5;
    FrameTable frameTables[9]{};
    Counter tableFallback{0};
    av2::PictureStorage pictures{frameStorage};
    // A mode-info allocation is bound to a child picture slot for the
    // whole session. Query physical residency after all SVT workers have
    // returned it and before closing the mapped files, without reading it.
    const unsigned miPolicy=frameStorage?[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_MI_LAYOUT",v,2)==1 &&
            (v[0]=='1'||v[0]=='2') ? unsigned(v[0]-'0') : 0u;
    }():0u;
    struct MiStore {void* base=nullptr;uint64_t bytes=0;unsigned stride=0,rows=0;};
    std::array<MiStore,64> miStores{};
    unsigned miCount=0,miMiss=0;
    Json measureMi() const{
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        const unsigned page=info.dwPageSize;
        Json slots=Json::array();
        uint64_t total=0,resident=0;
        unsigned errors=0;
        std::vector<PSAPI_WORKING_SET_EX_INFORMATION> batch(4096);
        for(unsigned i=0;i<miCount;++i){
            const auto& entry=miStores[i];
            const uint64_t pages=(entry.bytes+page-1)/page;
            uint64_t valid=0;
            for(uint64_t offset=0;offset<pages;offset+=batch.size()){
                const auto count=std::min<uint64_t>(batch.size(),pages-offset);
                for(size_t k=0;k<count;++k){
                    batch[k].VirtualAddress=static_cast<unsigned char*>(entry.base)+(offset+k)*page;
                    batch[k].VirtualAttributes.Flags=0;
                }
                if(!K32QueryWorkingSetEx(GetCurrentProcess(),batch.data(),DWORD(count*sizeof(batch[0])))){
                    ++errors;
                    continue;
                }
                for(size_t k=0;k<count;++k)valid+=batch[k].VirtualAttributes.Valid;
            }
            total+=pages;
            resident+=valid;
            slots.push_back({{"stride",entry.stride},{"rows",entry.rows},{"bytes",entry.bytes},
                {"pages",pages},{"resident",valid}});
        }
        return {{"mode",miPolicy},{"page_size",page},{"pages",total},{"resident",resident},
                {"misses",miMiss},{"query_errors",errors},{"slots",slots}};
    }

    const unsigned compactPools=[](){
        char b[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_POOLS",b,2)==1&&b[0]>='1'&&b[0]<='3'?unsigned(b[0]-'0'):0u;
    }();
    const unsigned coherence=[](){
        char b[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_COHERENCE",b,2)==1&&b[0]>='1'&&b[0]<='3'?unsigned(b[0]-'0'):0u;
    }();
    unsigned coherenceMode()const{return (mode==69||mode==71)?coherence:0u;}
    uint64_t coherenceFrames=0,smallCells=0,mediumCells=0;
    const unsigned reviewMode=[](){
        char b[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_REVIEW",b,2)==1&&b[0]>='1'&&b[0]<='6'?unsigned(b[0]-'0'):0u;
    }();
    std::atomic<uint64_t> reviews[5][8]{};
    const unsigned restoreMode=[](){
        char b[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_RESTORE",b,2)==1&&b[0]>='1'&&b[0]<='4'?unsigned(b[0]-'0'):0u;
    }();
    std::atomic<uint64_t> restorePictures{0},restoreHighest{0};
    unsigned poolRefs[4]{};
    struct Pool { unsigned count=0; uint64_t commit=0,resident=0; };
    Pool pool[11]{};
    CandidateProfile fast[2][2][38];
    const bool detailed=[](){char buf[2]{};return GetEnvironmentVariableA("VKCF_AV2_DETAIL",buf,2)==1&&buf[0]=='1';}();
    Decisions decisions[2][2][5];
    struct Phases {Counter calls{0},pixels{0},ns[7]{};} pd1Phases[4][5]{};
    struct SearchStats {Counter calls{0},changed{0},pixels{0},ns{0},staticNs{0};} pd1Search[6][5]{};
    int mode,route;
    std::string report;
    static constexpr const char* filterNames[]={"dlf_prepare","dlf_search","dlf_apply","cdef_prepare",
        "cdef_search","cdef_finish","cdef_apply","ccso","lr_prepare","gdf_prepare","lr_search","lr_apply",
        "gdf_search","gdf_apply"};
    static constexpr const char* configNames[]={"init","source_tools","motion_field","tip_disabled",
        "tip_bidir","tip_single_side","tip_first_skip","tip_first_normal","tables","post"};
    Profile config[std::size(configNames)];
    Profile stage[13+std::size(filterNames)],pipeline[av2::Activity::extraCount],simd,wait,device;
    std::unique_ptr<av2::Activity> activity;
    // Aggregate every coded picture, retain an explicitly bounded sample for
    // POC-level comparisons. No per-frame allocations on the packing worker.
    struct FrameSize {
        uint64_t poc;
        unsigned bytes,layer,qindex,type,reference,shown,tip;
    };
    struct RateTrace {
        struct Layer {
            uint64_t count=0,bytes=0,qsum=0,refs=0,refBytes=0,tip=0;
        } layers[8]{};
        std::mutex lock;
        uint64_t count=0,invalid=0;
        FrameSize rows[4096]{};
        struct BudgetEntry {uint64_t poc;unsigned layer,ref,word,room,delta,headroom,demand,boost;};
        BudgetEntry budgets[4096]{};
        size_t allocations=0;
        void allocation(BudgetEntry b){
            std::lock_guard guard(lock);
            if(allocations<std::size(budgets))budgets[allocations++]=b;
        }
        void record(FrameSize f){
            std::lock_guard guard(lock);
            if(f.layer>=std::size(layers)){++invalid;return;}
            if(count<std::size(rows))rows[count]=f;
            ++count;
            auto& l=layers[f.layer];
            ++l.count;l.bytes+=f.bytes;l.qsum+=f.qindex;
            l.refs+=bool(f.reference);l.refBytes+=f.reference?f.bytes:0;l.tip+=bool(f.tip);
        }
        Json report()const{
            Json trace={{"count",count},{"invalid",invalid},{"truncated",count>std::size(rows)}};
            trace["layers"]=Json::array();trace["pictures"]=Json::array();
            for(unsigned i=0;i<std::size(layers);++i){
                const auto& l=layers[i];
                if(l.count)trace["layers"].push_back({{"layer",i},{"count",l.count},{"bytes",l.bytes},
                    {"qsum",l.qsum},{"references",l.refs},{"reference_bytes",l.refBytes},{"tip",l.tip}});
            }
            for(size_t i=0;i<count&&i<std::size(rows);++i){
                const auto& f=rows[i];
                trace["pictures"].push_back({{"poc",f.poc},{"bytes",f.bytes},{"layer",f.layer},{"qindex",f.qindex},
                    {"type",f.type},{"reference",f.reference},{"shown",f.shown},{"tip",f.tip}});
            }
            for(size_t i=0;i<allocations;++i){
                const auto& b=budgets[i];
                trace["allocation"].push_back({{"poc",b.poc},{"layer",b.layer},{"reference",b.ref},
                    {"word",b.word},{"room",b.room},{"delta",b.delta},{"headroom",b.headroom},
                    {"demand",b.demand},{"boost",b.boost}});
            }
            return trace;
        }
    };
    std::unique_ptr<RateTrace> rate;
    av2::FieldMutex fieldLock;
    void traceField(){
        if(activity){
            field->engine.waitOwner=activity.get();
            field->engine.observeWait=&av2::Activity::fence;
        }
    }
    std::unique_ptr<av2::Field> field;
    std::unique_ptr<av2::OpenMe> open;
    uint64_t openSetupNs=0,openBuilds=0;
    // The first picture can be intra or inter. Both share the pipeline
    // until the field is replaced. The caller holds fieldLock.
    void prepareOpen(){
        if(open)return;
        const auto start=vkcf_me_clock();
        open=std::make_unique<av2::OpenMe>(field->engine);
        const auto elapsed=vkcf_me_clock()-start;
        setup+=elapsed;
        openSetupNs+=elapsed;
        ++openBuilds;
    }
    std::shared_mutex tableLock;
    std::unordered_map<const void*,std::unique_ptr<av2::MotionTable>> tables;
    Profile openExec;
    Counter meBlocks{0},meRefs{0},accepted{0},rejected{0},meSegments{0};
    Counter angularBlocks{0},angularRejected{0};
    Counter pairBlocks{0},pairRejected{0},singleRejected{0};
    Counter warpTiles{0},warpChecks{0},warpErrors{0},warpProposed{0},warpSkipped{0},warpPixels{0};
    Counter refTiles{0},refChecked{0},refErrors{0},refSuggested{0},refSkipped{0},refPixels{0};
    Counter refRoute[3]{};
    Counter farRejected{0};
    Counter rankGroups{0},weakRejected{0},stationaryRejected{0},rankPixels{0};
    Counter refinementsSaved{0},restoredTrees{0},guidedBlocks{0},refDrops{0},intraDrops{0};
    Counter cells{0},pairs{0},leaves{0},leafPixels{0},trees{0},fastModes{0};
    Counter adaptive{0},highMotion{0},largeRegions{0},coherent{0},stationary{0};
    Counter eligible{0},runs{0},gpuCandidates{0},used{0},checks{0},errors{0},failures{0};
    char firstFailure[320]{};
    void failed(const char* function,unsigned line) noexcept {
        if(failures.fetch_add(1))return;
        auto note=[&](const char* msg){
            std::snprintf(firstFailure,sizeof(firstFailure),"%s (line %u) %s",function,line,msg);
        };
        if(auto ex=std::current_exception()){
            try{std::rethrow_exception(ex);}
            catch(const std::exception& e){note(e.what());}
            catch(...){note("unidentified exception");}
        }else note("invalid result or duplicate registration");
    }
    Bucket buckets[5];
    Counter diffCost{0},diffVector{0};
    std::array<Counter,65> widths{};
    uint64_t setup=0;
    std::unique_ptr<compute::Search> gpu;
    std::unique_ptr<av2::Gdf> gdf;
    Counter gdfFrames{0},gdfUnits{0},gdfPixels{0},gdfChecks{0},gdfErrors{0},gdfNs{0};
    Profile gdfExec,tfExec,cdefExec,gdfApply,gdfPublish;
    const unsigned gdfReuse=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_GDF_REUSE",v,2)!=1)return 0u;
        return v[0]=='1'?1u:v[0]=='2'?2u:0u;
    }();
    const unsigned gdfPlanes=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_GDF_PLANES",v,2)!=1)return 0u;
        return v[0]=='1'?1u:v[0]=='2'?2u:0u;
    }();
    Counter gdfShared{0},gdfPlanar{0},gdfFrameUnits{0},gdfPlaneBytes{0};
    bool auditGdf()const{return mode==10||(gdfPlanes==2&&gdf&&gdf->pc.pitch);}
    bool cacheGdf()const{return gdfReuse&&(mode==69||mode==71);}
    Counter appliedUnits{0},appliedPixels{0},gdfCompared{0},gdfMismatch{0};
    Profile centerExec,centerPack;
    Counter halfFour{0},halfEight{0},halfDiag{0},halfPixels{0},halfErrors{0};
    std::unique_ptr<av2::ReconWindow> recon;
    const bool dense=[](){char buf[2]{};return GetEnvironmentVariableA("VKCF_AV2_DENSE",buf,2)==1&&buf[0]=='1';}();
    const unsigned rdMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_RD",v,2)==1&&(v[0]=='1'||v[0]=='2')?unsigned(v[0]-'0'):0u;
    }();
    Counter rdGpu{0},rdEmpty{0},rdIntra{0},rdPixels{0},rdChecks{0},rdErrors{0};
    const unsigned momentsMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_MOMENTS",v,2)==1&&(v[0]=='1'||v[0]=='2')?unsigned(v[0]-'0'):0u;
    }();
    Counter momentMaps{0},momentTiles{0};
    const unsigned tip8Mode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_TIP8",v,2)==1&&(v[0]=='1'||v[0]=='2')?unsigned(v[0]-'0'):0u;
    }();
    Counter tip8Maps{0},tip8Tiles{0},tip8Queries{0},tip8Eligible{0},tip8Early{0},tip8Moving{0},
            tip8Fractional{0},tip8Edges{0},tip8Changed{0},tip8Errors{0};
    const unsigned rmvMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_RMV",v,2)==1&&v[0]>='1'&&v[0]<='4'?unsigned(v[0]-'0'):0u;
    }();
    Counter rmvEarly{0},rmvProbes{0},rmvCentres{0},rmvForced{0};
    Counter rmvMaps{0},rmvTiles{0},rmvQueries{0},rmvAligned{0},rmvPairs{0},rmvMatches{0},rmvReversed{0},rmvErrors{0};
    Counter screened{0},screenPixels{0},screenRejected{0},avoided{0},screenChecks{0},screenErrors{0};
    Counter centerRefs{0},centerTiles{0},centerUsed{0},centerErrors{0},centerPixels{0};
    std::unique_ptr<av2::CdefMap> cdefMap;
    vk::UniquePipeline centerPipe,jointPipe,tipPipe,tipPackPipe,tip8Pipe,rmvPipe,lrPipe,tplPipe,tplWidePipe;
    const unsigned lrMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_LR",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    Profile lrExec;
    Counter lrTiles{0},lrChecked{0},lrWrong{0},lrProposed{0},lrSkipped{0},lrFull{0},lrSelected{0},lrDisagree{0};
    Counter lrSse{0},lrGain{0},lrLocalGain{0};
    const bool diagnostic=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_DIAGNOSTIC",v,2)==1&&v[0]=='1';
    }();
    const unsigned directCdef=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_CDEF_DIRECT",v,2)==1 && (v[0]=='1'||v[0]=='2')?unsigned(v[0]-'0'):0u;
    }();
    Counter dlfCreated{0},dlfReused{0},dlfInitialBytes{0},dlfRepeatBytes{0};
    Counter viewFrames{0},viewFallback{0},viewApply{0},viewBytes{0};
    const unsigned isolateCdef=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_CDEF_ISOLATE",v,2)==1&&v[0]>='1'&&v[0]<='3'?
            unsigned(v[0]-'0'):0u;
    }();
    unsigned cdefIsolation()const{return mode==69||mode==71?isolateCdef:0u;}
    Counter nativeMapQueries{0},nativeJointQueries{0};
    const int jointMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_JOINT",v,2)!=1)return 0;
        return v[0]=='1'?1:v[0]=='2'?2:0;
    }();
    Counter jointChecks{0},jointErrors{0},jointPairs{0},jointBlocks{0};
    Counter jointRounds{0},jointEvaluations{0};
    Counter tplWide{0},tplWideSad{0};
    Counter tplSad{0},tplSadWrong{0},tplWinners{0};
    Profile tplExec;
    struct TplSlot { VkcfTplPlane v{};uint64_t stamp=0; };
    std::array<TplSlot,17> tplCache{};
    uint64_t tplEpoch=0,tplHits=0,tplCopies=0;
    Counter tplUsed{0},tplNative{0},tplChecked{0},tplWrong{0},tplSubmits{0},tplRefs{0},tplUploaded{0};
    const unsigned tplMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_TPL",v,2)!=1||v[0]<'1'||v[0]>'8')return 0u;
        return unsigned(v[0]-'0');
    }();
    Profile jointExec,jointWide,tipExec;
    const bool trimPlanes=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_PLANES",v,2)==1&&v[0]=='1';
    }();
    Counter planePairs[2]{},planeAllocated[2]{},planeCopied[2]{},tipBypassed{0};
    const int tipMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_TIP",v,2)!=1)return 0;
        return v[0]>='1'&&v[0]<='4'?v[0]-'0':0;
    }();
    const unsigned tipPack=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_TIP_PACK",v,2)!=1)return 1u;
        return v[0]=='2'?2u:v[0]=='0'?0u:1u;
    }();
    Counter tipPackFrames{0},tipPackCells{0},tipPackGroups{0},tipPackVerified{0},tipPackErrors{0};
    Counter tipBlocks{0},tipGain{0},tipSingle{0},tipDelta{0},tipSkipped{0},tipProposed{0};
    std::unique_ptr<av2::TipRows> rowPool;
    bool rowAudit=false;
    Profile rowTime;
    Counter rowCount{0},rowSamples{0},rowFailures{0};
    const unsigned budgetMode=[](){
        char v[3]{};
        DWORD n=GetEnvironmentVariableA("VKCF_AV2_BUDGET",v,3);
        if(n==2&&v[0]=='2'&&(v[1]=='1'||v[1]=='3'||v[1]=='5'||v[1]=='7'||v[1]=='9'))return 20u+unsigned(v[1]-'0');
        if(n==2&&v[0]=='1'&&(v[1]=='1'||v[1]=='3'||v[1]=='4'||v[1]=='5'||v[1]=='7'||v[1]=='9'))
            return 10u+unsigned(v[1]-'0');
        if(n!=1||v[0]<'1'||v[0]>'9')return 0u;
        return unsigned(v[0]-'0');
    }();
    Counter demandCells{0},demandChecked{0},demandFrames{0},demandBoost{0};
    Counter budgetMaps{0},budgetChecks{0},budgetErrors{0},budgetEligible{0},budgetChanged{0},budgetDelta{0};
    const unsigned reconMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_RECON",v,2)!=1||v[0]<'1'||v[0]>'8')return 0u;
        return unsigned(v[0]-'0');
    }();
    Counter reconFrames{0},reconVotes{0},reconClean{0},reconUsed[5]{},satdBlocks{0},satdVotes{0};
    Counter tipChecks{0},tipErrors{0},tipBidir{0};
    const unsigned localMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_LOCAL",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    Counter localCells{0},localChecked{0},localErrors{0},localStable{0},localInter{0},localClear{0};
    const unsigned fitMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_FIT",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    unsigned fit()const{return mode==69||mode==71?fitMode:0u;}
    Counter fitTotal{0},fitSelected{0},fitWrong{0},fitChecked{0},fitExtra[3]{};
    const unsigned splitMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_SPLIT",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    unsigned split()const{return (mode==69||mode==71)&&(localMode&1u)?splitMode:0u;}
    Counter splitProbes{0},splitAccepted{0},splitResidual{0},splitArea{0},splitValidated{0};
    const unsigned planMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_PLAN",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    unsigned plan()const{return (mode==69||mode==71)&&(localMode&1u)?planMode:0u;}
    Counter planRanks[3]{},planPixels{0},planValidated{0};
    const unsigned mosaicMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_MOSAIC",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    bool mosaic()const{return (mode==69||mode==71)&&(localMode&1u)&&mosaicMode;}
    Counter mosaicTiles{0},mosaicWrong{0},mosaicTried{0},mosaicAccepted{0},mosaicLow{0},mosaicWeak{0};
    Counter localDropped[4]{};
    const unsigned dipMode=[](){
        char v[2]={};
        return GetEnvironmentVariableA("VKCF_AV2_DIP",v,2)==1&&v[0]>='1'&&v[0]<='8'?unsigned(v[0]-'0'):0u;
    }();
    unsigned dip()const{return mode==71||mode==69?dipMode:0u;}
    uint64_t dipFrames=0,dipBlocks=0,dipVerified=0,dipErrors=0;
    struct DipReport {
        Counter blocks{0},trials{0},removed{0},rejected{0},wins{0},misses{0},ns{0};
    } dipReport[8]{},angleReport[8]{},keyReport{};
    const unsigned angleMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_ANGLE",v,2)==1&&v[0]>='1'&&v[0]<='4'?unsigned(v[0]-'0'):0u;
    }();
    unsigned angle()const{return contest()?angleMode:0u;}
    uint64_t angleChecked=0,angleErrors=0;
    const unsigned keyMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_KEY_ANGLE",v,2)==1&&v[0]>='1'&&v[0]<='4'?unsigned(v[0]-'0'):0u;
    }();
    unsigned keyAngle()const{return angle()==1?keyMode:0u;}
    const unsigned seedMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_SEED",v,2)==1&&v[0]>='1'&&v[0]<='6'?unsigned(v[0]-'0'):0u;
    }();
    unsigned seedPolicy()const{
        return rank()==17&&!tx()&&contest()==5&&!early()&&!stopPolicy()&&!mosaic()&&!reviewMode?seedMode:0u;
    }
    const unsigned rootMode=[](){
        char v[3]{};
        DWORD n=GetEnvironmentVariableA("VKCF_AV2_ROOT",v,3);
        if(n==1&&v[0]>='1'&&v[0]<='9')return unsigned(v[0]-'0');
        if(n!=2||v[1]<'0'||v[1]>'9')return 0u;
        if(v[0]=='3'&&v[1]<='6')return 30u+unsigned(v[1]-'0');
        return v[0]=='1'?10u+unsigned(v[1]-'0'):v[0]=='2'?20u+unsigned(v[1]-'0'):0u;
    }();
    unsigned rootPolicy()const{
        return rootMode&&margin()==7&&rank()==17&&!rayMode&&!originMode&&!scoutMode&&!reviewMode?rootMode:0;
    }
    struct SeedLayer {
        Counter counts[80][11]{},expand{0},shrink{0};
        Counter tried{0},accepted{0},used{0},small{0},medium{0},large{0},cells{0},matches{0},ns{0};
    } seedLayers[8]{};
    uint64_t seedRoots=0,seedChecked=0,seedErrors=0;
    const unsigned stopMode=[](){
        char v[3]{};
        const auto n=GetEnvironmentVariableA("VKCF_AV2_STOP",v,3);
        if(n==2&&v[0]=='1'&&v[1]>='0'&&v[1]<='4')return 10u+unsigned(v[1]-'0');
        return n==1&&v[0]>='1'&&v[0]<='9'?unsigned(v[0]-'0'):0u;
    }();
    unsigned stopPolicy()const{return rank()==17&&!tx()&&contest()==5&&!early()?stopMode:0u;}
    const unsigned finishMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_FINAL",v,2)==1&&v[0]>='1'&&v[0]<='8'?unsigned(v[0]-'0'):0u;
    }();
    unsigned finishPolicy()const{return stopPolicy()==9&&keyAngle()==3&&!reviewMode?finishMode:0u;}
    unsigned finishKernel()const{return finishPolicy()>4?finishPolicy()-4:finishPolicy();}
    struct FinalLayer {Counter eligible{0},votes{0},removed{0},changed{0},ns{0};} finalLayers[8]{};
    uint64_t finalChecked=0,finalErrors=0;
    // -1 keeps the historical defaults. Only an active, non-audit stop
    // policy may override the variance cache independently of pruning.
    const int cacheOverride=[](){
        char v[2]{};
        const auto n=GetEnvironmentVariableA("VKCF_AV2_WARP_CACHE",v,2);
        return n==1&&v[0]>='0'&&v[0]<='4'?int(v[0]-'0'):-1;
    }();
    bool cacheSelected()const{
        const auto stop=stopPolicy();
        return cacheOverride>=0&&(stop==9||stop==11||stop==13)&&!finishPolicy()&&!reviewMode;
    }
    unsigned cachePolicy()const{
        if(cacheSelected())return unsigned(cacheOverride);
        return stopPolicy()>=11?((stopPolicy()&1u)?1u:2u):0u;
    }
    Counter warpQueries{0},warpHits{0},warpRejected{0},warpAvoided{0},reuseErrors{0};
    Counter extraQueries{0},extraHits{0},extraRejected{0},extraAvoided{0};
    struct StopClass {
        Counter blocks{0},trials{0},excluded{0},rejected{0},better{0},missed{0},ns{0};
    } stopClasses[3]{};
    uint64_t stopChecked=0,stopErrors=0;
    const unsigned earlyMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_EARLY_REF",v,2)==1&&v[0]>='1'&&v[0]<='4'?unsigned(v[0]-'0'):0u;
    }();
    unsigned early()const{return rank()==17&&!tx()&&contest()?earlyMode:0u;}
    struct EarlyLayer {
        Counter blocks{0},proposed{0},protectedRefs{0},filtered{0},groups{0},winners{0},hits{0};
    } earlyLayers[8]{};
    uint64_t earlyChecked=0,earlyErrors=0;
    uint64_t keyFrames=0,keyTiles=0,keyBytes=0,keyNs=0,keyChecked=0,keyErrors=0;
    const unsigned contestMode=[](){
        char v[3]={};
        auto n=GetEnvironmentVariableA("VKCF_AV2_CONTEST",v,3);
        if(n==2&&v[0]=='1'&&v[1]=='0')return 10u;
        return n==1&&v[0]>='1'&&v[0]<='9'?unsigned(v[0]-'0'):0u;
    }();
    unsigned contest()const{return mode==71||mode==69?contestMode:0u;}
    struct Contest {Counter blocks{0},generated{0},intra{0},ns{0};} contestBins[3]{},gateBins[3]{};
    const unsigned intraGateMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_INTRA_GATE",v,2)==1&&v[0]>='1'&&v[0]<='6'?
            unsigned(v[0]-'0'):0u;
    }();
    unsigned intraGate()const{
        return intraGateMode && mode==71 && cacheSelected() && cacheOverride==0 && stopPolicy()==13 &&
            keyAngle()==3 && momentsMode==1 && tipMode==3 && reconMode==1 ? intraGateMode:0u;
    }
    Counter gateMaps{0},gateTiles{0},gateChecks{0},gateErrors{0},gateLevels[4]{};
    const unsigned fanMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_FAN",v,2)==1&&v[0]>='1'&&v[0]<='6'?
            unsigned(v[0]-'0'):0u;
    }();
    unsigned fan()const{
        if(margin()>=7)return margin()-2;
        return fanMode && mode==71 && cacheSelected() && cacheOverride==0 && stopPolicy()==13 &&
            keyAngle()==3 && !intraGateMode && !dip() && !tx() ? fanMode:0u;
    }
    const unsigned quotaMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_QUOTA",v,2)==1&&v[0]>='1'&&v[0]<='6'?
            unsigned(v[0]-'0'):0u;
    }();
    unsigned quota()const{
        return quotaMode && !fanMode && mode==71 && cacheSelected() && cacheOverride==0 &&
            stopPolicy()==13 && keyAngle()==3 && !intraGateMode && !dip() && !tx()?quotaMode:0u;
    }
    uint64_t quotaFrames=0,quotaTiles=0,quotaChecked=0,quotaErrors=0;
    uint64_t responseFrames=0,responseTiles=0;
    const unsigned marginMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_MARGIN",v,2)==1&&v[0]>='1'&&v[0]<='8'?
            unsigned(v[0]-'0'):0u;
    }();
    unsigned margin()const{
        return marginMode && mode==71 && cacheSelected() && cacheOverride==0 && stopPolicy()==13 &&
            keyAngle()==3 && !phaseMode && !fanMode && !quotaMode && !intraGateMode && !dip() && !tx()?marginMode:0u;
    }
    uint64_t marginFrames=0,marginQuads=0,marginChecks=0,marginErrors=0;
    Contest marginBins[8][7]{};
    const unsigned scoutMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_SCOUT",v,2)==1&&v[0]>='1'&&v[0]<='6'?unsigned(v[0]-'0'):0u;
    }();
    unsigned scout()const{return scoutMode && margin()==7 && rank()==17?scoutMode:0u;}
    struct Scout { Counter calls{},selected{},integer{},fractional{},changed{},winners{},altered{},ns{}; };
    Scout scouts[8][7]{};
    uint64_t scoutFrames=0,scoutTiles=0;
    const unsigned originMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_ORIGIN",v,2)==1&&(v[0]=='1'||v[0]=='2')?unsigned(v[0]-'0'):0u;
    }();
    unsigned origin()const{return originMode && momentsMode==1 && margin()==7 && !scoutMode?originMode:0u;}
    const unsigned rayMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_RAY",v,2)==1&&v[0]>='1'&&v[0]<='6'?unsigned(v[0]-'0'):0u;
    }();
    unsigned rays()const{return rayMode&&margin()==7&&momentsMode==1&&rank()==17&&!originMode&&!scoutMode?rayMode:0u;}
    uint64_t rayFrames=0,rayGroups=0,rayChecked=0,rayErrors=0;
    DipReport rayStats{};
    Counter originHits{0},originPixels{0},originErrors{0},originLarge{0};
    const unsigned phaseMode=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_PHASE",v,2)==1&&v[0]>='1'&&v[0]<='8'?
            unsigned(v[0]-'0'):0u;
    }();
    unsigned phasePolicy()const{
        return phaseMode && mode==71 && cacheSelected() && cacheOverride==0 && stopPolicy()==13 &&
            keyAngle()==3 && !fanMode && !quotaMode && !intraGateMode && !dip() && !tx()?phaseMode:0u;
    }
    struct HalfStats {Counter calls{0},area{0},votes{0},covered{0},moved{0},better{0},same{0};} halfStats[2]{};
    struct SplitStats {
        Counter considered{0},votes{0},pixels{0},better{0},winners{0},ns{0},after[3]{};
    } splitStats[3]{};
    DipReport fanStats{};
    uint64_t fanFrames=0,fanGroups=0,fanChecked=0,fanErrors=0;
    struct MotionGrade {Counter blocks{0},pme{0},subpel{0},highest{0};} motionGrades[3]{};
    uint64_t contestFrames=0,contestTiles=0,contestChecked=0,contestErrors=0;
    const unsigned txMode=[](){
        char v[2]={};
        return GetEnvironmentVariableA("VKCF_AV2_TX",v,2)==1&&v[0]>='1'&&v[0]<='8'?unsigned(v[0]-'0'):0u;
    }();
    unsigned tx()const{return mode==71||mode==69?txMode:0u;}
    struct TxReport {
        Counter calls{0},pixels{0},ns{0},empty{0},txt{0},txs{0};
    } txReports[4]{};
    uint64_t txFrames=0,txChecked=0,txBad=0,txVotes=0,txStrict=0;
    const unsigned rankMode=[](){
        char v[3]{};
        auto n=GetEnvironmentVariableA("VKCF_AV2_RANK",v,3);
        if(n==2&&v[0]=='1'&&v[1]>='0'&&v[1]<='8')return 10u+unsigned(v[1]-'0');
        return n==1&&v[0]>='1'&&v[0]<='9'?unsigned(v[0]-'0'):0u;
    }();
    unsigned rank()const{return (mode==69||mode==71)&&!gateMode?rankMode:0u;}
    struct RankLayer {Counter blocks{0},unknown{0},trials[4]{},rejected[4]{},winners[4]{};};
    RankLayer ranks[8]{};
    uint64_t rankFrames=0,rankTiles=0,rankVerified=0,rankErrors=0;
    const unsigned gateMode=[](){
        char v[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_GATE",v,2)!=1||v[0]<'1'||v[0]>'4')return 0u;
        return unsigned(v[0]-'0');
    }();
    Counter gateBlocks{0},gateWarp{0},gatePair{0},gateRejected{0},gateBetter{0},gatePixels{0};
    Counter chromaTrials{0},chromaUsed{0},chromaErrors{0};
    Counter lumaTrials{0},lumaUsed{0},lumaErrors{0};
    const bool cdefCompact=[](){
        char flag[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_CDEF_COMPACT",flag,2)==1&&flag[0]=='1';
    }();
    const unsigned cdefTransfer=[](){
        char flag[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_CDEF_STAGE",flag,2)==1&&flag[0]>='1'&&flag[0]<='2'?
            unsigned(flag[0]-'0'):0u;
    }();
    const bool cdefStage=cdefTransfer!=0;
    const unsigned cdefFused=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_CDEF_FUSED",v,2)==1&&v[0]>='1'&&v[0]<='8'?
            unsigned(v[0]-'0'):0u;
    }();
    const unsigned cdefBand=[](){
        char text[5]={};
        auto n=GetEnvironmentVariableA("VKCF_AV2_CDEF_ROWS",text,sizeof(text));
        if(!n||n>=sizeof(text))return 0u;
        unsigned rows=0;
        for(unsigned i=0;i<n;i++){
            if(text[i]<'0'||text[i]>'9')return 0u;
            rows=rows*10+unsigned(text[i]-'0');
        }
        return rows<=1024?rows:0u;
    }();
    Counter cdefBlocks{0},cdefUsed{0},cdefErrors{0};
    std::unique_ptr<av2::Temporal> temporal;
    const unsigned tfProfile=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_TF_PROFILE",v,2)==1&&v[0]>='1'&&v[0]<='4'?unsigned(v[0]-'0'):0u;
    }();
    const bool tfVerify=[](){
        char v[2]{};
        return GetEnvironmentVariableA("VKCF_AV2_TF_VERIFY",v,2)==1&&v[0]=='1';
    }();
    Counter tfRefs{0},tfPixels{0},tfChroma{0};
    scheduler::Batch<compute::Region,compute::Search::capacity> batch;
    static int fieldRoute(int m){
        switch(m){
        case 44:case 45:case 47:case 48:case 50:case 51:return 0;
        case 46:case 49:case 52:case 53:case 54:case 55:case 56:case 57:case 58:case 59:case 60:case 61:case 62:case 63:case 64:case 65:case 66:case 67:case 68:case 69:case 70:case 71:case 29:return 26;
        case 28:return 22;
        case 30:case 33:case 36:case 41:return 27;
        default:return m>=31&&m<=43?26:m;
        }
    }
    Session(int m,const char* path):mode(m),route(fieldRoute(m)),report(path?path:""){
        char workers[2]{};
        if((m==69||m==71)&&tipMode!=4&&GetEnvironmentVariableA("VKCF_AV2_ROWS",workers,2)==1&&
           workers[0]>='2'&&workers[0]<='8'){
            rowPool=std::make_unique<av2::TipRows>(workers[0]-'0');
            rowAudit=GetEnvironmentVariableA("VKCF_AV2_ROWS_AUDIT",workers,2)==1&&workers[0]=='1';
        }
        char measure[2]{};
        if(GetEnvironmentVariableA("VKCF_AV2_ACTIVITY",measure,2)==1&&measure[0]=='1'){
            activity=std::make_unique<av2::Activity>();
            rate=std::make_unique<RateTrace>();
            fieldLock.trace=activity.get();
        }
        if(m>=60&&m<=64)recon=std::make_unique<av2::ReconWindow>();
    }
    bool combinedCdef()const{return mode>=44&&route==26;}
    bool auditCdef()const{return mode==45||mode==48||mode==51;}
    bool filter()const{return mode==14||mode==15||(mode>=28&&mode<=30)||mode==53||mode==55||mode==57||mode==64||mode==66||mode==71;}
    bool auditFilter()const{return mode==15||mode==30;}
    // GDF and temporal filtering reuse sequential scratch. PA references
    // survive both kernels and must start beyond the larger allocation.
    unsigned scratchBytes(unsigned w,unsigned h)const{
        const unsigned need=av2::Gdf::inBytes+(cacheGdf()?av2::Gdf::errorBytes:0u);
        return filter()?std::max(need,av2::Temporal::inputBytes(w,h)):need;
    }
    bool submit(compute::Region& job){
        auto start=vkcf_me_clock();
        batch.run(job,[this](compute::Region** list,size_t n) noexcept {
            if(failures)return;
            try {
                if(!gpu){
                    auto t=vkcf_me_clock();
                    gpu=std::make_unique<compute::Search>();
                    setup=vkcf_me_clock()-t;
                }
                auto t=vkcf_me_clock();
                gpu->run(list,n);
                device.add(t);
            } catch(...){failed(__func__,__LINE__);}
        });
        wait.add(start);
        if(failures||job.cost==UINT32_MAX)return false;
        ++runs;gpuCandidates+=job.nx*job.ny;
        return true;
    }
    bool save(){
        const int64_t outstanding=pictures.live();
        Json layout;
        if(miPolicy&&!report.empty())layout=measureMi();
        pictures.close();
        if(outstanding||pictures.failures)++errors;
        if(report.empty())return true;
        Json j={{"schema",2},{"mode",mode},{"gpu",gpu?gpu->name:""},{"setup_ms",setup/1e6},
            {"hme",stage[0].dump()},{"integer_search",stage[1].dump()},{"simd",simd.dump()},
            {"eligible",eligible.load()},{"gpu_regions",runs.load()},{"gpu_candidates",gpuCandidates.load()},
            {"gpu_consumed",used.load()},{"audited",checks.load()},{"mismatches",errors.load()},
            {"failures",failures.load()},{"submit",device.dump()},{"worker_wait",wait.dump()}};
        if(coherenceMode())j["coherence"]={{"mode",coherenceMode()},{"frames",coherenceFrames},
            {"cells32",smallCells},{"cells64",mediumCells}};
        if(reviewMode&&(mode==69||mode==71)){
            auto& stats=j["review"];
            stats["mode"]=reviewMode;
            for(unsigned op=0;op<5;op++){
                uint64_t count=0;
                for(auto& slot:reviews[op]){
                    const auto n=slot.load();
                    stats["layers"][op].push_back(n);
                    count+=n;
                }
                stats["calls"].push_back(count);
            }
        }
        if(restoreMode&&(mode==69||mode==71))j["restore_filters"]={{"mode",restoreMode},
            {"pictures",restorePictures.load()},{"highest",restoreHighest.load()}};
        if(mappedPictures){
            IO_COUNTERS io{};GetProcessIoCounters(GetCurrentProcess(),&io);
            PROCESS_MEMORY_COUNTERS_EX m{};
            GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m));
            j["storage"]={{"mapped",true},{"chunks",pictures.count},{"reserved",pictures.reserved},
                {"assigned",pictures.assigned},{"allocations",pictures.allocations},{"outstanding",outstanding},
                {"failures",pictures.failures},{"peak_working_set",m.PeakWorkingSetSize},
                {"peak_commit",m.PeakPagefileUsage},{"alignment",pictures.alignment},
                {"process_read",io.ReadTransferCount},{"process_write",io.WriteTransferCount}};
            if(miPolicy)j["mi_layout"]=std::move(layout);
            if(frameStorage){
                auto& f=j["frame_storage"];
                f["heap_fallback"]=tableFallback.load();
                static constexpr const char* labels[]={"omitted_cdef","motion","decision","vkcf_map","final_blocks",
                    "rate_costs","mode_cache","macroblock","candidates"};
                static_assert(std::size(labels)==std::size(frameTables));
                for(unsigned i=0;i<std::size(labels);++i){
                    if(i>=workerBase&&!workerStorage)break;
                    auto& group=i<workerBase?f:j["worker_storage"];
                    group[labels[i]]={{"calls",frameTables[i].count.load()},{"bytes",frameTables[i].bytes.load()}};
                }
            }
        }
        if(pool[1].count){
            j["pools"]["policy"]=compactPools;
            j["pools"]["recon"]={{"deferred",poolRefs[0]},{"allocated",poolRefs[1]},
                {"reused",poolRefs[2]},{"failed",poolRefs[3]}};
            static constexpr const char* names[]={"removed","parents","motion","encdec","children",
                "references","analysis","inputs","outputs","workers","ready"};
            static_assert(std::size(names)==std::size(pool));
            for(unsigned i=0;i<std::size(pool);i++)
                j["pools"][names[i]]={{"count",pool[i].count},{"commit",pool[i].commit},{"resident",pool[i].resident}};
        }
        if(failures)j["first_failure"]=firstFailure;
        if(activity){
            if(field&&field->engine.trace.requested){
                const auto& gap=field->engine.trace.longestGap;
                j["activity"]=activity->report(gap.gapBegin,gap.gapEnd);
            }else j["activity"]=activity->report();
        }
        if(rate)j["rate_trace"]=rate->report();
        j["pd0"]=stage[2].dump();j["pd1"]=stage[3].dump();
        for(unsigned i=0;i<9;i++)j["stages"][av2::Activity::stageName(i)]=stage[4+i].dump();
        for(unsigned i=0;i<std::size(pipeline);i++)j["stages"][av2::Activity::stageName(i+9)]=pipeline[i].dump();
        for(unsigned i=0;i<std::size(filterNames);i++)j["filters"][filterNames[i]]=stage[13+i].dump();
        for(unsigned i=0;i<std::size(configNames);i++)j["mode_config"][configNames[i]]=config[i].dump();
        if(centerPipe)j["center_gpu"]={{"compute",centerExec.dump()},{"pack",centerPack.dump()},
            {"references",centerRefs.load()},{"tiles",centerTiles.load()},{"used",centerUsed.load()},
            {"half_four",halfFour.load()},{"half_eight",halfEight.load()},{"half_diag",halfDiag.load()},
            {"half_pixels",halfPixels.load()},{"half_errors",halfErrors.load()},
            {"pixels",centerPixels.load()},{"audit",mode==59||mode==61},{"errors",centerErrors.load()}};
        if(mode>=65)j["warp"]={{"tiles",warpTiles.load()},{"checked",warpChecks.load()},{"errors",warpErrors.load()},
            {"ref_tiles",refTiles.load()},{"ref_checked",refChecked.load()},{"ref_errors",refErrors.load()},
            {"ref_suggested",refSuggested.load()},{"ref_skipped",refSkipped.load()},{"ref_pixels",refPixels.load()},
            {"stack",refRoute[0].load()},{"refined",refRoute[1].load()},{"compound",refRoute[2].load()},
            {"suggested",warpProposed.load()},{"skipped",warpSkipped.load()},{"pixels",warpPixels.load()}};
        if(rdMode&&(mode==69||mode==71))j["rd_distortion"]={{"mode",rdMode},
            {"gpu_predictions",rdGpu.load()},{"empty_residuals",rdEmpty.load()},{"unused_intra",rdIntra.load()},
            {"skipped_luma_pixels",rdMode==1?rdPixels.load():0},{"checked",rdChecks.load()},{"differences",rdErrors.load()}};
        if(tip8Mode&&(mode==69||mode==71))j["tip8_gpu"]={{"mode",tip8Mode},{"frames",tip8Maps.load()},
            {"tiles",tip8Tiles.load()},{"queries",tip8Queries.load()},{"eligible",tip8Eligible.load()},
            {"early",tip8Early.load()},{"moving",tip8Moving.load()},{"fractional",tip8Fractional.load()},
            {"edges",tip8Edges.load()},{"changed",tip8Changed.load()},{"errors",tip8Errors.load()},
            {"avoided",tip8Mode==1?tip8Eligible.load():0}};
        if(rmvMode&&(mode==69||mode==71))j["refinemv_gpu"]={{"mode",rmvMode},{"frames",rmvMaps.load()},
            {"tiles",rmvTiles.load()},{"queries",rmvQueries.load()},{"aligned",rmvAligned.load()},
            {"pairs",rmvPairs.load()},{"matches",rmvMatches.load()},{"reversed",rmvReversed.load()},
            {"early_tiles",rmvEarly.load()},{"probes",rmvProbes.load()},{"centres",rmvCentres.load()},
            {"forced",rmvForced.load()},{"windows_avoided",rmvMode==3?2*rmvCentres.load():0},
            {"errors",rmvErrors.load()},{"avoided",(rmvMode&1u)?rmvMatches.load():0}};
        if(momentsMode&& (mode==69||mode==71))j["tip_moments"]={{"mode",momentsMode},
            {"frames",momentMaps.load()},{"tiles",momentTiles.load()},{"bytes",momentTiles.load()*16}};
        if((mode>=62&&mode<=64)||(momentsMode&&(mode==69||mode==71)))j["screen"]={{"queries",screened.load()},{"pixels",screenPixels.load()},
            {"rejected",screenRejected.load()},{"skipped_pixels",(mode==63||((mode==69||mode==71)&&momentsMode==2))?0:avoided.load()},
            {"checked",screenChecks.load()},{"errors",screenErrors.load()}};
        if(recon)j["recon_cache"]={{"dense",dense},{"hits",recon->hits},{"uploads",recon->copies},
            {"queries",recon->queries.load()},{"potential",recon->potential},{"empty",recon->empty},
            {"reserved_bytes",recon->resident},{"slots",av2::ReconWindow::slots}};
        if(dip()){
            auto& r=j["dip_gpu"];
            r={{"mode",dip()},{"frames",dipFrames},{"blocks",dipBlocks},{"checked",dipVerified},
               {"errors",dipErrors},{"matrix_bytes",av2::Dip::matrixBytes},{"map_bytes",4*dipBlocks}};
            for(auto& l:dipReport)r["layers"].push_back({{"blocks",l.blocks.load()},{"trials",l.trials.load()},
                {"excluded",l.removed.load()},{"rejected",l.rejected.load()},{"wins",l.wins.load()},
                {"misses",l.misses.load()},{"excluded_worker_ms",l.ns.load()/1e6}});
        }
        if(seedPolicy()||rootPolicy()){
            auto& t=j[rootPolicy()?"root_gpu":"seed_gpu"];
            t={{"mode",rootPolicy()?rootPolicy():seedPolicy()},{"frames",contestFrames},{"roots",seedRoots},
               {"checked",seedChecked},{"errors",seedErrors}};
            for(auto& l:seedLayers)t["layers"].push_back({{"tried",l.tried.load()},
                {"accepted",l.accepted.load()},{"used",l.used.load()},{"leaves32",l.small.load()},
                {"leaves64",l.medium.load()},{"leaves128",l.large.load()},{"cells",l.cells.load()},
                {"matches",l.matches.load()},{"pd0_worker_ms",l.ns.load()/1e6}});
            if(rootPolicy()>=13){
                for(unsigned layer=0;layer<8;layer++){
                    auto& r=t["layers"][layer];
                    auto& l=seedLayers[layer];
                    if(rootPolicy()>=19){
                        const auto wide=l.expand.load(),tall=l.shrink.load();
                        r["leaves64x32"]=2*wide;
                        r["leaves32x64"]=2*tall;
                        r["leaves32"]=l.small.load()-4*(wide+tall);
                    }else{
                        r["expand64"]=l.expand.load();
                        r["shrink64"]=l.shrink.load();
                    }
                }
            }
            if(rootPolicy()&&!(rootPolicy()&1)){
                for(unsigned layer=0;layer<8;layer++){
                    auto& h=t["layers"][layer]["sizes"];
                    const bool rect=rootPolicy()>=19;
                    for(unsigned bin=0;bin<(rect?80u:48u);bin++){
                        auto& row=seedLayers[layer].counts[bin];
                        std::vector<uint64_t> values(rect?11:9);
                        for(unsigned i=0;i<values.size();i++)values[i]=row[i].load();
                        h.push_back(values);
                    }
                }
            }
        }
        if(finishPolicy()){
            auto& t=j["final_gpu"];
            t={{"mode",finishPolicy()},{"frames",contestFrames},{"quadrants",4*contestTiles},
               {"checked",finalChecked},{"errors",finalErrors}};
            for(auto& l:finalLayers)t["layers"].push_back({{"eligible",l.eligible.load()},
                {"votes",l.votes.load()},{finishPolicy()>4?"node_pixels":"removed",l.removed.load()},{"changed",l.changed.load()},
                {"worker_ms",l.ns.load()/1e6}});
        }
        if(stopPolicy()){
            auto& t=j["stop_gpu"];
            t={{"mode",stopPolicy()},{"frames",contestFrames},{"quadrants",4*contestTiles},
               {"checked",stopChecked},{"errors",stopErrors}};
            if(cacheSelected())t["cache_override"]=cacheOverride;
            if(cachePolicy())t["reuse"]={{"queries",warpQueries.load()},{"matches",warpHits.load()},
                {"checked",(cachePolicy()&1u)?0ull:warpHits.load()},{"errors",reuseErrors.load()},
                {"rejected",warpRejected.load()},{"pixels",warpAvoided.load()}};
            if(cachePolicy()>=3)t["extra"]={{"queries",extraQueries.load()},{"matches",extraHits.load()},
                {"rejected",extraRejected.load()},{"pixels",extraAvoided.load()}};
            for(auto& l:stopClasses)t["classes"].push_back({{"blocks",l.blocks.load()},
                {"trials",l.trials.load()},{"excluded",l.excluded.load()},{"rejected",l.rejected.load()},
                {"better",l.better.load()},{"missed",l.missed.load()},{"excluded_worker_ms",l.ns.load()/1e6}});
        }
        if(early()){
            auto& jEarly=j["early_gpu"];
            jEarly={{"mode",early()},{"frames",contestFrames},{"tiles",contestTiles},
                    {"checked",earlyChecked},{"errors",earlyErrors}};
            for(auto& l:earlyLayers)jEarly["layers"].push_back({{"blocks",l.blocks.load()},
                {"proposed",l.proposed.load()},{"protected",l.protectedRefs.load()},
                {"filtered",l.filtered.load()},{"groups",l.groups.load()},
                {"winners",l.winners.load()},{"hits",l.hits.load()}});
        }
        if(keyAngle()){
            auto& l=keyReport;
            j["key_angle_gpu"]={{"mode",keyAngle()},{"frames",keyFrames},{"quadrants",4*keyTiles},
                {"checked",keyChecked},{"errors",keyErrors},{"upload_bytes",keyBytes},{"readback_bytes",4*keyTiles},
                {"host_ms",keyNs/1e6},{"blocks",l.blocks.load()},{"trials",l.trials.load()},
                {"excluded",l.removed.load()},{"rejected",l.rejected.load()},{"wins",l.wins.load()},
                {"misses",l.misses.load()},{"excluded_worker_ms",l.ns.load()/1e6}};
        }
        if(angle()){
            auto& r=j["angle_gpu"];
            r={{"mode",angle()},{"frames",contestFrames},{"quadrants",4*contestTiles},
               {"checked",angleChecked},{"errors",angleErrors}};
            for(auto& l:angleReport)r["layers"].push_back({{"blocks",l.blocks.load()},{"trials",l.trials.load()},
                {"excluded",l.removed.load()},{"rejected",l.rejected.load()},{"wins",l.wins.load()},
                {"misses",l.misses.load()},{"excluded_worker_ms",l.ns.load()/1e6}});
        }
        if(rays())j["ray_gpu"]={{"mode",rays()},{"frames",rayFrames},{"quadrants",rayGroups},
            {"checked",rayChecked},{"errors",rayErrors},{"blocks",rayStats.blocks.load()},
            {"trials",rayStats.trials.load()},{"excluded",rayStats.removed.load()},
            {"rejected",rayStats.rejected.load()},{"misses",rayStats.misses.load()},
            {"worker_ms",rayStats.ns.load()/1e6}};
        if(origin())j["origin_gpu"]={{"mode",origin()},{"hits",originHits.load()},
            {"pixels",originPixels.load()},{"large",originLarge.load()},{"errors",originErrors.load()},
            {"checked",origin()==2?originHits.load():0},{"skipped_pixels",origin()==1?originPixels.load():0}};
        if(scout()&&open){
            auto& r=j["scout_gpu"];
            r={{"mode",scout()},{"frames",scoutFrames},{"tiles",scoutTiles},
               {"checked",open->scoutChecks},{"errors",open->scoutErrors}};
            for(unsigned l=0;l<8;l++)for(auto& b:scouts[l])
                r["layers"][l].push_back({{"calls",b.calls.load()},{"selected",b.selected.load()},
                    {"integer",b.integer.load()},{"fractional",b.fractional.load()},
                    {"changed",b.changed.load()},{"winners",b.winners.load()},
                    {"changed_winners",b.altered.load()},{"worker_ms",b.ns.load()/1e6}});
        }
        if(margin()){
            auto& r=j["margin_gpu"];
            r={{"mode",margin()},{"frames",marginFrames},{"quadrants",marginQuads},
               {"checked",marginChecks},{"errors",marginErrors}};
            for(unsigned l=0;l<8;l++)for(auto& b:marginBins[l])
                r["layers"][l].push_back({{"blocks",b.blocks.load()},{"candidates",b.generated.load()},
                    {"intra_winners",b.intra.load()},{"worker_ms",b.ns.load()/1e6}});
        }
        if(phasePolicy()){
            auto& r=j["phase_gpu"];
            r["mode"]=phasePolicy();
            if(phasePolicy()>=7 && open){
                r["response"]={{"frames",responseFrames},{"tiles",responseTiles},
                    {"checked",open->responseChecks},{"errors",open->responseErrors}};
            }
            for(unsigned i=0;i<2;++i){
                auto& s=halfStats[i];
                r[i?"pme":"me"]={{"calls",s.calls.load()},{"pixels",s.area.load()},
                    {"votes",s.votes.load()},{"covered_pixels",s.covered.load()},
                    {"neighbors",s.moved.load()},{"improved",s.better.load()},{"matched",s.same.load()}};
            }
        }
        if(quota()){
            auto& r=j["split_quota"];
            r={{"mode",quota()},{"frames",quotaFrames},{"tiles",quotaTiles},
               {"checked",quotaChecked},{"errors",quotaErrors}};
            for(auto& b:splitStats)r["shapes"].push_back({{"considered",b.considered.load()},
                {"votes",b.votes.load()},{"remaining_pixels",b.pixels.load()},{"better",b.better.load()},
                {"winners",b.winners.load()},{"inclusive_worker_ms",b.ns.load()/1e6},
                {"after",{b.after[0].load(),b.after[1].load(),b.after[2].load()}}});
        }
        if(fan()){
            j["fan_gpu"]={{"mode",fan()},{"frames",fanFrames},{"quadrants",fanGroups},
                {"checked",fanChecked},{"errors",fanErrors},{"blocks",fanStats.blocks.load()},
                {"trials",fanStats.trials.load()},{"excluded",fanStats.removed.load()},
                {"rejected",fanStats.rejected.load()},{"misses",fanStats.misses.load()},
                {"worker_ms",fanStats.ns.load()/1e6}};
        }
        if(intraGate()){
            auto& r=j["intra_gate"];
            r={{"mode",intraGate()},{"frames",gateMaps.load()},{"tiles",gateTiles.load()},
               {"checked",gateChecks.load()},{"errors",gateErrors.load()}};
            for(auto& n:gateLevels)r["grades"].push_back(n.load());
            for(auto& b:gateBins)r["bins"].push_back({{"blocks",b.blocks.load()},{"candidates",b.generated.load()},
                {"intra_winners",b.intra.load()},{"worker_ms",b.ns.load()/1e6}});
        }
        if(contest()){
            auto& r=j["contest_gpu"];
            r={{"mode",contest()},{"frames",contestFrames},{"tiles",contestTiles},
               {"checked",contestChecked},{"errors",contestErrors}};
            if(contest()>=7)for(auto& b:motionGrades)r["search"].push_back({{"blocks",b.blocks.load()},
                {"pme",b.pme.load()},{"subpel",b.subpel.load()},{"highest",b.highest.load()}});
            for(auto& b:contestBins)r["bins"].push_back({{"blocks",b.blocks.load()},
                {"generated",b.generated.load()},{"intra",b.intra.load()},{"ms",b.ns.load()/1e6}});
        }
        if(tx()){
            auto& r=j["tx_gpu"];
            r={{"mode",tx()},{"frames",txFrames},{"audit",!(tx()&1u)},
               {"checked",txChecked},{"errors",txBad}};
            if(!(tx()&1u)){
                r["eligible_cells"]=txVotes;r["strict_cells"]=txStrict;
            }
            unsigned k=0;
            for(auto label:{"intra","other_inter","matched","strict"}){
                auto& v=txReports[k++];
                r[label]={{"calls",v.calls.load()},{"pixels",v.pixels.load()},{"worker_ms",v.ns.load()/1e6},
                         {"empty_luma",v.empty.load()},{"txt_enabled",v.txt.load()},{"txs_enabled",v.txs.load()}};
            }
        }
        if(rank()){
            auto& r=j["rank_gpu"];
            r={{"mode",rank()},{"frames",rankFrames},{"tiles",rankTiles},{"checked",rankVerified},{"errors",rankErrors}};
            for(auto& row:ranks){
                Json l={{"blocks",row.blocks.load()},{"unknown",row.unknown.load()}};
                for(unsigned k=0;k<4;k++){
                    l["trials"].push_back(row.trials[k].load());
                    l["rejected"].push_back(row.rejected[k].load());
                    l["winners"].push_back(row.winners[k].load());
                }
                r["layers"].push_back(l);
            }
        }
        if(gateMode&&(mode==69||mode==71))j["gate_gpu"]={{"mode",gateMode},{"classes",gateBlocks.load()},
            {"warp",gateWarp.load()},{"pairs",gatePair.load()},{"rejected",gateRejected.load()},
            {"better",gateBetter.load()},{"pixels",gatePixels.load()}};
        if(localMode)j["local_gpu"]={{"mode",localMode},{"cells",localCells.load()},{"checked",localChecked.load()},
            {"differences",localErrors.load()},{"stable",localStable.load()},{"inter",localInter.load()},
            {"clear",localClear.load()},{"warp_skipped",localDropped[0].load()},{"intra_skipped",localDropped[1].load()},
            {"refine_skipped",localDropped[2].load()},{"compound_skipped",localDropped[3].load()}};
        if(trimPlanes&&(mode==69||mode==71)){
            for(unsigned i=0;i<2;i++)
                j["planes_saved"][i?"lr":"dlf"]={{"pairs",planePairs[i].load()},
                    {"allocation_bytes",planeAllocated[i].load()},{"copy_bytes",planeCopied[i].load()}};
        }
        if(lrMode)j["lr_gpu"]={{"mode",lrMode},{"compute",lrExec.dump()},{"tiles",lrTiles.load()},
            {"checked",lrChecked.load()},{"differences",lrWrong.load()},{"proposed",lrProposed.load()},
            {"skipped",lrSkipped.load()},{"full",lrFull.load()},{"selected",lrSelected.load()},
            {"disagree",lrDisagree.load()},{"sse",lrSse.load()},{"gain",lrGain.load()},{"local_gain",lrLocalGain.load()}};
        if(rowPool)j["tip_rows"]={{"workers",rowPool->size()},{"audit",rowAudit},{"time",rowTime.dump()},
            {"rows",rowCount.load()},{"samples",rowSamples.load()},{"differences",rowFailures.load()}};
        if(fit())j["fit_gpu"]={{"mode",fit()},{"regions",fitTotal.load()},{"votes",fitSelected.load()},
            {"checked",fitChecked.load()},{"differences",fitWrong.load()},{"stack",fitExtra[0].load()},
            {"refined",fitExtra[1].load()},{"compound",fitExtra[2].load()}};
        if(split())j["split_gpu"]={{"mode",splitMode},{"tiles",mosaicTiles.load()},{"checked",splitValidated.load()},
            {"differences",mosaicWrong.load()},{"probes",splitProbes.load()},{"accepted",splitAccepted.load()},
            {"residual",splitResidual.load()},{"pixels",splitArea.load()}};
        if(plan())j["plan_gpu"]={{"mode",planMode},{"tiles",mosaicTiles.load()},{"checked",planValidated.load()},
            {"differences",mosaicWrong.load()},{"guided",planRanks[0].load()},{"limited",planRanks[1].load()},
            {"strict",planRanks[2].load()},{"pixels",planPixels.load()}};
        if(mosaic())j["mosaic_gpu"]={{"mode",mosaicMode},{"checked",mosaicTiles.load()},{"differences",mosaicWrong.load()},
            {"considered",mosaicTried.load()},{"proposed",mosaicAccepted.load()},{"low_layer",mosaicLow.load()},
            {"weak_regions",mosaicWeak.load()},{"used",(mosaicMode&1u)?mosaicAccepted.load():0}};
        if(budgetMode)j["budget_gpu"]={{"mode",budgetMode},{"maps",budgetMaps.load()},
            {"checked",budgetChecks.load()},{"differences",budgetErrors.load()},{"eligible",budgetEligible.load()},
            {"changed",budgetChanged.load()},{"qindex_delta",budgetDelta.load()}};
        if(budgetMode>=13)j["reference_votes"]={{"cells",demandCells.load()},{"checked",demandChecked.load()},
            {"frames",demandFrames.load()},{"boost",demandBoost.load()}};
        if(reconMode)j["recon_gpu"]={{"mode",reconMode},{"frames",reconFrames.load()},
            {"votes",reconVotes.load()},{"clean",reconClean.load()},{"blocks",reconUsed[0].load()},
            {"motion",reconUsed[1].load()},{"refine",reconUsed[2].load()},
            {"satd_blocks",satdBlocks.load()},{"satd_votes",satdVotes.load()},
            {"satd_queries",reconUsed[3].load()},{"satd_shortcuts",reconUsed[4].load()}};
        if(tplMode&&(mode==69||mode==71))j["tpl_gpu"]={{"mode",tplMode},{"compute",tplExec.dump()},
            {"wide",tplWide.load()},{"wide_sad",tplWideSad.load()},
            {"sad",tplSad.load()},{"sad_errors",tplSadWrong.load()},{"winners",tplWinners.load()},
            {"cache_hits",tplHits},{"plane_uploads",tplCopies},{"slots",field?field->engine.residentSlots:0u},
            {"cache_bytes",field?uint64_t(field->engine.residentSlots)*field->w*field->h*2:0ull},
            {"references",tplRefs.load()},{"submits",tplSubmits.load()},{"uploaded_bytes",tplUploaded.load()},
            {"consumed",tplUsed.load()},{"fallback",tplNative.load()},{"checked",tplChecked.load()},{"differences",tplWrong.load()}};
        if(tipMode&&tipPack)j["tip_pack"]={{"mode",tipPack},{"frames",tipPackFrames.load()},
            {"cells",tipPackCells.load()},{"groups",tipPackGroups.load()},
            {"checked",tipPackVerified.load()},{"errors",tipPackErrors.load()}};
        if(tipMode)j["tip_gpu"]={{"mode",tipMode},{"bypassed",tipBypassed.load()},{"compute",tipExec.dump()},{"blocks",tipBlocks.load()},
            {"bidirectional",tipBidir.load()},{"gain",tipGain.load()},{"single",tipSingle.load()},
            {"delta",tipDelta.load()},{"proposed",tipProposed.load()},{"skipped",tipSkipped.load()},
            {"checked",tipChecks.load()},{"differences",tipErrors.load()}};
        if(cdefIsolation())j["cdef_isolation"]={{"mode",cdefIsolation()},
            {"map_queries",nativeMapQueries.load()},{"joint_queries",nativeJointQueries.load()}};
        if(jointMode&&!(cdefIsolation()&2u))j["joint_gpu"]={{"compute",jointExec.dump()},{"wide",jointWide.dump()},{"checked",jointChecks.load()},
            {"rounds",jointRounds.load()},{"exhaustive_rounds",av2::Joint::exhaustive*jointExec.count.load()},
            {"pair_evaluations",jointEvaluations.load()},{"exhaustive_pairs",av2::Joint::exhaustive*jointPairs.load()},
            {"differences",jointErrors.load()},{"pairs",jointPairs.load()},{"blocks",jointBlocks.load()},{"mode",jointMode}};
        if(directCdef==2&&trimPlanes&&(mode==69||mode==71))j["dlf_pool"]={{"created",dlfCreated.load()},
            {"reused",dlfReused.load()},{"allocated_bytes",dlfInitialBytes.load()},{"reused_bytes",dlfRepeatBytes.load()}};
        if(directCdef&&(mode==69||mode==71))j["cdef_view"]={{"frames",viewFrames.load()},
            {"fallback",viewFallback.load()},{"applied",viewApply.load()},{"host_copy_bytes_saved",viewBytes.load()}};
        if(cdefMap)j["cdef_gpu"]={{"compute",cdefExec.dump()},{"blocks",cdefBlocks.load()},
            {"compact",cdefMap->compact},{"dense_bytes",cdefMap->denseBytes},
            {"columns_y",cdefMap->columnsY},{"columns_uv",cdefMap->columnsUV},
            {"streamed",cdefMap->streamed},{"upload_commands",cdefMap->uploadCommands},
            {"readback_commands",cdefMap->readbackCommands},{"peak_upload_bytes",cdefMap->peakUpload},
            {"peak_readback_bytes",cdefMap->peakReadback},
            {"staged",cdefStage},{"upload_capacity",cdefMap->pixelCapacity},{"uploads",cdefMap->uploads},
            {"uploaded_bytes",cdefMap->uploadedBytes},{"host_cached",cdefMap->upload.cached},
            {"fused_batch",cdefMap->fusedBatch},{"bands",cdefMap->bands},{"dispatches",cdefMap->dispatches},
            {"requested_rows",cdefBand},{"band_rows",cdefMap->bandRows},{"submits",cdefMap->submits},
            {"incomplete_rows",cdefMap->pendingRows},{"last_row_start",cdefMap->firstRow},{"phase",cdefMap->phase},
            {"device_bytes",cdefMap->capacity},{"copies",cdefMap->copies},{"copied_bytes",cdefMap->copiedBytes},
            {"used",cdefUsed.load()},{"errors",cdefErrors.load()},{"audit",auditCdef()},
            {"chroma_trials",chromaTrials.load()},{"chroma_scores",chromaUsed.load()},{"chroma_errors",chromaErrors.load()},
            {"luma_trials",lumaTrials.load()},{"luma_scores",lumaUsed.load()},{"luma_errors",lumaErrors.load()}};
        if(gdf&&cacheGdf())j["gdf_reuse"]={{"mode",gdfReuse},{"compute",gdfApply.dump()},{"publish",gdfPublish.dump()},
            {"units",appliedUnits.load()},{"pixels",appliedPixels.load()},{"checked",gdfCompared.load()},
            {"differences",gdfMismatch.load()},{"cache_bytes",av2::Gdf::errorBytes},
            {"staged_units",gdf->stagedUnits},{"staging_bytes",gdf->applyPool?av2::Gdf::applyBytes:0u}};
        if(gdf&&gdfPlanes)j["gdf_planes"]={{"mode",gdfPlanes},{"frames",gdfPlanar.load()},
            {"shared",gdfShared.load()},{"units",gdfFrameUnits.load()},
            {"uploaded_bytes",gdfPlaneBytes.load()+8*gdfFrameUnits.load()},
            {"legacy_bytes",uint64_t(av2::Gdf::words)*4*gdfFrameUnits.load()}};
        if(gdf)j["gdf"]={{"frames",gdfFrames.load()},{"units",gdfUnits.load()},{"pixels",gdfPixels.load()},
            {"checked",gdfChecks.load()},{"differences",gdfErrors.load()},{"compute",gdfExec.dump()},
            {"packing_ms",gdfNs.load()/1e6},{"device_local",gdf->gpu.input.local}};
        if(detailed){
            const char* areas[]={"le_8x8","le_16x16","le_32x32","le_64x64","larger"};
            for(unsigned p=0;p<2;p++)for(unsigned i=0;i<2;i++)for(unsigned a=0;a<5;a++)
                j["decisions"][p?"pd1":"pd0"][i?"intra_picture":"inter_picture"][areas[a]]=decisions[p][i][a].dump();
            const char* searchKeys[]={"me_integer","me_center","me_subpel","me_after_pruning","pme_integer","pme_subpel"};
            for(unsigned kind=0;kind<6;kind++)for(unsigned a=0;a<5;a++){
                auto& r=pd1Search[kind][a];
                j["pd1_search"][searchKeys[kind]][areas[a]]={
                    {"calls",r.calls.load()},{"changed",r.changed.load()},{"pixels",r.pixels.load()},
                    {"worker_ms",r.ns.load()/1e6},{"unchanged_ms",r.staticNs.load()/1e6}};
            }
            const char* families[]={"setup","intra","inter_empty","inter_residual"};
            const char* setupKeys[]={"initial","mv_table","prepare_search","me_refine","prune_subpel","pme","configure"};
            const char* finalKeys[]={"prediction","prepare_tx","luma_or_intra","chroma","finish"};
            for(unsigned kind=0;kind<4;kind++)for(unsigned a=0;a<5;a++){
                auto& rec=pd1Phases[kind][a];
                auto& phase=j["pd1_phases"][families[kind]][areas[a]];
                phase["calls"]=rec.calls.load();
                phase["pixels"]=rec.pixels.load();
                for(unsigned k=0;k<(kind?5u:7u);k++)
                    phase["worker_ms"][kind?finalKeys[k]:setupKeys[k]]=rec.ns[k].load()/1e6;
            }
            const char* groups[]={"intra_other","intra_directional","intra_mrl","inter_single","inter_compound","intrabc"};
            for(unsigned p=0;p<2;p++)for(unsigned i=0;i<2;i++)for(unsigned g=0;g<6;g++)
                j["shortlist"][p?"pd1":"pd0"][i?"intra_picture":"inter_picture"][groups[g]]=fast[p][i][g].dump();
            const char* pairs[]={"skip","refinemv","other_motion","deferred_opfl","fractional","integer","rank_proposed"};
            for(unsigned p=0;p<2;p++)for(unsigned i=0;i<2;i++)for(unsigned g=0;g<7;g++)
                j["compound_motion"][p?"pd1":"pd0"][i?"intra_picture":"inter_picture"][pairs[g]]=fast[p][i][g+25].dump();
            const char* warpKinds[]={"stack","stack_mvd","causal","delta","extend","other"};
            for(unsigned p=0;p<2;p++)for(unsigned i=0;i<2;i++)for(unsigned g=0;g<6;g++)
                j["warp_motion"][p?"pd1":"pd0"][i?"intra_picture":"inter_picture"][warpKinds[g]]=fast[p][i][g+32].dump();
            const char* kinds[]={"tools","other_ref","unaligned","zero","integer","half_axis","half_diag",
                                 "quarter","eighth","anchor_match","within_one","tip","bawp","interintra",
                                 "warped_or_other","refinemv","skip","other_mode","filter_search"};
            for(unsigned p=0;p<2;p++)for(unsigned i=0;i<2;i++)for(unsigned g=0;g<19;g++)
                j["single_motion"][p?"pd1":"pd0"][i?"intra_picture":"inter_picture"][kinds[g]]=fast[p][i][g+6].dump();
        }
        if(open){
            j["open_me"]={{"frames",openExec.count.load()},{"ms",openExec.ns.load()/1e6},
                {"pipeline_builds",openBuilds},{"pipeline_setup_ms",openSetupNs/1e6},
                {"references",meRefs.load()},{"regions",meBlocks.load()},{"accepted",accepted.load()},{"segments",meSegments.load()},
                {"probe_costs",open->probeCosts},{"probe_checked",open->probeChecks},{"probe_errors",open->probeErrors},
                {"anchors",open->anchors},{"anchors_checked",open->anchorChecks},{"anchor_errors",open->anchorErrors},
                {"rank_far",farRejected.load()},{"rank_groups",rankGroups.load()},{"rank_weak",weakRejected.load()},{"rank_stationary",stationaryRejected.load()},
                {"rank_pixels",rankPixels.load()},{"refinements_saved",refinementsSaved.load()},{"direction_costs",open->dirCosts},{"directions_checked",open->dirChecks},{"direction_errors",open->dirErrors},
                {"angular_blocks",angularBlocks.load()},{"angular_rejected",angularRejected.load()},
                {"pair_costs",open->compoundCount},{"pairs_checked",open->compoundChecked},
                {"pair_differences",open->compoundErrors},{"guided_pair_blocks",pairBlocks.load()},
                {"pairs_rejected",pairRejected.load()},{"singles_rejected",singleRejected.load()},
                {"fallback",rejected.load()},{"uploads",open->uploads},{"cache_hits",open->hits},
                {"checked",open->verified},{"differences",open->differences},{"pending",tables.size()},
                {"tree_checked",open->treeChecks},{"tree_differences",open->treeErrors},{"table_bytes",open->tableBytes},
                {"resident_bytes",av2::OpenMe::inBytes(field->w,field->h)},
                {"max_table_bytes",av2::OpenMe::outBytes(field->w,field->h,dip()!=0,rays()!=0||rootPolicy()!=0)}};
        }
        if(temporal){
            j["tf_gpu"]=tfExec.dump();
            j["tf_gpu"]["profile"]=mode>=28?tfProfile:0u;
            j["tf_gpu"]["verify_live"]=tfVerify;
            j["tf_gpu"]["references"]=tfRefs.load();
            j["tf_gpu"]["pixels"]=tfPixels.load();
            j["tf_gpu"]["chroma_frames"]=tfChroma.load();
            j["tf_gpu"]["checked"]=temporal->verified;
            j["tf_gpu"]["half_pel_vectors"]=temporal->fractional;
            j["tf_gpu"]["differences"]=temporal->differences;
        }
        if(field){
            j["gpu"]=field->engine.name;
            auto& g=field->engine;
            if(g.trace.requested)j["device_trace"]={{"checkpoints",bool(g.trace.read)},
                {"fault",bool(g.trace.fault)},{"batch",g.trace.batch},{"submitted",g.trace.submitted},
                {"completed",g.trace.completed},{"host",g.trace.host},{"device_lost",g.trace.reported}};
            if(g.trace.requested){
                auto sample=[](const compute::DeviceTrace::Sample& h){
                    return Json{{"batch",h.id},{"engine",h.engine},{"recorded_mask",h.points},
                        {"complete",h.done},{"timed",h.timed},{"gap_ms",h.gapMs},
                        {"submit_to_fence_ms",h.waitMs},{"gpu_ms",h.gpuMs},
                        {"map",h.mapIndex},{"first_row",h.firstRow},{"rows",h.rows},{"planes",h.planes},
                        {"upload_bytes",h.upload},{"readback_bytes",h.download},
                        {"joint_blocks",h.blocks},{"joint_pairs",h.pairs}};
                };
                auto& trace=j["device_trace"];
                trace["recent"]=Json::array();
                g.trace.visit([&](const auto& h){trace["recent"].push_back(sample(h));});
                if(g.trace.slowest.id)trace["slowest_fence"]=sample(g.trace.slowest);
                if(g.trace.longestGap.id)trace["longest_gap"]=sample(g.trace.longestGap);
            }
            if(g.timestamps){
                auto& profile=j["queue_timing"];
                profile["tick_ns"]=g.nsPerTick;
                profile["valid_bits"]=g.timestampBits;
                const char* engines[]={"adjacent","open_me","temporal","gdf","cdef","center","tip","restoration","tpl"};
                static_assert(std::size(engines)==std::tuple_size_v<decltype(g.times)>);
                double gpuMs=0,waitMs=0;
                for(unsigned i=0;i<g.times.size();i++){
                    auto& t=g.times[i];
                    profile[engines[i]]={{"samples",t.samples},{"gpu_ms",t.gpuMs},
                                         {"peak_ms",t.maxMs},{"submit_to_fence_ms",t.submitMs}};
                    gpuMs+=t.gpuMs;waitMs+=t.submitMs;
                }
                profile["gpu_ms"]=gpuMs;
                profile["submit_to_fence_ms"]=waitMs;
            }
            j["field"]={{"cells",cells.load()},{"pairs",pairs.load()},{"leaves",leaves.load()},
                {"leaf_pixels",leafPixels.load()},{"resident_bytes",2*field->plane},{"regions128",largeRegions.load()},
                {"device_local",field->engine.input.local},{"pd0_replaced",trees.load()},
                {"coherent64",coherent.load()},{"stationary64",stationary.load()},
                {"restored_trees",restoredTrees.load()},{"guided_blocks",guidedBlocks.load()},{"refs_pruned",refDrops.load()},{"intra_skipped",intraDrops.load()},
                {"shortlists",fastModes.load()},{"adaptive",adaptive.load()},{"complex",highMotion.load()}};
        }
        for(unsigned i=0;i<=64;i++)if(widths[i])j["widths"][std::to_string(i)]=widths[i].load();
        j["diff_cost"]=diffCost.load();j["diff_vector"]=diffVector.load();
        for(auto& b:buckets)j["buckets"].push_back({{"samples",b.samples.load()},{"cpu_us",b.cpu.load()/1e3},
            {"gpu_us",b.gpu.load()/1e3},{"mismatches",b.errors.load()}});
        auto data=j.dump(2,' ',false,Json::error_handler_t::replace);
        auto path=std::filesystem::u8path(report);
        auto file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        DWORD written=0;
        bool ok=WriteFile(file,data.data(),DWORD(data.size()),&written,nullptr)&&written==data.size();
        CloseHandle(file);
        return ok;
    }
};
}
void* vkcf_me_open(int mode,const char* report)try{return new Session(mode,report);}catch(...){return nullptr;}
unsigned vkcf_review(void* opaque,unsigned op,unsigned layer){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->reviewMode||(s->mode!=69&&s->mode!=71)||!op||op>5||layer>7||
       (s->reviewMode!=op&&s->reviewMode!=6))return 0;
    s->reviews[op-1][layer].fetch_add(1,std::memory_order_relaxed);
    return 1;
}
unsigned vkcf_restore_filters(void* opaque,unsigned highest){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->restoreMode||(s->mode!=69&&s->mode!=71)||s->failures)return 0;
    if(!highest&&s->restoreMode!=4)return 0;
    ++s->restorePictures;
    if(highest)++s->restoreHighest;
    return s->restoreMode;
}
namespace { thread_local Session* buildingPools=nullptr; }
void* vkcf_storage_scope(void* opaque){
    auto previous=buildingPools;
    auto current=static_cast<Session*>(opaque);
    buildingPools=current&&current->mappedPictures?current:nullptr;
    return previous;
}
int vkcf_storage_take(uint64_t bytes,void** view){
    if(!buildingPools||bytes<131072||!view)return 0;
    *view=nullptr;
    try{*view=buildingPools->pictures.take(size_t(bytes));}
    catch(...){++buildingPools->errors;}
    return 1;
}
int vkcf_mi_register(void* base,uint64_t bytes,unsigned stride,unsigned rows){
    auto s=buildingPools;
    if(!s||!s->miPolicy)return 0;
    MEMORY_BASIC_INFORMATION info{};
    if(!base||!stride||!rows||((stride|rows)&31u)||bytes<131072||
       (uintptr_t(base)&4095u)||s->miCount>=s->miStores.size()||
       !VirtualQuery(base,&info,sizeof(info))||info.Type!=MEM_MAPPED){
        ++s->miMiss;
        return 0;
    }
    s->miStores[s->miCount++]={base,bytes,stride,rows};
    return s->miPolicy==2;
}
int vkcf_frame_table(void* owner,unsigned category,uint64_t bytes,void** view){
    // Startup tables are requested inside the SVT construction scope.
    // Lazy final-block chunks use the worker's picture owner instead.
    auto s=owner?static_cast<Session*>(owner):buildingPools;
    if(!s||!s->frameStorage||!bytes||category>=std::size(s->frameTables))return 0;
    if(category>=Session::workerBase&&!s->workerStorage)return 0;
    if(category){
        if(!view)return 0;
        try{*view=s->pictures.take(size_t(bytes));}
        catch(...){*view=nullptr;}
        if(!*view){++s->tableFallback;return 0;}
    }
    ++s->frameTables[category].count;
    s->frameTables[category].bytes+=bytes;
    return 1;
}
int vkcf_storage_return(void* p){return av2::PictureStorage::release(p);}
int vkcf_compact_pools(void* opaque){
    return opaque ? int(static_cast<Session*>(opaque)->compactPools) : 0;
}
void vkcf_pool_ref(void* opaque,unsigned op){
    auto s=static_cast<Session*>(opaque);
    if(!s||op>=std::size(s->poolRefs))return;
    ++s->poolRefs[op];
    if(op==3)++s->failures;
}
void vkcf_pool_sample(void* opaque,unsigned stage,unsigned count){
    auto s=static_cast<Session*>(opaque);
    if(!s||stage>=std::size(s->pool)||s->report.empty())return;
    PROCESS_MEMORY_COUNTERS_EX m{};
    auto& p=s->pool[stage];p.count=count;
    if(K32GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)))
        {p.commit=m.PrivateUsage;p.resident=m.WorkingSetSize;}
}
int vkcf_me_close(void* opaque)try{
    std::unique_ptr<Session> s(static_cast<Session*>(opaque));
    return s && (!s->save()||s->errors||s->failures);
}catch(...){return 1;}
int vkcf_center_enabled(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return !s?0:(s->mode>=62&&s->mode<=64)?3:(s->mode==60||s->mode==61)?2:(s->mode==58||s->mode==59)?1:0;
}
int vkcf_warp_ref_skip(void* opaque,unsigned route,unsigned pixels){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->mode<69||s->mode>71)return 0;
    if(route>=4 && route<=6 && (s->fit()&1u)){route-=4;++s->fitExtra[route];}
    if(route>=3)return 0;
    ++s->refSuggested;++s->refRoute[route];
    if(s->mode==70)return 0;
    ++s->refSkipped;s->refPixels+=pixels;
    return 1;
}
int vkcf_warp_skip(void* opaque,unsigned pixels){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->mode<65||s->mode>71)return 0;
    ++s->warpProposed;
    if(s->mode==67||s->mode==70)return 0;
    ++s->warpSkipped;s->warpPixels+=pixels;
    return 1;
}
void vkcf_screen_check(void* opaque,unsigned error){
    auto s=static_cast<Session*>(opaque);
    ++s->checks;++s->screenChecks;
    if(error){++s->screenErrors;++s->errors;}
}
unsigned vkcf_warp_cache_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->cachePolicy():0;
}
void vkcf_warp_extra(void* opaque,unsigned queries,unsigned hits,unsigned rejected,unsigned errors,unsigned area){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->cachePolicy()<3)return;
    s->extraQueries+=queries;s->extraHits+=hits;s->extraRejected+=rejected;
    s->extraAvoided+=uint64_t(rejected)*area;
    vkcf_warp_reuse(opaque,queries,hits,rejected,errors,area);
}
void vkcf_warp_reuse(void* opaque,unsigned queries,unsigned hits,unsigned rejected,unsigned errors,unsigned area){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->cachePolicy())return;
    if(hits>queries||rejected>hits||!area||area>65536u||errors>hits){++s->errors;return;}
    s->warpQueries+=queries;s->warpHits+=hits;s->warpRejected+=rejected;
    s->warpAvoided+=uint64_t(rejected)*area;
    if(errors){s->reuseErrors+=errors;s->errors+=errors;}
}
void vkcf_screen_result(void* opaque,unsigned pixels,unsigned rejected){
    auto s=static_cast<Session*>(opaque);
    ++s->screened;s->screenPixels+=pixels;
    if(rejected){++s->screenRejected;s->avoided+=pixels;}
}
void vkcf_center_request(void* opaque,unsigned first,unsigned pitch,unsigned nx,unsigned ny){
    auto s=static_cast<Session*>(opaque);
    if(s&&s->recon)s->recon->mark(first,pitch,nx,ny);
}
unsigned vkcf_center_dispatch(void* opaque,const VkcfCenterPlane* planes,unsigned n,
                              unsigned w,unsigned h,uint32_t* map,unsigned capacity){
    auto s=static_cast<Session*>(opaque);
    const bool screen=vkcf_center_enabled(s)==3;
    const unsigned side=screen?16:32,nx=w/side,ny=h/side;
    const unsigned phases=vkcf_center_enabled(s)==2?17u:1u;
    if(!vkcf_center_enabled(s)||!map||!planes||!n||n>(screen?6u:2u)||w>8192||h>8192||
       !nx||!ny||w%2||nx*ny*n*(2*phases+(phases>1?1u:0u))>capacity)return 0;
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(s->failures||!s->field||w!=s->field->w||h!=s->field->h||
           (screen?1:1+n)*2*w*h>s->scratchBytes(w,h))return 0;
        auto& g=s->field->engine;
        if(!s->centerPipe){
            static const uint32_t code[]=
#include "av2_center.inc"
            ;
            static const uint32_t fractional[]=
#include "av2_half.inc"
            ;
            static const uint32_t screening[]=
#include "av2_screen.inc"
            ;
            s->centerPipe=screen?compute::kernel(*g.device,*g.layout,screening,sizeof(screening)):
                phases==1?compute::kernel(*g.device,*g.layout,code,sizeof(code)):
                compute::kernel(*g.device,*g.layout,fractional,sizeof(fractional));
        }
        const auto start=vkcf_me_clock();
        const unsigned offset=2*s->field->plane;
        const unsigned flags=screen?((n<<8)|(s->mode==63?4u:0u)):n|((s->mode==59||s->mode==61)?4u:0u)|(phases>1?8u:0u);
        auto input=static_cast<uint8_t*>(g.input.ptr);
        auto dst=reinterpret_cast<uint16_t*>(input+offset);
        for(unsigned i=0;i<=n;i++)if(!planes[i].data||planes[i].stride<w)return 0;
        unsigned total=nx*ny*n;
        uint32_t args[]={offset/4,w,w*h/2,0,0,0,0,0};
        if(screen){
            auto& cache=*s->recon;
            ++cache.clock;
            cache.potential+=total;
            const unsigned base=(offset+s->scratchBytes(w,h)+av2::OpenMe::inBytes(w,h)+3u)&~3u;
            auto pool=reinterpret_cast<uint16_t*>(input+base);
            av2::ReconWindow::copy(dst,planes[0],w,h);
            for(unsigned i=0;i<n;i++){
                const unsigned slot=cache.upload(pool,planes[i+1],w,h);
                args[2+i]=base/4+slot*(w*h/2);
            }
        }else if(s->recon){
            auto& cache=*s->recon;
            total=cache.plan(nx,ny,n,map,s->dense);
            if(!total)return flags;
            map+=nx*ny*n;
            const unsigned base=(offset+s->scratchBytes(w,h)+av2::OpenMe::inBytes(w,h)+3u)&~3u;
            auto pool=reinterpret_cast<uint16_t*>(input+base);
            args[3]=(base+av2::ReconWindow::slots*2*w*h)/4;
            args[4]=total;
            std::memcpy(input+4*args[3],cache.jobs.data(),4*total);
            av2::ReconWindow::copy(dst,planes[0],w,h);
            for(unsigned i=0;i<n;i++){
                unsigned slot=cache.upload(pool,planes[1+i],w,h);
                args[5+i]=base/4+slot*args[2];
            }
        }else for(unsigned i=0;i<=n;i++)av2::ReconWindow::copy(dst+i*w*h,planes[i],w,h);
        s->centerPack.add(start);
        auto cmd=g.cb;
        g.device->resetCommandPool(*g.commands);
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::Center);
        const auto point=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(point,*s->centerPipe);
        cmd.bindDescriptorSets(point,*g.layout,0,1,&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
        if(phases>1){
            const unsigned row=std::min(total,32768u);
            cmd.dispatch(row,(total+row-1)/row,1);
        }else cmd.dispatch(nx,ny,n);
        g.finish();
        std::memcpy(map,g.output.ptr,8*total*phases);
        s->centerRefs+=n;
        s->centerTiles+=total;
        s->centerExec.add(start);
        return flags;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_center_used(void* opaque,unsigned errors,unsigned pixels){
    auto s=static_cast<Session*>(opaque);
    ++s->centerUsed;
    s->centerPixels+=pixels;
    if(s->mode==59||s->mode==61){++s->checks;s->errors+=errors;s->centerErrors+=errors;}
}
void vkcf_half_used(void* opaque,unsigned taps,unsigned phase,unsigned errors,unsigned pixels){
    auto s=static_cast<Session*>(opaque);
    if(taps==4)++s->halfFour;else ++s->halfEight;
    if(phase>=5)++s->halfDiag;
    s->halfPixels+=pixels;
    if(s->mode==61){++s->checks;s->errors+=errors;s->halfErrors+=errors;}
}
int vkcf_dlf_pool(void* opaque){
    return vkcf_planes_enabled(opaque)&&static_cast<Session*>(opaque)->directCdef==2;
}
void vkcf_dlf_slot(void* opaque,uint64_t bytes,int reused){
    if(!vkcf_dlf_pool(opaque))return;
    auto s=static_cast<Session*>(opaque);
    if(reused){++s->dlfReused;s->dlfRepeatBytes+=bytes;}
    else{++s->dlfCreated;s->dlfInitialBytes+=bytes;}
}
int vkcf_planes_enabled(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&s->trimPlanes&&(s->mode==69||s->mode==71);
}
void vkcf_planes_saved(void* opaque,unsigned stage,uint64_t allocated,uint64_t copied){
    if(!vkcf_planes_enabled(opaque)||stage>1)return;
    auto s=static_cast<Session*>(opaque);
    ++s->planePairs[stage];s->planeAllocated[stage]+=allocated;s->planeCopied[stage]+=copied;
}
int vkcf_tip_bypass(void* opaque){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->tipMode!=4||(s->mode!=69&&s->mode!=71)||s->failures)return 0;
    ++s->tipBypassed;
    return 1;
}
// A conservative encoder-side estimate. None of the four trial filters
// replaces the AV2 decoder's normative restoration filter.
int vkcf_lr_probe(void* opaque,const uint16_t* rec,unsigned rs,const uint16_t* src,unsigned ss,
                  unsigned w,unsigned h){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->lrMode||(s->mode!=69&&s->mode!=71)||!rec||!src||s->failures||
       !w||!h||w>4096||h>2160||(w&1)||rs<w||ss<w)return 0;
    const unsigned nx=(w+15)/16,ny=(h+15)/16;
    if(size_t(nx)*ny*16>av2::Gdf::outBytes||size_t(w)*h*4>av2::Gdf::inBytes)return 0;
    const auto start=vkcf_me_clock();
    try{
        std::lock_guard<av2::FieldMutex> guard(s->fieldLock);
        if(!s->field||s->field->w!=w||s->field->h!=h||s->failures)return 0;
        auto& g=s->field->engine;
        if(!s->lrPipe){
            static const uint32_t code[]=
#include "av2_lr.inc"
            ;
            s->lrPipe=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        const unsigned offset=2*s->field->plane/4;
        auto dest=reinterpret_cast<uint16_t*>(static_cast<uint32_t*>(g.input.ptr)+offset);
        for(unsigned y=0;y<h;y++){
            std::memcpy(dest+y*w,rec+size_t(y)*rs,w*2);
            std::memcpy(dest+w*h+y*w,src+size_t(y)*ss,w*2);
        }
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        auto cp=vk::PipelineBindPoint::eCompute;
        g.startTiming(compute::Search::Restoration);
        cmd.bindPipeline(cp,*s->lrPipe);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        const uint32_t args[]={offset,w,h};
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
        cmd.dispatch(nx,ny,1);
        g.finish();
        auto costs=static_cast<const uint32_t*>(g.output.ptr);
        const bool audit=!(s->lrMode&1u);
        uint64_t totals[4]={},local=0,wrong=0;
        for(unsigned i=0;i<nx*ny;i++){
            const uint32_t* score=costs+i*4;
            for(unsigned j=0;j<4;j++){
                if(score[j]>256u*1023*1023){s->failed(__func__,__LINE__);return 0;}
                totals[j]+=score[j];
            }
            local+=*std::min_element(score,score+4);
            if(audit){
                unsigned cpu[4]={};
                const unsigned x0=i%nx*16,y0=i/nx*16;
                for(unsigned y=y0;y<std::min(y0+16,h);y++)for(unsigned x=x0;x<std::min(x0+16,w);x++){
                    const auto pos=size_t(y)*rs+x;
                    const int a=rec[pos],b=src[size_t(y)*ss+x];
                    auto delta=[&](size_t p){return std::clamp(int(rec[p])-a,-16,16);};
                    int d=delta(pos-(x!=0))+delta(pos+(x+1<w))+
                          delta(pos-(y?rs:0))+delta(pos+(y+1<h?rs:0));
                    int u=(d+(d<0?-8:8))/16,v=(d+(d<0?-4:4))/8;
                    int pred[]={a,a+u,a+v,a-u};
                    for(unsigned j=0;j<4;j++){
                        int e=std::clamp(pred[j],0,1023)-b;
                        cpu[j]+=e*e;
                    }
                }
                wrong+=!std::equal(cpu,cpu+4,score);
            }
        }
        const uint64_t base=totals[0],gain=base-*std::min_element(totals,totals+4);
        const bool rapid=s->lrMode>=3;
        const bool skip=gain*1000<=base*(rapid?25:8)&&(base-local)*1000<=base*(rapid?100:40);
        s->lrSse+=base;s->lrGain+=gain;s->lrLocalGain+=base-local;
        s->lrTiles+=nx*ny;s->lrExec.add(start);
        if(audit){s->lrChecked+=nx*ny;s->lrWrong+=wrong;s->checks+=nx*ny;s->errors+=wrong;}
        if(!skip||wrong)return 1;
        ++s->lrProposed;
        if(audit)return 2;
        ++s->lrSkipped;
        return 3;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_lr_decision(void* opaque,int result,unsigned used){
    auto s=static_cast<Session*>(opaque);
    if(!s||!result||result==3)return;
    ++s->lrFull;
    if(used){++s->lrSelected;if(result==2)++s->lrDisagree;}
}
unsigned vkcf_tip_workers(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&s->rowPool?s->rowPool->size():0;
}
int vkcf_tip_rows_audit(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&s->rowAudit;
}
void vkcf_tip_rows(void* opaque,unsigned rows,VkcfTipRow fn,void* job){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->rowPool||!rows||!fn)return;
    const auto start=vkcf_me_clock();
    s->rowPool->dispatch(rows,fn,job);
    s->rowCount+=rows;
    s->rowTime.add(start);
}
void vkcf_tip_rows_check(void* opaque,uint64_t samples,unsigned bad){
    auto s=static_cast<Session*>(opaque);
    if(s){s->rowSamples+=samples;s->rowFailures+=bad;s->checks+=samples;s->errors+=bad;}
}
int vkcf_tip_enabled(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&s->tipMode&&s->tipMode!=4&&(s->mode==69||s->mode==71)&&!s->failures;
}
int vkcf_tip_probe(void* opaque,unsigned w,unsigned h,const uint16_t* src,unsigned ss,
                   const uint16_t* a,unsigned as,const uint16_t* b,unsigned bs,
                   const uint32_t* mv,unsigned bidir){
    return vkcf_tip_map(opaque,w,h,src,ss,a,as,b,bs,mv,bidir,nullptr,0,0);
}
void vkcf_recon_used(void* opaque,unsigned kind){
    auto s=static_cast<Session*>(opaque);
    if(s&&kind<5)++s->reconUsed[kind];
}
unsigned vkcf_rd_distortion(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&(s->mode==69||s->mode==71)&&!s->failures?s->rdMode:0u;
}
void vkcf_rd_record(void* opaque,unsigned flags,unsigned pixels,unsigned checked,unsigned differences){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->rdMode)return;
    if(flags&1u)++s->rdGpu;
    if(flags&2u)++s->rdEmpty;
    if(flags&4u)++s->rdIntra;
    s->rdPixels+=pixels;
    if(checked){s->rdChecks+=checked;s->checks+=checked;}
    if(differences){s->rdErrors+=differences;s->errors+=differences;}
}
unsigned vkcf_tpl_mode(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&(s->mode==69||s->mode==71)&&!s->failures?s->tplMode:0u;
}
void vkcf_tpl_sad_count(void* opaque,unsigned scores,unsigned different,unsigned winners){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->tplMode<5)return;
    s->tplSad+=scores;s->tplWinners+=winners;
    if(!(s->tplMode&1u))s->checks+=scores;
    if(different){s->tplSadWrong+=different;s->errors+=different;}
}
void vkcf_tpl_count(void* opaque,unsigned consumed,unsigned different,unsigned native){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->tplMode)return;
    s->tplUsed+=consumed;s->tplNative+=native;
    if(!(s->tplMode&1u)){s->tplChecked+=consumed;s->checks+=consumed;}
    if(different){s->tplWrong+=different;s->errors+=different;}
}
// One immutable source plus as many active reference planes as fit in
// the existing scratch range. Never alias the PA reference cache.
static unsigned tplSearch(bool wide,void* opaque,unsigned w,unsigned h,const VkcfTplPlane* planes,
                         unsigned refs,const uint32_t* vectors,VkcfTplScore* scores){
    auto s=static_cast<Session*>(opaque);
    if(!vkcf_tpl_mode(s)||!planes||!vectors||!scores||!w||!h||w>8192||h>8192||
       ((w|h)&15u)||!refs||refs>7||!planes[0].pixels||planes[0].stride<w)return 0;
    static_assert(sizeof(VkcfTplScore)==8);
    const unsigned pixels=w*h,cells=pixels/256,words=pixels/2;
    const unsigned space=s->scratchBytes(w,h)/4;
    if(space<2*words+cells)return 0;
    const unsigned capacity=(space-words)/(words+cells);
    const auto begin=vkcf_me_clock();
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(!s->field||s->field->w!=w||s->field->h!=h||s->failures)return 0;
        auto& g=s->field->engine;
        if(!s->open)return 0;
        if(wide&&s->tplMode<7)return 0;
        auto& pipe=wide?s->tplWidePipe:s->tplPipe;
        if(!pipe&&wide){
            static const uint32_t wideCode[]=
#include "av2_tpl32.inc"
            ;
            pipe=compute::kernel(*g.device,*g.layout,wideCode,sizeof(wideCode));
        }
        if(!pipe){
            static const uint32_t code[]=
#include "av2_tpl.inc"
            ;
            static const uint32_t finalCode[]=
#include "av2_tpl_final.inc"
            ;
            s->tplPipe=s->tplMode>=5?compute::kernel(*g.device,*g.layout,finalCode,sizeof(finalCode)):
                                    compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        const unsigned offset=2*s->field->plane/4;
        auto dst=static_cast<uint32_t*>(g.input.ptr);
        auto copy=[&](unsigned pos,const VkcfTplPlane& v){
            for(unsigned y=0;y<h;y++)
                std::memcpy(dst+pos+y*(w/2),v.pixels+size_t(y)*v.stride,w*2);
        };
        unsigned active[7]{},n=0;
        for(unsigned r=0;r<refs;r++)
            if(planes[1+r].pixels&&planes[1+r].stride>=w)active[n++]=r;
        if(!n)return 0;
        const bool useCache=s->tplMode>=3&&g.residentSlots>=2&&g.residentSlots<=s->tplCache.size();
        const unsigned perBatch=useCache?g.residentSlots-1:capacity;
        // A batch pins each upload through its fence. A PA object can
        // be recycled for a later POC even with the same pointer and pitch.
        uint64_t copied=0,hits=0;
        auto stage=[&](const VkcfTplPlane& v,unsigned fallback,uint64_t epoch){
            if(!useCache){copy(fallback,v);++copied;return fallback;}
            unsigned victim=g.residentSlots;
            for(unsigned i=0;i<g.residentSlots;i++){
                auto& e=s->tplCache[i];
                if(e.stamp&&e.v.pixels==v.pixels&&e.v.stride==v.stride&&e.v.poc==v.poc&&e.v.view==v.view){
                    e.stamp=epoch;++hits;
                    return g.residentBase/4+i*words;
                }
                if(e.stamp!=epoch&&(victim==g.residentSlots||e.stamp<s->tplCache[victim].stamp))victim=i;
            }
            if(victim>=g.residentSlots)throw std::logic_error("TPL slot exhaustion");
            const unsigned pos=g.residentBase/4+victim*words;
            copy(pos,v);++copied;
            s->tplCache[victim]={v,epoch};
            return pos;
        };
        if(!useCache){copy(offset,planes[0]);++copied;}
        for(unsigned batch=0;batch<n;batch+=perBatch){
            const unsigned count=std::min(n-batch,perBatch);
            const uint64_t epoch=++s->tplEpoch;
            const unsigned src=useCache?stage(planes[0],offset,epoch):offset;
            if(size_t(count)*cells*sizeof(*scores)>av2::OpenMe::outBytes(w,h))return 0;
            g.device->resetCommandPool(*g.commands);
            auto cmd=g.cb;
            cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
            const auto cp=vk::PipelineBindPoint::eCompute;
            g.startTiming(compute::Search::Tpl);
            cmd.bindPipeline(cp,*pipe);
            cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
            for(unsigned k=0;k<count;k++){
                const unsigned r=active[batch+k],base=offset+words+k*(words+cells);
                const unsigned ref=stage(planes[1+r],base,epoch);
                const unsigned vec=useCache?offset+k*cells:base+words;
                std::memcpy(dst+vec,vectors+r*cells,cells*4);
                const unsigned args[]={src,ref,vec,w,h,k*cells};
                cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
                cmd.dispatch(w/16,h/16,1);
            }
            g.finish();
            ++s->tplSubmits;
            const auto out=static_cast<const VkcfTplScore*>(g.output.ptr);
            for(unsigned k=0;k<count;k++)
                std::memcpy(scores+active[batch+k]*cells,out+k*cells,cells*sizeof(*scores));
        }
        s->tplRefs+=n;
        s->tplHits+=hits;s->tplCopies+=copied;
        s->tplUploaded+=(copied*words+uint64_t(n)*cells)*4;
        s->tplExec.add(begin);
        return s->tplMode;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
unsigned vkcf_tpl_search(void* s,unsigned w,unsigned h,const VkcfTplPlane* planes,
                         unsigned refs,const uint32_t* vectors,VkcfTplScore* scores){
    return tplSearch(false,s,w,h,planes,refs,vectors,scores);
}
unsigned vkcf_tpl_search32(void* s,unsigned w,unsigned h,const VkcfTplPlane* planes,
                           unsigned refs,const uint32_t* vectors,VkcfTplScore* scores){
    return tplSearch(true,s,w,h,planes,refs,vectors,scores);
}
void vkcf_tpl_wide_count(void* opaque,unsigned starts,unsigned costs){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->tplMode<7)return;
    s->tplWide+=starts;s->tplWideSad+=costs;
}
unsigned vkcf_rmv_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&vkcf_tip_moments(s)?s->rmvMode:0u;
}
void vkcf_rmv_record(void* opaque,const VkcfRmvView* v){
    auto s=static_cast<Session*>(opaque);
    if(!s||!v||(!v->queries&&!v->probes))return;
    if(v->probes)s->rmvProbes+=v->probes;
    if(v->centres)s->rmvCentres+=v->centres;
    if(v->forced)s->rmvForced+=v->forced;
    if(v->queries)s->rmvQueries+=v->queries;
    if(v->aligned)s->rmvAligned+=v->aligned;
    if(v->pairs)s->rmvPairs+=v->pairs;
    if(v->matched)s->rmvMatches+=v->matched;
    if(v->reversed)s->rmvReversed+=v->reversed;
    if(!(v->mode&1u)&&(v->matched||v->centres))s->checks+=v->matched+v->centres;
    if(v->errors){s->rmvErrors+=v->errors;s->errors+=v->errors;}
}
unsigned vkcf_tip_moments(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return vkcf_tip_enabled(s)&&(s->reconMode&1u)&&s->tipMode!=2?s->momentsMode:0;
}
int vkcf_tip_map(void* opaque,unsigned w,unsigned h,const uint16_t* src,unsigned ss,
                 const uint16_t* a,unsigned as,const uint16_t* b,unsigned bs,
                 const uint32_t* mv,unsigned bidir,uint32_t* map,unsigned pitch,unsigned rows){
    return vkcf_tip_extended(opaque,w,h,src,ss,a,as,b,bs,mv,bidir,map,pitch,rows,map?1+(w/16)*(h/16):0);
}
int vkcf_tip_extended(void* opaque,unsigned w,unsigned h,const uint16_t* src,unsigned ss,
                      const uint16_t* a,unsigned as,const uint16_t* b,unsigned bs,
                      const uint32_t* mv,unsigned bidir,uint32_t* map,unsigned pitch,unsigned rows,unsigned words){
    return vkcf_tip_predict(opaque,w,h,src,ss,a,as,b,bs,mv,bidir,map,pitch,rows,words,nullptr);
}
unsigned vkcf_tip8_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return vkcf_tip_enabled(opaque)&&s->rowPool?s->tip8Mode:0;
}
void vkcf_tip8_record(void* opaque,const VkcfTip8* t){
    auto s=static_cast<Session*>(opaque);
    if(!s||!t||!t->queries)return;
    s->tip8Queries+=t->queries;s->tip8Eligible+=t->eligible;s->tip8Early+=t->early;s->tip8Moving+=t->moving;
    s->tip8Fractional+=t->fractional;s->tip8Edges+=t->off_grid;s->tip8Changed+=t->changed;
    if(t->mode==2)s->checks+=t->eligible;
    if(t->errors){s->tip8Errors+=t->errors;s->errors+=t->errors;}
}
int vkcf_tip_predict(void* opaque,unsigned w,unsigned h,const uint16_t* src,unsigned ss,
                     const uint16_t* a,unsigned as,const uint16_t* b,unsigned bs,
                     const uint32_t* mv,unsigned bidir,uint32_t* map,unsigned pitch,unsigned rows,unsigned words,VkcfTip8* t){
    if(t)t->mode=0;
    if(!vkcf_tip_enabled(opaque)||!src||!a||!b||!mv||!w||!h||((w|h)&7u)||
       w>4096||h>2160||ss<w||as<w||bs<w)return 0;
    auto s=static_cast<Session*>(opaque);
    const auto begin=vkcf_me_clock();
    const unsigned pixels=w*h,blocks=pixels/64;
    if(size_t(pixels)*6+blocks*8>av2::Gdf::inBytes)return 0;
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(!s->field||s->field->w!=w||s->field->h!=h||s->failures)return 0;
        auto& g=s->field->engine;
        if(!s->tipPipe){
            static const uint32_t code[]=
#include "av2_tip.inc"
            ;
            s->tipPipe=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        const unsigned policy=t&&t->result&&t->capacity>=blocks&&t->mv==mv&&bidir?vkcf_tip8_policy(s):0;
        if(policy&&!s->tip8Pipe){
            static const uint32_t code[]=
#include "av2_tip8.inc"
            ;
            s->tip8Pipe=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        if(s->rmvMode&&!s->rmvPipe){
            static const uint32_t code[]=
#include "av2_refinemv.inc"
            ;
            s->rmvPipe=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        const unsigned offset=2*s->field->plane/4, motion=offset+3*pixels/2;
        auto dst=static_cast<uint32_t*>(g.input.ptr);
        auto copy=[&](unsigned pos,const uint16_t* image,unsigned stride){
            for(unsigned y=0;y<h;y++)
                std::memcpy(dst+pos+y*(w/2),image+size_t(y)*stride,w*2);
        };
        copy(offset,src,ss);copy(offset+pixels/2,a,as);copy(offset+pixels,b,bs);
        std::memcpy(dst+motion,mv,blocks*8);
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        const auto cp=vk::PipelineBindPoint::eCompute;
        g.startTiming(compute::Search::Tip);
        cmd.bindPipeline(cp,*s->tipPipe);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        const unsigned transform=s->reconMode>=7?2u:s->reconMode>=5?1u:0u;
        const unsigned cells=blocks/4;
        const unsigned moments=map&&pitch==w/16&&rows==h/16&&w==16*pitch&&h==16*rows&&
            words>=1u+VKCF_MOMENT_WORDS+17u*cells?vkcf_tip_moments(s):0u;
        const unsigned intraGate=moments?s->intraGate():0u;
        const bool gateAudit=intraGate&&!(intraGate&1u);
        unsigned gradeCount[4]={};
        const uint32_t args[]={offset,w,h,motion,transform,moments,intraGate};
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
        cmd.dispatch(w/8,h/8,1);
        // The existing upload already includes both references and the
        // projected vectors. Reserve a disjoint slice after the 16x16 map.
        const unsigned tip8Base=8*blocks+cells;
        if(policy){
            const uint32_t cfg[]={offset+pixels/2,w,h,motion,tip8Base};
            cmd.bindPipeline(cp,*s->tip8Pipe);
            cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(cfg),cfg);
            cmd.dispatch(w/8,h/8,1);
        }
        const bool rmv=moments&&s->rmvMode&&pitch>=3&&rows>=3&&words>=VKCF_RMV_INDEX(cells)-cells;
        if(rmv){
            const uint32_t cfg[]={offset+pixels/2,w,h,8*blocks,s->rmvMode};
            cmd.bindPipeline(cp,*s->rmvPipe);
            cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(cfg),cfg);
            cmd.dispatch(pitch,rows,1);
        }
        const bool reuse=map&&s->reconMode&&pitch==w/16&&rows==h/16&&words>=cells+1&&
            w==16*pitch&&h==16*rows&&!vkcf_center_enabled(s);
        const bool audit=s->tipMode==2 || (reuse&&!(s->reconMode&1u));
        // Output slices: scores, moments, refined MV, TIP8, packed cells
        // and finally eight words per group. Never overwrite another consumer.
        const unsigned packBase=tip8Base+blocks,groups=(cells+127)/128;
        const bool pack=s->tipPack&&reuse&&!audit&&!intraGate&&
            (packBase+cells+8*groups)*sizeof(uint32_t)<=g.outputCapacity;
        if(pack){
            if(!s->tipPackPipe){
                static const uint32_t code[]=
#include "av2_tip_pack.inc"
                ;
                s->tipPackPipe=compute::kernel(*g.device,*g.layout,code,sizeof(code));
            }
            auto cs=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            cmd.pipelineBarrier(cs,cs,{},1,&dep,0,nullptr,0,nullptr);
            const uint32_t cfg[]={pitch,cells,packBase,((s->reconMode-1)&2u)?2u:1u,transform?63u:7u};
            cmd.bindPipeline(cp,*s->tipPackPipe);
            cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(cfg),cfg);
            cmd.dispatch(groups,1,1);
        }
        g.finish();
        auto scores=static_cast<const uint32_t*>(g.output.ptr);
        unsigned votes=0,clean=0,shortlist=0;
        uint64_t single=0,gain=0,disagree=0,differences=0;
        const bool verifyPack=pack&&s->tipPack==2;
        if(!pack||verifyPack)for(unsigned i=0;i<blocks;i++){
            const auto raw=scores+4*i;
            const unsigned grade=raw[3]>>22;
            if(grade>(intraGate?3u:0u)){s->failed(__func__,__LINE__);return 0;}
            if(intraGate)++gradeCount[grade];
            const unsigned flags=(raw[3]>>16)&63u;
            const unsigned cost[]={raw[0]&65535u,raw[1]&65535u,raw[2]&65535u,raw[3]&65535u};
            if(flags>(transform?63u:7u)){s->failed(__func__,__LINE__);return 0;}
            if(reuse){
                const unsigned x=i%(w/8),y=i/(w/8);
                const bool predicted=flags&(((s->reconMode-1)&2u)?2u:1u);
                shortlist+=bool(flags&56u);
                votes+=predicted;clean+=bool(flags&4u);
                if(!audit){
                    auto& cell=map[1+(y/2)*pitch+x/2];
                    const unsigned bit=(x&1u)+2*(y&1u);
                    if(!bit)cell=0;
                    const unsigned packed=unsigned(predicted)|((flags&4u)<<2)|
                        ((flags&8u)<<5)|((flags&16u)<<8)|((flags&32u)<<11);
                    cell|=(packed<<bit)|(grade<<(20+2*bit));
                }
            }
            if(*std::max_element(cost,cost+4)>64*1023){s->failed(__func__,__LINE__);return 0;}
            if(audit||gateAudit){
                unsigned cpu[4]={},edges=0,horizontalCost=0,verticalCost=0;
                int samples[3][64];
                for(int dy=0;dy<8;dy++)for(int dx=0;dx<8;dx++){
                    int x=(i%(w/8))*8+dx,y=(i/(w/8))*8+dy;
                    auto predict=[&](unsigned j,const uint16_t* ref,unsigned stride){
                        int xx=x*8+int16_t(mv[2*i+j]),yy=y*8+int16_t(mv[2*i+j]>>16);
                        xx=std::clamp(xx,0,int(w-1)*8);yy=std::clamp(yy,0,int(h-1)*8);
                        int sum=32;
                        for(int v=0;v<2;v++)for(int u=0;u<2;u++){
                            auto row=std::min(h-1,unsigned(yy/8+v));
                            auto col=std::min(w-1,unsigned(xx/8+u));
                            sum+=ref[size_t(row)*stride+col]*(u?xx%8:8-xx%8)*(v?yy%8:8-yy%8);
                        }
                        return sum/64;
                    };
                    int l=predict(0,a,as),r=predict(1,b,bs),sample=src[size_t(y)*ss+x];
                    if(transform){
                        const int u=a[size_t(y)*as+x],v=b[size_t(y)*bs+x];
                        samples[0][dy*8+dx]=sample-u;
                        samples[1][dy*8+dx]=sample-v;
                        samples[2][dy*8+dx]=sample-(u+v+1)/2;
                    }
                    if(gateAudit){
                        const int left=std::max(0,x-dx-1),top=std::max(0,y-dy-1);
                        horizontalCost+=std::abs(sample-int(src[size_t(y)*ss+left]));
                        verticalCost+=std::abs(sample-int(src[size_t(top)*ss+x]));
                    }
                    bool horizontal=(dx&1)==(dy&1);
                    edges+=std::abs(sample-int(src[size_t(y^int(!horizontal))*ss+(x^int(horizontal))]));
                    cpu[0]+=std::abs(sample-l);cpu[1]+=std::abs(sample-r);
                    cpu[2]+=std::abs(sample-(l+r+1)/2);cpu[3]+=std::abs(l-r);
                }
                unsigned best=std::min(cpu[0],cpu[1]),saved=best-std::min(best,cpu[2]);
                edges=std::min(1024u,edges);
                unsigned mask=0;
                if(best<=256+edges/4&&saved<=32&&cpu[3]<=768)mask|=1;
                if(best<=512+edges/2&&saved<=96&&cpu[3]<=1536)mask|=2;
                if(best<=128+edges/8&&saved<=16&&cpu[3]<=384)mask|=4;
                bool incorrect=false;
                if(transform){
                    // Independent four-point row/column transform for auditing.
                    auto walsh=[](int* v,unsigned step){
                        const int a=v[0]+v[step],b=v[0]-v[step];
                        const int c=v[2*step]+v[3*step],d=v[2*step]-v[3*step];
                        v[0]=a+c;v[step]=b+d;v[2*step]=a-c;v[3*step]=b-d;
                    };
                    for(unsigned r=0;r<3;r++){
                        for(unsigned k=0;k<64;k+=4)walsh(samples[r]+k,1);
                        for(unsigned k=0;k<8;k++){
                            walsh(samples[r]+k,8);walsh(samples[r]+32+k,8);
                        }
                        unsigned sum=0;
                        for(int v:samples[r])sum+=std::abs(v);
                        unsigned satd=std::min(65535u,(sum+1)/2);
                        incorrect|=satd!=(raw[r]>>16);
                        if(satd<=(transform==1?360u:720u))mask|=8u<<r;
                    }
                }
                if(gateAudit){
                    const unsigned temporal=std::min(best,cpu[2]);
                    const unsigned spatial=std::min(horizontalCost,verticalCost);
                    const unsigned expected=
                        cpu[3]<=1024&&temporal<=320+edges/4&&temporal*2+64<=spatial?3:
                        cpu[3]<=2048&&temporal<=512+edges/2&&temporal*4+64<=spatial*3?2:
                        cpu[3]<=4096&&temporal<=768+edges&&temporal<=spatial+64?1:0;
                    incorrect|=grade!=expected;
                }
                differences+=incorrect||!std::equal(cpu,cpu+4,cost)||mask!=flags;
            }
            unsigned best=std::min(cost[0],cost[1]);
            single+=best;
            gain+=best-std::min(best,cost[2]);
            disagree+=cost[3];
        }
        if(pack){
            auto packed=scores+packBase;
            uint64_t sum[8]{};
            for(unsigned i=0;i<groups;i++){
                const auto row=packed+cells+i*8;
                for(unsigned k=0;k<8;k++)sum[k]+=row[k];
                if(row[3]!=4*std::min(128u,cells-128*i)||row[7]||row[1]>row[0]||
                   row[0]>row[3]*65472u||row[2]>row[3]*65472u||
                   row[4]>row[3]||row[5]>row[3]||row[6]>row[3]){
                    s->failed(__func__,__LINE__);return 0;
                }
            }
            if(verifyPack){
                s->tipPackVerified+=cells;
                if(single!=sum[0]||gain!=sum[1]||disagree!=sum[2]||votes!=sum[4]||
                   clean!=sum[5]||shortlist!=sum[6]||!std::equal(packed,packed+cells,map+1)){
                    ++s->tipPackErrors;++s->errors;s->failed(__func__,__LINE__);return 0;
                }
            }else{
                single=sum[0];gain=sum[1];disagree=sum[2];
                votes=unsigned(sum[4]);clean=unsigned(sum[5]);shortlist=unsigned(sum[6]);
                std::memcpy(map+1,packed,cells*sizeof(uint32_t));
            }
            ++s->tipPackFrames;s->tipPackCells+=cells;s->tipPackGroups+=groups;
        }
        if(intraGate){
            ++s->gateMaps;s->gateTiles+=blocks;
            for(unsigned i=0;i<4;i++)s->gateLevels[i]+=gradeCount[i];
            if(gateAudit){
                s->gateChecks+=blocks;s->gateErrors+=differences;s->checks+=blocks;s->errors+=differences;
            }
        }
        s->tipExec.add(begin);
        s->tipBlocks+=blocks;s->tipGain+=gain;s->tipSingle+=single;s->tipDelta+=disagree;
        if(bidir)++s->tipBidir;
        if(reuse){
            ++s->reconFrames;s->reconVotes+=votes;s->reconClean+=clean;
            if(transform){s->satdBlocks+=blocks;s->satdVotes+=shortlist;}
            // Publish only after the complete GPU result has passed bounds checks.
            unsigned extra=0;
            if(!audit&&moments){
                static_assert(sizeof(VkcfMomentSource)%sizeof(uint32_t)==0);
                VkcfMomentSource identity{};
                identity.plane[0]=uintptr_t(src);identity.plane[1]=uintptr_t(a);identity.plane[2]=uintptr_t(b);
                identity.stride[0]=ss;identity.stride[1]=as;identity.stride[2]=bs;
                auto target=map+1+cells;
                std::memcpy(target,&identity,sizeof(identity));
                std::memcpy(target+VKCF_MOMENT_WORDS,scores+4*blocks,16*blocks);
                if(rmv){
                    auto ranking=target+VKCF_MOMENT_WORDS+16*cells;
                    std::memcpy(ranking,scores+8*blocks,cells*sizeof(uint32_t));
                    // Tile zero is always invalid. Use its word as a publication marker.
                    if(s->rmvMode>=3){
                        unsigned early=0;
                        for(unsigned i=0;i<cells;i++)early+=(ranking[i]&0xffff0000u)==0x80000000u;
                        s->rmvEarly+=early;
                    }
                    ranking[0]=VKCF_RMV_TAG|s->rmvMode;
                    ++s->rmvMaps;s->rmvTiles+=(pitch-2)*(rows-2);
                }
                ++s->momentMaps;s->momentTiles+=blocks;
                extra=VKCF_MOMENTS_PRESENT|(moments==2?VKCF_MOMENTS_AUDIT:0u);
            }
            if(!audit)map[0]=VKCF_RECON_TAG|(s->reconMode<<2)|extra;
        }
        if(audit){
            s->tipChecks+=blocks;s->tipErrors+=differences;s->checks+=blocks;s->errors+=differences;
        }
        // This is a lossy screening decision, never a substitute decoder.
        // Preserve interpolation when it helps enough blocks in aggregate.
        const bool aggressive=s->tipMode==3;
        const bool skip=disagree==0 || gain*(aggressive?10:24)<=single ||
                        gain*(aggressive?4:12)<=pixels;
        if(skip)++s->tipProposed;
        if(policy){
            ++s->tip8Maps;s->tip8Tiles+=blocks;
            if(s->tipMode==2||!skip){
                std::memcpy(t->result,scores+tip8Base,blocks*4);
                t->ref[0]=a;t->ref[1]=b;t->stride[0]=as;t->stride[1]=bs;
                t->w=w;t->h=h;t->mode=policy;
            }
        }
        if(s->tipMode==2||!skip)return 0;
        ++s->tipSkipped;
        return 1;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
int vkcf_joint(void* opaque,unsigned blocks,unsigned stride,const uint64_t* y,const uint64_t* uv,
               const int* yi,const int* ui,const int* sizes,VkcfJoint* out){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->jointMode||!s->combinedCdef()||s->mode<52||s->failures||
       !blocks||blocks>4096||!stride||!y||!uv||!yi||!ui||!sizes||!out||
       sizes[0]<=0||sizes[0]>32||sizes[1]<=0||sizes[1]>32)return 0;
    if(s->cdefIsolation()&2u){++s->nativeJointQueries;return 0;}
    const unsigned ny=sizes[0],nu=sizes[1];
    const auto t=vkcf_me_clock();
    try{
        // Keep the packed columns contiguous for coalesced reads. If the
        // combined per-block error could overflow a uint, use SVT instead.
        std::vector<uint32_t> columns((ny+nu)*blocks);
        uint64_t maxY=0,maxUv=0;
        for(unsigned col=0;col<ny+nu;col++){
            unsigned id=col<ny?yi[col]:ui[col-ny];
            if(id>=stride)return 0;
            auto src=(col<ny?y:uv)+id;
            auto& maxCost=col<ny?maxY:maxUv;
            for(unsigned row=0;row<blocks;row++){
                const auto value=src[size_t(stride)*row];
                if(value>UINT32_MAX)return 0;
                maxCost=std::max(maxCost,value);
                columns[col*blocks+row]=uint32_t(value);
            }
        }
        if(maxY+maxUv>UINT32_MAX)return 0;
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(!s->field||s->failures)return 0;
        // Combined modes reserve at least Gdf::inBytes/Gdf::outBytes.
        static_assert(av2::Gdf::inBytes>=72*4096*4&&av2::Gdf::outBytes>=av2::Joint::outputBytes);
        auto& g=s->field->engine;
        const unsigned offset=2*s->field->plane/4;
        const auto rounds=av2::Joint::run(g,s->jointPipe,offset,columns.data(),blocks,ny,nu);
        s->jointRounds+=rounds;
        s->jointEvaluations+=rounds*ny*nu;
        auto result=static_cast<const uint32_t*>(g.output.ptr);
        for(unsigned k=0;k<8;k++,result+=10){
            out->costs[k]=(uint64_t(result[9])<<32)|result[8];
            if(out->costs[k]>(maxY+maxUv)*blocks){s->failed(__func__,__LINE__);return 0;}
            for(unsigned i=0;i<=k;i++){
                if(result[i]>=ny*nu){s->failed(__func__,__LINE__);return 0;}
                out->y[k][i]=yi[result[i]/nu];
                out->uv[k][i]=ui[result[i]%nu];
            }
        }
        s->jointExec.add(t);
        if(ny*nu>128)s->jointWide.add(t);
        s->jointBlocks+=blocks;
        s->jointPairs+=ny*nu;
        return s->jointMode;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_joint_compare(void* opaque,unsigned error){
    auto s=static_cast<Session*>(opaque);
    ++s->jointChecks;++s->checks;
    if(error){++s->jointErrors;++s->errors;}
}
int vkcf_cdef_enabled(void* opaque){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->mode<44||s->mode>71)return 0;
    if(s->cdefIsolation()&1u){++s->nativeMapQueries;return 0;}
    return s->mode>=50?3:s->mode>=47?2:1;
}
int vkcf_cdef_direct(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s && s->directCdef && (s->mode==69||s->mode==71);
}
void vkcf_cdef_saved(void* opaque,unsigned w,unsigned h,int phase){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    if(!phase){++s->viewFallback;return;}
    if(phase==1)++s->viewFrames;else ++s->viewApply;
    s->viewBytes+=(phase==1?6ull:3ull)*w*h;
}
unsigned vkcf_cdef_dispatch(void* opaque,const uint16_t* src,unsigned stride,unsigned w,unsigned h,uint32_t* map,
                            const uint16_t* original,unsigned candidates,int damping,const VkcfCdefUv* uv){
    auto s=static_cast<Session*>(opaque);
    if(!vkcf_cdef_enabled(s)||!map||!src||!w||!h||((w|h)&7)||stride<w||w>8192||h>8192)return 0;
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(s->failures)return 0;
        const unsigned blocks=w*h/64;
        const bool trialMode=s->mode>=47;
        const bool trial=trialMode&&original;
        const unsigned mask=candidates?(candidates&1023u):1023u;
        const bool uvMode=s->mode>=50;
        const bool chroma=uvMode&&trial&&uv&&uv->u&&uv->v&&uv->u_src&&uv->v_src;
        const unsigned ys=chroma&&uv->source_stride?uv->source_stride:stride;
        const unsigned cs=chroma&&uv->uv_stride?uv->uv_stride:stride/2;
        const unsigned os=chroma&&uv->uv_source_stride?uv->uv_source_stride:stride/2;
        if(ys<w || (chroma&&(cs<w/2||os<w/2)))return 0;
        // Always include the unfiltered cost for chroma-lossless blocks.
        const unsigned uvMask=chroma&&uv->mask?(uv->mask&1023u)|1u:1023u;
        if(s->combinedCdef()){
            if(!s->field||w>s->field->w||h>s->field->h||(chroma?6u:trial?4u:2u)*w*h>s->scratchBytes(s->field->w,s->field->h))return 0;
        }else if(!s->field||w!=s->field->w||h!=s->field->h){
            const auto t=vkcf_me_clock();
            s->centerPipe.reset();s->cdefMap.reset();s->jointPipe.reset();s->tipPipe.reset();s->tipPackPipe.reset();s->tip8Pipe.reset();s->rmvPipe.reset();s->lrPipe.reset();s->tplPipe.reset();s->tplWidePipe.reset();
            s->field=std::make_unique<av2::Field>(w,h,(uvMode?6:trialMode?4:2)*w*h,(uvMode?124:trialMode?44:4)*blocks,false,0,s->diagnostic);
            char enable[2]{};
            if(GetEnvironmentVariableA("VKCF_AV2_TIMELINE",enable,2)==1&&enable[0]=='1')
                s->field->engine.enableTiming();
            s->traceField();
            s->setup+=vkcf_me_clock()-t;
        }
        auto& g=s->field->engine;
        if(!s->cdefMap){
            const unsigned bytes=(s->field->w/8)*(s->field->h/8)*(uvMode?124u:trialMode?44u:4u);
            const unsigned available=(uvMode?6u:trialMode?4u:2u)*s->field->w*s->field->h;
            s->cdefMap=std::make_unique<av2::CdefMap>(g,bytes,s->cdefStage?available:0u,s->cdefCompact);
            s->cdefMap->streamed=s->cdefTransfer==2;
        }
        const auto t=vkcf_me_clock();
        const unsigned offset=s->cdefStage?0u:2*s->field->plane;
        auto dst=s->cdefMap->source(g,offset,(chroma?6u:trial?4u:2u)*w*h);
        if(trial){
            if(w==ys)std::memcpy(dst+w*h,original,2*w*h);
            else for(unsigned y=0;y<h;y++)std::memcpy(dst+w*h+y*w,original+size_t(y)*ys,2*w);
        }
        if(chroma){
            const uint16_t* planes[]={uv->u,uv->u_src,uv->v,uv->v_src};
            auto pos=dst+2*w*h;
            for(unsigned i=0;i<4;++i){
                const auto plane=planes[i];
                const unsigned pitch=i%2?os:cs;
                if(w/2==pitch)std::memcpy(pos,plane,w*h/2);
                else for(unsigned y=0;y<h/2;y++)std::memcpy(pos+y*w/2,plane+size_t(y)*pitch,w);
                pos+=w*h/4;
            }
        }
        if(w==stride)std::memcpy(dst,src,2*w*h);
        else for(unsigned y=0;y<h;y++)std::memcpy(dst+y*w,src+y*stride,2*w);
        s->cdefMap->run(g,offset,w,h,s->cdefBand,trial,chroma,mask,uvMask,damping,s->cdefFused);
        std::memcpy(map,s->cdefMap->result(g),s->cdefMap->resultBytes);
        if(chroma)for(unsigned i=0;i<10;i++)if(uvMask&(1u<<i))s->chromaTrials+=2*blocks;
        if(trial)for(unsigned i=0;i<10;i++)if(mask&(1u<<i))s->lumaTrials+=blocks;
        s->cdefExec.add(t);
        s->cdefBlocks+=blocks;
        return (s->auditCdef()?2:1)|(trial?4:0)|(chroma?8:0)|
               (s->cdefMap->columnsY<<8)|(s->cdefMap->columnsUV<<16);
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_cdef_cost(void* opaque,unsigned plane,unsigned errors){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    if(plane)++s->chromaUsed;else ++s->lumaUsed;
    if(s->auditCdef()){
        ++s->checks;s->errors+=errors;
        if(plane)s->chromaErrors+=errors;else s->lumaErrors+=errors;
    }
}
void vkcf_cdef_used(void* opaque,unsigned n,unsigned errors){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    s->cdefUsed+=n;
    if(s->auditCdef()){s->checks+=n;s->errors+=errors;s->cdefErrors+=errors;}
}
void vkcf_key_angles(void* opaque,const VkcfMePlane* src,unsigned w,unsigned h,uint32_t* map,unsigned cells){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->keyAngle()||s->failures||!map||!src||!src->data||src->stride<w||
       w<64||h<64||w>8192||h>8192||w%4||cells!=((w+15)/16)*((h+15)/16))return;
    const unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
    if(cells<=14*tiles+1)return;
    map[14*tiles]=0;
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(!s->field||s->field->w!=w||s->field->h!=h||s->failures)return;
        s->prepareOpen();
        auto t=vkcf_me_clock();
        auto& g=s->field->engine;
        auto votes=map+13*tiles;
        s->open->keyAngles(g,2*s->field->plane+s->scratchBytes(w,h),*src,w,h,votes);
        s->keyNs+=vkcf_me_clock()-t;
        ++s->keyFrames;s->keyTiles+=tiles;s->keyBytes+=uint64_t(w)*h;
        if(!(s->keyAngle()&1u)){
            unsigned bad=0;
            for(unsigned y=0;y<ny;++y)for(unsigned x=0;x<nx;++x)for(unsigned q=0;q<4;++q){
                const unsigned expected=x<w/64&&y<h/64?av2::OpenMe::spatialVote(*src,x,y,q):0;
                bad+=((votes[y*nx+x]>>(q*8))&255u)!=(expected<<4);
            }
            s->keyChecked+=4*tiles;s->checks+=4*tiles;s->keyErrors+=bad;s->errors+=bad;
            if(bad)return;
        }
        map[14*tiles]=VKCF_KEY_ANGLE_TAG^s->keyAngle();
    }catch(...){s->failed(__func__,__LINE__);}
}
int vkcf_av2_open_enabled(void* opaque){
    const auto* s=static_cast<const Session*>(opaque);
    return s&&s->route>=20&&s->route<=27&&!s->failures;
}
void vkcf_av2_open_prepare(void* opaque,const void* key,const VkcfMePlane* planes,
                           unsigned n,unsigned w,unsigned h,uint32_t* map,unsigned capacity,unsigned* level){
    vkcf_av2_open_prepare_dip(opaque,key,planes,n,w,h,map,capacity,level,nullptr);
}
void vkcf_av2_open_prepare_dip(void* opaque,const void* key,const VkcfMePlane* planes,
                              unsigned n,unsigned w,unsigned h,uint32_t* map,unsigned capacity,unsigned* level,
                              const void* matrix){
    vkcf_av2_open_prepare_layer(opaque,key,planes,n,w,h,map,capacity,level,matrix,~0u);
}
void vkcf_av2_open_prepare_layer(void* opaque,const void* key,const VkcfMePlane* planes,
                                unsigned n,unsigned w,unsigned h,uint32_t* map,unsigned capacity,unsigned* level,
                                const void* matrix,unsigned temporalLayer){
    auto s=static_cast<Session*>(opaque);
    if(!vkcf_av2_open_enabled(s)||!n||n>av2::OpenMe::maxRefs||w%4||w<64||h<64)return;
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(!s->field||s->field->w!=w||s->field->h!=h||s->failures)return;
        s->prepareOpen();
        auto t=vkcf_me_clock();
        auto& g=s->field->engine;
        auto table=std::make_unique<av2::MotionTable>(w,h,n);
        uint64_t checks=s->open->verified,diff=s->open->differences;
        const unsigned cells=((w+15)/16)*((h+15)/16);
        const unsigned tree=s->route==20||s->route==23?1:s->route==24?2:s->route>=25?3:0;
        if(tree&&(!map||!level||capacity<2*cells))throw std::invalid_argument("AV2 ME tree capacity");
        auto prior=s->open->treeChecks,errors=s->open->treeErrors;
        auto pairChecks=s->open->compoundChecked,pairErrors=s->open->compoundErrors;
        auto dirChecks=s->open->dirChecks,dirErrors=s->open->dirErrors;
        auto anchors=s->open->anchorChecks,anchorErrors=s->open->anchorErrors;
        auto probes=s->open->probeChecks,probeErrors=s->open->probeErrors;
        uint32_t* dipVotes=s->dip()&&matrix&&tree==3&&map&&capacity>=VKCF_DIP_WORDS(cells)?
            map+VKCF_DIP_START(cells)+1:nullptr;
        if(dipVotes)dipVotes[-1]=0;
        const unsigned rays=temporalLayer==0&&cells>15*((w+63)/64)*((h+63)/64)?s->rays():0;
        if(rays&&(!map||capacity<VKCF_RAY_WORDS((w+15)/16,(h+15)/16)))throw std::length_error("AV2 rays");
        const bool roots=s->rootPolicy()&&cells>15*((w+63)/64)*((h+63)/64)+((w+127)/128)*((h+127)/128);
        // On the base temporal layer use the square tree directly,
        // without evaluating pairs or submitting another command.
        const unsigned rootMap=roots?(s->rootPolicy()>=27&&!temporalLayer?5u:s->rootPolicy()):0u;
        auto* rv=rays?map+VKCF_DIP_START(cells)+1:nullptr;
        if(rv)rv[-1]=0;
        s->open->run(g,2*s->field->plane+s->scratchBytes(w,h),*table,planes,w,h,s->route==20||s->route==27,
                     tree,tree?map+cells:nullptr,((s->mode>=31&&s->mode<=36)||s->mode>=39)?map:nullptr,s->mode>=34&&s->mode<=36,s->mode>=39,
                     s->mode==41||s->mode>=56,s->mode>=69?10u:s->mode==68?9u:s->mode>=65?8u:0u,
                     s->mode==69||s->mode==71?s->localMode:0u,
                     (s->mode==69||s->mode==71)&&(s->localMode&1u)?s->budgetMode:0u,s->mosaic()||s->plan()||s->split(),s->fit(),s->split()!=0,s->coherenceMode(),s->rank(),s->tx(),dipVotes,matrix,s->contest(),s->angle(),s->early(),s->stopPolicy(),s->seedPolicy(),s->finishKernel(),
                     temporalLayer==0 && s->fan(),s->quota()!=0,s->phasePolicy()>=7,s->margin()!=0,temporalLayer>0 && s->scout(),rays,rv,rootMap);
        if(rv){
            ++s->rayFrames;
            const unsigned cols=(w+31)/32,rows=(h+31)/32;
            s->rayGroups+=cols*rows;
            if(!(rays&1u)){
                unsigned bad=0;
                for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<cols;x++){
                    const auto* entry=rv+2*(y*cols+x);
                    auto mask=av2::OpenMe::rayMask(planes[0],w,h,x,y,rays);
                    bad+=entry[0]!=(mask&0xfffffffu)||entry[1]!=(mask>>28);
                }
                s->rayChecked+=cols*rows;s->checks+=cols*rows;s->rayErrors+=bad;s->errors+=bad;
                if(bad)throw std::runtime_error("AV2 ray mismatch");
            }
            rv[-1]=VKCF_RAY_TAG|rays;
        }
        if(dipVotes){
            const unsigned count=av2::Dip::words(w,h);
            ++s->dipFrames;s->dipBlocks+=count;
            if(!(s->dip()&1u)){
                unsigned bad=s->open->dip->verify(planes[0],w,h,dipVotes);
                s->dipVerified+=count;s->dipErrors+=bad;s->checks+=count;s->errors+=bad;
            }
            dipVotes[-1]=VKCF_DIP_TAG|s->dip();
        }
        if(s->contest()){
            const unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
            if(cells>14*tiles){
                ++s->contestFrames;s->contestTiles+=tiles;
                if(roots){
                    const unsigned sx=(w+127)/128,sy=(h+127)/128;
                    s->seedRoots+=sx*sy;
                    if(!(s->rootPolicy()&1u)){
                        unsigned bad=0;
                        for(unsigned y=0;y<sy;y++)for(unsigned x=0;x<sx;x++)
                            bad+=map[15*tiles+y*sx+x]!=av2::OpenMe::seedTree(*table,planes,w,h,x,y,false,true,
                                rootMap<=6?0u:(rootMap-5u)/2u);
                        s->seedChecked+=sx*sy;s->checks+=sx*sy;s->seedErrors+=bad;s->errors+=bad;
                        if(bad)throw std::runtime_error("AV2 root mismatch");
                    }
                }
                if(s->seedPolicy()){
                    const unsigned sx=(w+127)/128,sy=(h+127)/128;
                    s->seedRoots+=sx*sy;
                    if(!(s->seedPolicy()&1u)){
                        unsigned bad=0;
                        for(unsigned y=0;y<sy;y++)for(unsigned x=0;x<sx;x++){
                            bad+=map[11*tiles+y*sx+x]!=av2::OpenMe::seedTree(*table,planes,w,h,x,y,s->seedPolicy()>=5);
                        }
                        s->seedChecked+=sx*sy;s->checks+=sx*sy;s->seedErrors+=bad;s->errors+=bad;
                    }
                }
                if(s->finishPolicy()&&!(s->finishPolicy()&1u)){
                    unsigned bad=0;
                    for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                        const unsigned expected=av2::OpenMe::finishMask(table->block(x,y),n,s->finishKernel()>=3);
                        const unsigned diff=map[11*tiles+y*nx+x]^expected;
                        for(unsigned k=0;k<4;k++)bad+=((diff>>(8*k))&255u)!=0;
                    }
                    s->finalChecked+=4*tiles;s->checks+=4*tiles;s->finalErrors+=bad;s->errors+=bad;
                }
                if(s->stopPolicy()&&!(s->stopPolicy()&1u)){
                    unsigned bad=0;
                    if(s->stopPolicy()>=5){
                        for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                            const unsigned expected=av2::OpenMe::translationMask(table->block(x,y),n,s->stopPolicy()>=7,s->stopPolicy()>=9,s->stopPolicy()>=11?s->stopPolicy():0u);
                            const unsigned diff=map[12*tiles+y*nx+x]^expected;
                            for(unsigned k=0;k<4;++k)bad+=((diff>>(8*k))&255u)!=0;
                        }
                    }else for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)for(unsigned q=0;q<4;q++){
                        const unsigned packed=(map[12*tiles+y*nx+x]>>(8*q))&255u;
                        bad+=packed!=av2::OpenMe::stopVote(*table,planes,w,h,x,y,q);
                    }
                    s->stopChecked+=4*tiles;s->checks+=4*tiles;s->stopErrors+=bad;s->errors+=bad;
                }
                if(s->early()&&!(s->early()&1u)){
                    unsigned bad=0;
                    for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                        const auto mask=av2::OpenMe::weakMask(table->block(x,y),n,s->early()>=3);
                        bad+=mask!=map[11*tiles+y*nx+x];
                    }
                    s->earlyChecked+=tiles;s->checks+=tiles;s->earlyErrors+=bad;s->errors+=bad;
                }
                if(s->phasePolicy()>=7){
                    ++s->responseFrames;s->responseTiles+=tiles;
                    if(s->phasePolicy()==8){
                        auto& kernel=*s->open;
                        const auto checked=kernel.responseChecks,bad=kernel.responseErrors;
                        kernel.auditPrecision(*table,planes,map,w,h,true,map+11*tiles);
                        s->checks+=kernel.responseChecks-checked;s->errors+=kernel.responseErrors-bad;
                    }
                }
                if(temporalLayer>0 && s->scout() && cells>15*tiles){
                    ++s->scoutFrames;s->scoutTiles+=tiles;
                    if(!(s->scout()&1u)){
                        auto& k=*s->open;
                        const auto prev=k.scoutChecks,bad=k.scoutErrors;
                        k.auditPrecision(*table,planes,map,w,h,true,nullptr,true,map+14*tiles);
                        s->checks+=k.scoutChecks-prev;s->errors+=k.scoutErrors-bad;
                    }
                }
                if(s->margin()){
                    ++s->marginFrames;s->marginQuads+=4*tiles;
                    if(!(s->margin()&1u)){
                        unsigned bad=0;
                        for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)for(unsigned q=0;q<4;q++){
                            const unsigned v=(map[11*tiles+y*nx+x]>>(8*q))&255u;
                            bad+=v!=av2::OpenMe::fanVote(*table,planes[0],x,y,q,true);
                        }
                        s->marginChecks+=4*tiles;s->checks+=4*tiles;s->marginErrors+=bad;s->errors+=bad;
                    }
                }
                if(s->quota()){
                    ++s->quotaFrames;s->quotaTiles+=tiles;
                    if(!(s->quota()&1u)){
                        unsigned bad=0;
                        for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)
                            bad+=map[11*tiles+y*nx+x]!=av2::OpenMe::splitWeights(*table,x,y);
                        s->quotaChecked+=tiles;s->checks+=tiles;s->quotaErrors+=bad;s->errors+=bad;
                    }
                }
                if(temporalLayer==0 && s->fan() && (s->margin()<7 || cells>15*tiles)){
                    ++s->fanFrames;s->fanGroups+=4*tiles;
                    if(!(s->fan()&1u)){
                        unsigned bad=0;
                        for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)for(unsigned q=0;q<4;q++){
                            auto vote=(map[(s->margin()>=7?14:11)*tiles+y*nx+x]>>(8*q))&255u;
                            bad+=vote!=av2::OpenMe::fanVote(*table,planes[0],x,y,q);
                        }
                        s->fanChecked+=4*tiles;s->checks+=4*tiles;s->fanErrors+=bad;s->errors+=bad;
                    }
                }
                if(s->angle()&&!(s->angle()&1u)){
                    unsigned bad=0;
                    for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)for(unsigned q=0;q<4;q++){
                        auto vote=(map[13*tiles+y*nx+x]>>(8*q+4))&15u;
                        bad+=vote!=av2::OpenMe::angleVote(*table,planes[0],x,y,q);
                    }
                    s->angleChecked+=4*tiles;s->checks+=4*tiles;s->angleErrors+=bad;s->errors+=bad;
                }
                if(!(s->contest()&1u)){
                    unsigned bad=0;
                    for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)for(unsigned q=0;q<4;q++){
                        auto vote=(map[13*tiles+y*nx+x]>>(8*q))&15u;
                        bad+=vote!=av2::OpenMe::contestVote(*table,planes[0],x,y,q,s->contest()>=7,s->contest()>=9);
                    }
                    s->contestChecked+=4*tiles;s->checks+=4*tiles;s->contestErrors+=bad;s->errors+=bad;
                }
            }
        }
        if(s->tx()){
            const unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
            if(cells>13*tiles){
                ++s->txFrames;
                if(!(s->tx()&1u)){
                    unsigned bad=0;
                    for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)for(unsigned k=0;k<16;k++){
                        const auto v=(map[11*tiles+2*(y*nx+x)+k/8]>>(4*(k%8)))&15u;
                        bad+=v!=av2::OpenMe::residualVote(*table,planes,w,h,x,y,k);
                        s->txVotes+=v!=0;s->txStrict+=v>>3;
                    }
                    s->txChecked+=16*tiles;s->checks+=16*tiles;s->txBad+=bad;s->errors+=bad;
                }
            }
        }
        if(s->rank()){
            const unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
            if(cells>11*tiles){
                ++s->rankFrames;s->rankTiles+=tiles;
                if(!(s->rank()&1u)){
                    unsigned bad=0;
                    for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                        const unsigned expected=s->rank()>=13?
                            av2::OpenMe::warpMask(table->block(x,y),table->refs,s->rank()>=15):
                            s->rank()>=9?av2::OpenMe::blendMask(planes,table->refs,w,h,x,y,
                            map+tiles+7*(y*nx+x),s->rank()>=11):av2::OpenMe::weakMask(table->block(x,y),table->refs,s->rank()>=3);
                        bad+=expected!=map[10*tiles+y*nx+x];
                    }
                    s->rankVerified+=tiles;s->rankErrors+=bad;s->checks+=tiles;s->errors+=bad;
                }
            }
        }
        if(s->localMode&&(s->mode==69||s->mode==71)){
            const unsigned pitch=(w+15)/16;
            const bool audit=(s->localMode&1u)==0;
            unsigned wrong=0,stable=0,inter=0,clear=0;
            for(unsigned i=0;i<cells;i++){
                auto& entry=map[cells+i];
                unsigned bits=(entry>>10)&63u;
                stable+=(bits&15u)==15u;inter+=bool(bits&16u);clear+=bool(bits&32u);
                if(audit){
                    wrong+=bits!=av2::OpenMe::localVote(*table,planes[0],i%pitch,i/pitch,s->localMode>=3);
                    entry&=~(63u<<10);
                }
            }
            if(audit){s->localChecked+=cells;s->checks+=cells;s->localErrors+=wrong;s->errors+=wrong;}
            s->localCells+=cells;s->localStable+=stable;s->localInter+=inter;s->localClear+=clear;
            const unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
            if((s->mosaic()||s->plan()||s->split())&&cells>10*tiles){
                const bool splitAudit=s->split()&&!(s->splitMode&1u);
                const bool planAudit=splitAudit||(s->plan()&&!(s->planMode&1u));
                unsigned diffCount=0;
                for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                    unsigned v=0;
                    if(x<w/64&&y<h/64){
                        v=0xc5000000u;
                        for(unsigned r=0;r<4;r++)for(unsigned c=0;c<4;c++){
                            const unsigned flags=map[cells+(y*4+r)*pitch+x*4+c]>>10;
                            v+=unsigned((flags&15u)==15u)+32u*((flags>>4)&1u)+1024u*((flags>>5)&1u);
                        }
                    }
                    uint32_t& gpuWord=map[9*tiles+y*nx+x];
                    if(planAudit&&v){
                        auto block=table->block(x,y);
                        const unsigned a=av2::OpenMe::effortRank(block,table->refs,v,false);
                        const unsigned b=av2::OpenMe::effortRank(block,table->refs,v,true);
                        v|=(a<<15)|(b<<17);
                    }
                    if(splitAudit&&v)v|=av2::OpenMe::splitMask(table->block(x,y),table->refs);
                    const unsigned ignore=(planAudit?0u:15u<<15)|((s->split()&&!splitAudit)?31u<<19:0u);
                    diffCount+=v!=(gpuWord&~ignore);
                    if(!s->plan()&&!s->split())gpuWord&=~(15u<<15);
                }
                if(splitAudit)s->splitValidated+=tiles;
                if(s->plan()&&!(s->planMode&1u))s->planValidated+=tiles;
                s->mosaicTiles+=tiles;s->mosaicWrong+=diffCount;s->errors+=diffCount;s->checks+=tiles;
            }
            if(s->budgetMode&&!audit&&cells>9*((w+63)/64)*((h+63)/64)){
                ++s->budgetMaps;
                if(s->budgetMode>=13){
                    auto* bins=map+9*tiles;
                    unsigned total=0,wrongBins=0;
                    for(unsigned i=0;i<7;i++){
                        total+=bins[i];
                        wrongBins+=bins[i]>cells || (i>=n&&bins[i]);
                    }
                    if(s->budgetMode==14){
                        const auto expected=av2::OpenMe::referenceVotes(*table,map+cells,pitch);
                        for(unsigned i=0;i<7;i++)wrongBins+=bins[i]!=expected[i];
                        s->demandChecked+=7;
                    }
                    if(total!=inter||wrongBins||bins[7]!=(0xd6000000u|n)||bins[8]){
                        bins[7]=0;++s->budgetErrors;++s->errors;
                    }
                    ++s->demandFrames;s->demandCells+=total;
                }
                const unsigned confidence=unsigned(50ull*(inter+clear)/cells);
                const unsigned tier=confidence<25?0u:confidence<50?1u:confidence<77?2u:3u;
                const unsigned q=tier+unsigned(tier&&(s->budgetMode==3||s->budgetMode==4));
                const unsigned disposable=s->budgetMode>=5?tier:2*q;
                const unsigned full=(w/64)*(h/64)*16;
                const unsigned expected=s->budgetMode>=7?
                    av2::OpenMe::layerBudget(s->budgetMode,confidence,100*(full-stable)/full):
                    0xb1000000u|(confidence<<12)|(q?((q-1)|(q<<4)|(disposable<<8)):0u);
                ++s->budgetChecks;++s->checks;
                if(map[cells-1]!=expected){
                    map[cells-1]=0;++s->budgetErrors;++s->errors;
                }
            }
        }
        if(s->mode>=65){
            const unsigned pitch=(w+63)/64,rows=(h+63)/64;
            if(8*pitch*rows<=cells){
                s->warpTiles+=pitch*rows;
                const bool dual=s->mode>=69&&9*pitch*rows<=cells;
                if(dual)s->refTiles+=pitch*rows;
                if(dual&&s->fit()){
                    const bool audit=!(s->fit()&1u);
                    unsigned errors=0,selected=0;
                    for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<pitch;x++){
                        auto& word=map[8*pitch*rows+y*pitch+x];
                        unsigned mask=(word>>23)&127u;
                        for(unsigned b=mask;b;b&=b-1)++selected;
                        auto block=table->block(x,y);
                        if(!block){errors+=mask!=0;continue;}
                        if(audit){
                            unsigned refMask=0;
                            for(unsigned r=0;r<table->refs;r++)
                                refMask|=unsigned(av2::OpenMe::lowAffineGain(block+85*r,s->fit()>=3))<<r;
                            errors+=refMask!=mask;
                            word&=~(127u<<23);
                        }else errors+=(mask>>table->refs)!=0;
                    }
                    const unsigned regions=table->nx*table->ny*table->refs;
                    s->fitTotal+=regions;s->fitSelected+=selected;
                    if(audit){s->fitChecked+=regions;s->checks+=regions;}
                    s->fitWrong+=errors;s->errors+=errors;
                }
                if(s->mode==67||s->mode==70){
                    unsigned wrong=0,badRefs=0;
                    const bool broad=s->mode==70;
                    for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<pitch;x++){
                        unsigned expected=0,refs=0;
                        if(x<table->nx&&y<table->ny){
                            const auto base=table->words.data()+(y*table->nx+x)*table->refs*85;
                            const uint32_t* best=base;
                            for(unsigned r=1;r<table->refs;r++)
                                if((base[r*85]&0xfffffu)<(best[0]&0xfffffu))best=base+85*r;
                            unsigned cost=best[0]&0xfffffu,q=0,t=0;
                            for(unsigned i=1;i<=4;i++)q+=best[i]&0xfffffu;
                            for(unsigned i=5;i<=20;i++)t+=best[i]&0xfffffu;
                            if(t<=q&&q<=cost){
                                if(cost<=(broad?65536u:32768u) && (cost-t)*100u<=(broad?14u:6u)*cost+51200u)expected|=128u;
                                if(cost<=(broad?32768u:16384u) && (cost-t)*100u<=(broad?6u:2u)*cost+12800u)expected|=32768u;
                                if(dual){
                                    refs=0x80000000u;
                                    for(unsigned r=0;r<table->refs;r++){
                                        auto rec=base+85*r;
                                        unsigned parent=rec[0]&0xfffffu,parts=0;
                                        for(unsigned child=0;child<16;child++)parts+=rec[5+child]&0xfffffu;
                                        if(parts>parent)continue;
                                        const unsigned saving=parent-parts;
                                        const bool low=parent<=49152u&&saving<=(parent*10+38400)/100;
                                        const bool strict=parent<=24576u&&saving<=(parent*5+12800)/100;
                                        if(low || parts>(5*cost)/4+2048)refs|=1u<<r;
                                        if(strict || parts>(3*cost)/2+4096)refs|=256u<<r;
                                        if(low)refs|=65536u<<r;
                                    }
                                }
                            }
                        }
                        wrong+=(map[y*pitch+x]&0x8080u)!=expected;
                        if(dual)badRefs+=map[8*pitch*rows+y*pitch+x]!=refs;
                    }
                    if(dual){
                        s->refChecked+=pitch*rows;s->checks+=pitch*rows;
                        s->refErrors+=badRefs;s->errors+=badRefs;
                    }
                    s->warpChecks+=pitch*rows;s->checks+=pitch*rows;
                    s->warpErrors+=wrong;s->errors+=wrong;
                }
            }
        }
        s->checks+=s->open->anchorChecks-anchors;s->errors+=s->open->anchorErrors-anchorErrors;
        s->checks+=s->open->probeChecks-probes;s->errors+=s->open->probeErrors-probeErrors;
        s->checks+=s->open->dirChecks-dirChecks;s->errors+=s->open->dirErrors-dirErrors;
        s->checks+=s->open->compoundChecked-pairChecks;s->errors+=s->open->compoundErrors-pairErrors;
        s->checks+=s->open->treeChecks-prior;s->errors+=s->open->treeErrors-errors;
        if(s->route>=23){
            if(s->coherenceMode()){
                uint32_t histogram[4]={};
                for(unsigned j=0;j<cells;j++){
                    const unsigned side=map[cells+j]&255u;
                    ++histogram[side==128?3:side==64?2:side==32?1:0];
                }
                ++s->coherenceFrames;
                s->smallCells+=histogram[1];s->mediumCells+=histogram[2];
                s->largeRegions+=histogram[3]/64;
            }else s->largeRegions+=std::count_if(map+cells,map+cells*2,[](uint32_t v){return (v&255)==128;})/64;
            s->cells+=cells;++s->adaptive;
            if(capacity>2*cells)map[2*cells]=0;
            *level=s->route==27?0:s->mode>=58?56:s->mode>=54?s->mode:s->combinedCdef()?39:s->mode>=31?s->mode:s->route;
        }
        s->openExec.add(t);
        s->meRefs+=n;s->meBlocks+=table->nx*table->ny;
        s->checks+=s->open->verified-checks;s->errors+=s->open->differences-diff;
        if(s->route!=20&&s->route!=27){
            std::unique_lock<std::shared_mutex> guard(s->tableLock);
            if(!s->tables.emplace(key,std::move(table)).second)s->failed(__func__,__LINE__);
        }
    }catch(...){s->failed(__func__,__LINE__);}
}
// Called once per nonempty segment. SVT counts completed regions only
// after the final read. Rehashing the map cannot move a heap-allocated table.
const void* vkcf_av2_open_segment(void* opaque,const void* key){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->route<21||s->route==27||s->failures)return nullptr;
    try{
        std::shared_lock<std::shared_mutex> lock(s->tableLock);
        auto it=s->tables.find(key);
        if(it==s->tables.end())return nullptr;
        ++s->meSegments;
        return it->second.get();
    }catch(...){s->failed(__func__,__LINE__);return nullptr;}
}
// Preserve the entry point used by earlier companions.
int vkcf_av2_open_consume(void* opaque,const void* key,unsigned x,unsigned y,unsigned n,unsigned stride,
                          void* dstSad,void* dstMv){
    return vkcf_av2_open_read(opaque,vkcf_av2_open_segment(opaque,key),x,y,n,stride,dstSad,dstMv);
}
int vkcf_av2_open_read(void* opaque,const void* view,unsigned x,unsigned y,unsigned n,unsigned stride,
                       void* dstSad,void* dstMv){
    auto s=static_cast<Session*>(opaque);
    auto table=static_cast<const av2::MotionTable*>(view);
    if(!s||!table||!n||stride!=85||table->refs!=n)return 0;
    try{
        auto data=table->block(x,y);
        if(!data){++s->rejected;return 0;}
        uint32_t best=UINT32_MAX;
        for(unsigned i=0;i<n;i++)best=std::min(best,av2::MotionTable::cost(data[85*i]));
        // Large unresolved displacement and occlusion retain SVT's wider search.
        if(best>4*4096){++s->rejected;return 0;}
        auto sad=static_cast<uint8_t*>(dstSad),mv=static_cast<uint8_t*>(dstMv);
        for(unsigned i=0;i<n*85;i++){
            const uint32_t cost=av2::MotionTable::cost(data[i]),vector=av2::MotionTable::vectorBits(data[i]);
            std::memcpy(sad+i*4,&cost,4);
            std::memcpy(mv+i*4,&vector,4);
        }
        ++s->accepted;return 1;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_av2_open_release(void* opaque,const void* key){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->route<21)return;
    try{
        std::unique_lock<std::shared_mutex> guard(s->tableLock);
        s->tables.erase(key);
    }catch(...){s->failed(__func__,__LINE__);}
}
int vkcf_av2_md_enabled(void* opaque){return opaque&&static_cast<Session*>(opaque)->detailed;}
void vkcf_av2_fast_record(void* opaque,unsigned pass,unsigned intra,unsigned group,const uint64_t* totals){
    if(!opaque||group>=38||!totals)return;
    auto& bucket=static_cast<Session*>(opaque)->fast[!!pass][!!intra][group];
    for(unsigned n=0;n<7;n++)bucket.values[n].fetch_add(totals[n],std::memory_order_relaxed);
}
void vkcf_pd1_search(void* opaque,unsigned kind,unsigned area,unsigned changed,uint64_t start){
    const auto stop=vkcf_me_clock();
    auto* s=static_cast<Session*>(opaque);
    if(!s||!s->detailed)return;
    if(kind>=6||!area||changed>1||stop<start){++s->errors;return;}
    auto& r=s->pd1Search[kind][area<=64?0:area<=256?1:area<=1024?2:area<=4096?3:4];
    r.calls.fetch_add(1,std::memory_order_relaxed);
    r.pixels.fetch_add(area,std::memory_order_relaxed);
    r.ns.fetch_add(stop-start,std::memory_order_relaxed);
    if(changed)r.changed.fetch_add(1,std::memory_order_relaxed);
    else r.staticNs.fetch_add(stop-start,std::memory_order_relaxed);
}
void vkcf_pd1_phase(void* opaque,unsigned family,unsigned area,const uint64_t* times){
    auto* s=static_cast<Session*>(opaque);
    if(!s||!s->detailed||!times)return;
    if(family>=4||!area){++s->errors;return;}
    auto& b=s->pd1Phases[family][area<=64?0:area<=256?1:area<=1024?2:area<=4096?3:4];
    b.calls.fetch_add(1,std::memory_order_relaxed);
    b.pixels.fetch_add(area,std::memory_order_relaxed);
    for(unsigned k=0;k<(family?5u:7u);k++){
        if(times[k+1]<times[k]){++s->errors;return;}
        b.ns[k].fetch_add(times[k+1]-times[k],std::memory_order_relaxed);
    }
}
void vkcf_av2_md_record(void* opaque,unsigned pass,unsigned intra,unsigned area,unsigned first,unsigned last,
                        const uint64_t* ticks){
    auto& d=static_cast<Session*>(opaque)->decisions[!!pass][!!intra][area<=64?0:area<=256?1:area<=1024?2:area<=4096?3:4];
    d.calls.fetch_add(1,std::memory_order_relaxed);
    d.first.fetch_add(first,std::memory_order_relaxed);
    d.last.fetch_add(last,std::memory_order_relaxed);
    for(unsigned i=0;i<5;i++)d.ns[i].fetch_add(ticks[i+1]-ticks[i],std::memory_order_relaxed);
}
unsigned vkcf_budget_delta(void* opaque,uint32_t word,unsigned layer,unsigned reference,unsigned room){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->budgetMode||(s->mode!=69&&s->mode!=71)||!(s->localMode&1u)||
       s->failures||!layer||layer>7||((word>>12)&127u)>100)return 0;
    const bool adaptive=s->budgetMode>=7;
    if(adaptive){
        if((word&0xfc000000u)!=0xa8000000u||((word>>19)&127u)>100)return 0;
        if((s->budgetMode==8||s->budgetMode==14)&&layer<3)return 0;
    }else if(!(s->budgetMode&1u)||layer<3||(word&0xfff80000u)!=0xb1000000u)return 0;
    const unsigned shift=adaptive?(!reference?9:layer<3?0:layer==3?3:6):reference?(layer==3?0u:4u):8u;
    const unsigned delta=std::min(room,(word>>shift)&(adaptive?7u:15u));
    ++s->budgetEligible;
    if(delta){++s->budgetChanged;s->budgetDelta+=delta;}
    return delta;
}
unsigned vkcf_budget_uses_votes(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&s->budgetMode>=13&&(s->mode==69||s->mode==71)&&(s->localMode&1u)&&!s->failures;
}
int vkcf_budget_picture(void* opaque,uint64_t poc,uint32_t word,unsigned layer,unsigned reference,
                        unsigned room,unsigned headroom,unsigned demand){
    auto s=static_cast<Session*>(opaque);
    const unsigned delta=vkcf_budget_delta(opaque,word,layer,reference,room);
    unsigned boost=0;
    if(vkcf_budget_uses_votes(s)&&s->budgetMode!=14&&reference&&
       (word&0xfc000000u)==0xa8000000u&&layer<=7){
        // Sum of predicted dependent picture areas, in 1/256 frames.
        const unsigned rank=(demand>=128)+(demand>=384)+(demand>=1024);
        if(s->budgetMode==13)boost=rank*2;
        else if(s->budgetMode==15)boost=rank*3;
        else if(s->budgetMode==17)boost=rank*3+(demand>=64);
        else if(s->budgetMode>=19&&((word>>3)&7u)<=4u){
            boost=rank*3;
            if(s->budgetMode>=25&&((word>>9)&7u)==2u)
                boost=rank*(s->budgetMode==25?2u:1u);
            else if(s->budgetMode>=21&&demand>=64)boost+=s->budgetMode>=23?3:1;
        }
        if(!layer)boost=s->budgetMode==17?boost:boost/2;
        boost=std::min(boost,headroom+delta);
        s->demandBoost+=boost;
    }
    if(s&&s->budgetMode>=7&&s->rate&&word)
        s->rate->allocation({poc,layer,reference,word,room,delta,headroom,demand,boost});
    return int(delta)-int(boost);
}
void vkcf_frame_size(void* opaque,uint64_t poc,unsigned bytes,unsigned layer,unsigned qindex,
                     unsigned type,unsigned reference,unsigned shown,unsigned tip){
    auto s=static_cast<Session*>(opaque);
    if(s&&s->rate)s->rate->record({poc,bytes,layer,qindex,type,reference,shown,tip});
}
void vkcf_md_time(void* opaque,uint64_t tick,uint64_t poc,unsigned layer,unsigned intra){
    if(!opaque)return;
    auto& s=*static_cast<Session*>(opaque);
    const uint64_t end=vkcf_me_clock();
    auto& profile=s.stage[7];
    profile.ns+=end-tick;++profile.count;
    if(s.activity)s.activity->record(3,tick,end,poc,intra?av2::MdActivity::intra:(layer<8?layer:255u));
}
void vkcf_me_time(void* opaque,unsigned stage,uint64_t tick){
    if(!opaque)return;
    auto& s=*static_cast<Session*>(opaque);
    if(stage>=80&&stage-80<std::size(s.config)){
        auto& item=s.config[stage-80];
        item.ns+=vkcf_me_clock()-tick;++item.count;
        return;
    }
    const bool extra=stage>=64 && stage-64<std::size(s.pipeline);
    if(!extra&&stage>=std::size(s.stage))return;
    auto& profile=extra?s.pipeline[stage-64]:s.stage[stage];
    const uint64_t end=vkcf_me_clock();
    profile.ns+=end-tick;++profile.count;
    if(s.activity&&stage>=4&&stage<13)s.activity->record(stage-4,tick,end);
    if(s.activity&&extra)s.activity->record(9+stage-64,tick,end);
}
int vkcf_av2_temporal(void* opaque,const VkcfTfPic* pic,unsigned refs,unsigned w,unsigned h,
                      int chroma,unsigned* horz,unsigned* vert){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->filter()||s->failures||!refs||refs>av2::Temporal::limit||!w||!h||w%8||h%4)return 0;
    try{
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(s->failures||!s->field||w!=s->field->w||h!=s->field->h)return 0;
        for(unsigned f=0;f<=refs;f++)for(unsigned c=0;c<(chroma?3u:1u);c++){
            if(!pic[f].hi[c]||!pic[f].lo[c]||!pic->dst[c]||
               pic[f].stride[c]<(w>>unsigned(c!=0))||pic[f].stride[c]%4)return 0;
        }
        auto t=vkcf_me_clock();
        auto& g=s->field->engine;
        if(!s->temporal)s->temporal=std::make_unique<av2::Temporal>(g);
        auto before=s->temporal->verified,diff=s->temporal->differences;
        s->temporal->run(g,2*s->field->plane,pic,refs,w,h,chroma!=0,horz,vert,s->auditFilter(),s->mode>=28,s->mode>=28?s->tfProfile:0u,s->tfVerify);
        s->checks+=s->temporal->verified-before;s->errors+=s->temporal->differences-diff;
        s->tfExec.add(t);s->tfRefs+=refs;s->tfPixels+=uint64_t(w)*h;s->tfChroma+=chroma!=0;
        if(s->temporal->differences!=diff){s->failed(__func__,__LINE__);return 0;}
        return s->auditFilter()?0:1;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
int vkcf_av2_field(void* opaque,const uint8_t* data,uint32_t stride,uint32_t w,uint32_t h,
                   uint64_t frame,uint32_t* out,uint32_t capacity){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->route<4||s->route==9||s->route==10||s->failures)return 0;
    try{
        auto start=vkcf_me_clock();
        std::lock_guard<av2::FieldMutex> lock(s->fieldLock);
        if(s->failures)return 0;
        uint32_t cells=((w+15)/16)*((h+15)/16);
        if(!w||!h||w>8192||h>8192||stride<w||!data||!out||2*cells>capacity)
            throw std::invalid_argument("field dimensions");
        if(!s->field||s->field->w!=w||s->field->h!=h){
            auto t=vkcf_me_clock();
            const bool fused=s->route>=11;
            s->centerPipe.reset();s->cdefMap.reset();s->jointPipe.reset();s->tipPipe.reset();s->tipPackPipe.reset();s->tip8Pipe.reset();s->rmvPipe.reset();s->lrPipe.reset();s->tplPipe.reset();s->tplWidePipe.reset();
            s->gdf.reset();
            s->temporal.reset();
            s->open.reset();
            unsigned extra=fused?s->scratchBytes(w,h):0,minOut=fused?av2::Gdf::outBytes:0;
            if(s->tip8Mode&&fused)minOut=std::max(minOut,40u*(w/8)*(h/8));
            if(s->rmvMode&&fused)minOut=std::max(minOut,33u*4*(w/16)*(h/16));
            if(s->cacheGdf())minOut=std::max(minOut,av2::Gdf::applyBytes);
            if(s->combinedCdef())minOut=std::max(minOut,(s->mode>=50?124u:44u)*(w/8)*(h/8));
            if(s->filter()){
                minOut=std::max(minOut,av2::Temporal::outputBytes(w,h));
            }
            if(s->route>=20){
                extra+=av2::OpenMe::inBytes(w,h);
                minOut=std::max(minOut,av2::OpenMe::outBytes(w,h,s->dip()!=0,s->rays()!=0||s->rootPolicy()!=0));
            }
            if(s->recon){
                s->recon->reset();
                s->recon->resident=av2::ReconWindow::bytes(w,h);
                extra=((extra+3u)&~3u)+unsigned(s->recon->resident);
                minOut=std::max(minOut,s->mode>=62?8u*6*(w/16)*(h/16):8u*17*2*(w/32)*(h/32));
            }
            const unsigned reserve=vkcf_tpl_mode(s)>=3&&w<=8192&&h<=8192?2*w*h:0;
            s->tplCache={};
            s->field=std::make_unique<av2::Field>(w,h,extra,minOut,s->route!=21&&s->route<23,reserve,s->diagnostic);
            char timing[2]{};
            if(GetEnvironmentVariableA("VKCF_AV2_TIMELINE",timing,2)==1 && timing[0]=='1')
                s->field->engine.enableTiming();
            s->traceField();
            s->setup+=vkcf_me_clock()-t;
        }
        auto t=vkcf_me_clock();
        if(s->route==21||s->route==27)return 0;
        if(s->route>=23){
            // SVT configures loop filters before selecting ME references.
            // Zero is an invalid side, so skipped searches fall back to CPU PD0.
            std::fill_n(out+cells,cells,0u);
            const unsigned tiles=((w+63)/64)*((h+63)/64);
            if(s->keyAngle() && cells>14*tiles+1)out[14*tiles]=0;
            return s->route;
        }
        bool pair=false;
        unsigned pass=s->route==22?2:s->route>=20?1:s->route>=18?3:s->route>=16?2:1;
        s->errors+=s->field->run(data,stride,frame,out,s->route==5,pair,pass);
        if(pair&&pass>1){
            unsigned large=0,steady=0,still=0;
            for(unsigned i=cells;i<cells*2;i++){
                large+=(out[i]&255)==128;steady+=(out[i]&256)!=0;still+=(out[i]&512)!=0;
            }
            s->largeRegions+=large/64;s->coherent+=steady/16;s->stationary+=still/16;
        }
        s->device.add(t);s->wait.add(start);s->cells+=cells;
        if(pair){++s->pairs;s->gpuCandidates+=uint64_t(cells)*64;}
        if(s->route==5){s->checks+=cells;return 0;}
        if(s->route==15||s->route==20)return 0;
        if(pair&&s->route>=12){
            unsigned hard=0;
            for(unsigned i=0;i<cells;i++)
                hard+=((out[i]>>6)&16383u)>640u || (out[i]>>20)>2048u;
            if(hard*100>cells*(s->route==12?20u:55u)){++s->highMotion;return 4;}
            ++s->adaptive;
        }
        if(!pair)return 0;
        if(s->route==11)return 6;
        return s->route==14?13:s->route==22?16:s->route;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_av2_leaf(void* opaque,unsigned side){
    auto s=static_cast<Session*>(opaque);
    if(s){++s->leaves;s->leafPixels+=side*side;}
}
void vkcf_av2_intra_stats(void* opaque,unsigned rejected){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    s->angularBlocks.fetch_add(1,std::memory_order_relaxed);
    if(rejected)s->angularRejected.fetch_add(rejected,std::memory_order_relaxed);
}
void vkcf_av2_pair_stats(void* opaque,unsigned pairs,unsigned singles){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    s->pairBlocks.fetch_add(1,std::memory_order_relaxed);
    if(pairs)s->pairRejected.fetch_add(pairs,std::memory_order_relaxed);
    if(singles)s->singleRejected.fetch_add(singles,std::memory_order_relaxed);
}
unsigned vkcf_dip_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->dip():0u;
}
void vkcf_dip_record(void* opaque,unsigned layer,unsigned trials,unsigned removed,unsigned rejected,
                     unsigned win,unsigned miss,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->dip()||!trials)return;
    if(layer>=8||removed>trials||rejected>removed||miss>win||((s->dip()&1u)&&miss)){++s->errors;return;}
    auto& l=s->dipReport[layer];
    ++l.blocks;l.trials+=trials;l.removed+=removed;l.rejected+=rejected;l.wins+=win;l.misses+=miss;l.ns+=ns;
}
unsigned vkcf_angle_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->angle():0u;
}
void vkcf_angle_record(void* opaque,unsigned layer,unsigned trials,unsigned removed,unsigned rejected,
                       unsigned win,unsigned miss,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->angle()||!trials)return;
    const unsigned policy=layer==8?s->keyAngle():s->angle();
    if(!policy||layer>8||removed>trials||rejected>removed||miss>win||((policy&1u)&&miss)){++s->errors;return;}
    auto& l=layer==8?s->keyReport:s->angleReport[layer];
    ++l.blocks;l.trials+=trials;l.removed+=removed;l.rejected+=rejected;l.wins+=win;l.misses+=miss;l.ns+=ns;
}
unsigned vkcf_ray_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->rays():0u;
}
void vkcf_ray_record(void* opaque,unsigned trials,unsigned removed,unsigned rejected,unsigned miss,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!trials)return;
    if(!s->rays()||removed>trials||rejected>removed||miss>1||miss>removed||
       ((s->rays()&1u)&&(rejected||miss||ns))){++s->errors;return;}
    auto& r=s->rayStats;
    ++r.blocks;r.trials+=trials;r.removed+=removed;r.rejected+=rejected;r.misses+=miss;r.ns+=ns;
}
unsigned vkcf_origin_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->origin():0u;
}
void vkcf_origin_used(void* opaque,unsigned error,unsigned pixels){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    ++s->originHits;s->originPixels+=pixels;
    if(pixels>=4096)++s->originLarge;
    if(s->originMode==2)++s->checks;
    if(error){++s->originErrors;++s->errors;}
}
unsigned vkcf_scout_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->scout():0u;
}
void vkcf_scout_record(void* opaque,unsigned layer,unsigned grade,unsigned flags,unsigned won,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    if(!s->scoutMode||!layer||layer>=8||!grade||grade>6||flags>=16||won>1||
       ((s->scoutMode&1u)&&ns)){++s->errors;return;}
    auto& b=s->scouts[layer][grade];
    ++b.calls;
    if(!(flags&1))return;
    ++b.selected;
    b.integer+=(flags>>1)&1;b.fractional+=(flags>>2)&1;
    b.changed+=flags>>3;b.winners+=won;b.altered+=won*(flags>>3);b.ns+=ns;
}
unsigned vkcf_margin_policy(void* opaque){
    auto* s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->margin():0u;
}
void vkcf_margin_record(void* opaque,unsigned layer,unsigned grade,unsigned candidates,unsigned intra,uint64_t ns){
    auto* s=static_cast<Session*>(opaque);
    if(!s)return;
    const bool reverse=grade>=4;
    const unsigned threshold=s->marginMode>=7?(reverse?(layer<=2?4u:layer==3?5u:6u):2u):
        (reverse?6u:3u)-(s->marginMode-1u)/2u;
    if(!s->marginMode || layer>=8 || grade>=7 || (grade && !reverse && layer<5) || intra>1 ||
       bool(candidates)!=(grade>=threshold) || (!candidates&&ns) ||
       ((s->marginMode&1u)&&candidates&&(bool(intra)!=reverse||ns))){++s->errors;return;}
    auto& b=s->marginBins[layer][grade];
    b.blocks.fetch_add(1,std::memory_order_relaxed);
    if(candidates)b.generated.fetch_add(candidates,std::memory_order_relaxed);
    if(intra)b.intra.fetch_add(1,std::memory_order_relaxed);
    if(ns)b.ns.fetch_add(ns,std::memory_order_relaxed);
}
unsigned vkcf_phase_policy(void* opaque){
    auto* s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->phasePolicy():0u;
}
void vkcf_phase_record(void* opaque,unsigned pme,unsigned area,unsigned valid,unsigned moved,unsigned better,unsigned same){
    auto* s=static_cast<Session*>(opaque);
    if(!s)return;
    if(pme>1||area<=1024||area>65536||same>valid||better>moved||moved>valid||valid>1||
       (same&&(s->phaseMode&1u))){++s->errors;return;}
    auto& r=s->halfStats[pme];
    r.calls.fetch_add(1,std::memory_order_relaxed);
    r.area.fetch_add(area,std::memory_order_relaxed);
    if(valid){
        r.votes.fetch_add(1,std::memory_order_relaxed);
        r.covered.fetch_add(area,std::memory_order_relaxed);
        if(moved)r.moved.fetch_add(1,std::memory_order_relaxed);
        if(better)r.better.fetch_add(1,std::memory_order_relaxed);
        if(same)r.same.fetch_add(1,std::memory_order_relaxed);
    }
}
unsigned vkcf_quota_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->quota():0u;
}
void vkcf_quota_record(void* opaque,unsigned shape,unsigned after,unsigned area,unsigned better,unsigned win,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    if(!s->quota()||shape>=3||after>(shape==2?3u:1u)||win>better||better>1||
       ((!after)&&(area||better||ns))||(after&&!area)||((s->quota()&1u)&&(better||ns))){
        ++s->errors;return;
    }
    auto& b=s->splitStats[shape];++b.considered;
    if(after){
        ++b.votes;++b.after[after-1];b.pixels+=area;b.better+=better;b.winners+=win;b.ns+=ns;
    }
}
unsigned vkcf_fan_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->fan():0u;
}
void vkcf_fan_record(void* opaque,unsigned trials,unsigned removed,unsigned rejected,unsigned miss,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!trials)return;
    if(!s->fan()||removed>trials||rejected>removed||miss>1||miss>removed||
       ((s->fan()&1u)&&(rejected||miss||ns))){++s->errors;return;}
    auto& r=s->fanStats;
    ++r.blocks;r.trials+=trials;r.removed+=removed;r.rejected+=rejected;r.misses+=miss;r.ns+=ns;
}
unsigned vkcf_intra_gate_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->intraGate():0u;
}
void vkcf_intra_gate_record(void* opaque,unsigned grade,unsigned candidates,unsigned intra,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!grade||grade>3)return;
    auto& b=s->gateBins[grade-1];
    ++b.blocks;b.generated+=candidates;b.intra+=intra;b.ns+=ns;
}
unsigned vkcf_contest_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->contest():0u;
}
void vkcf_contest_search(void* opaque,unsigned grade,unsigned pme,unsigned subpel,unsigned highest){
    auto s=static_cast<Session*>(opaque);
    if(!s||grade<1||grade>3||s->contest()<7)return;
    auto& b=s->motionGrades[grade-1];
    ++b.blocks;b.pme+=pme;b.subpel+=subpel;b.highest+=highest;
}
void vkcf_contest_record(void* opaque,unsigned vote,unsigned generated,unsigned intra,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!vote||vote>3)return;
    auto& b=s->contestBins[vote-1];
    ++b.blocks;b.generated+=generated;b.intra+=intra;b.ns+=ns;
}
unsigned vkcf_tx_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->tx():0u;
}
void vkcf_tx_result(void* opaque,unsigned bucket,unsigned flags,unsigned area,uint64_t start){
    auto s=static_cast<Session*>(opaque);
    if(!s||bucket>=4)return;
    auto& v=s->txReports[bucket];
    if(start)v.ns+=vkcf_me_clock()-start;
    ++v.calls;v.pixels+=area;
    if(flags&1)++v.empty;
    if(flags&2)++v.txt;
    if(flags&4)++v.txs;
}
void vkcf_root_refines(void* opaque,unsigned layer,unsigned expand,unsigned shrink){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    if(s->rootPolicy()<13||layer>=8||expand>16||shrink>16){++s->errors;return;}
    s->seedLayers[layer].expand+=expand;
    s->seedLayers[layer].shrink+=shrink;
}
void vkcf_root_histogram(void* opaque,unsigned layer,const unsigned (*rows)[11]){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->rootPolicy()||(s->rootPolicy()&1)||layer>=8||!rows)return;
    for(unsigned i=0;i<80;i++)for(unsigned j=0;j<11;j++){
        if(rows[i][j])s->seedLayers[layer].counts[i][j]+=rows[i][j];
    }
}
unsigned vkcf_root_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->rootPolicy():0u;
}
unsigned vkcf_seed_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->seedPolicy():0u;
}
void vkcf_seed_record(void* opaque,unsigned layer,unsigned accepted,unsigned side,
                      const unsigned* leaves,unsigned matches,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||(!s->seedPolicy()&&!s->rootPolicy()))return;
    const bool active=((s->rootPolicy()?s->rootPolicy():s->seedPolicy())&1u)!=0;
    const unsigned cells=accepted*(side/16)*(side/16);
    if(layer>=8||(!layer&&!s->rootPolicy())||accepted>1||(side!=128&&side!=256)||!leaves||
       leaves[0]*4+leaves[1]*16+leaves[2]*64!=cells||matches>cells||
       ((active||!accepted)&&(matches||ns))){
        ++s->errors;return;
    }
    auto& l=s->seedLayers[layer];
    ++l.tried;
    if(!accepted)return;
    ++l.accepted;if(active)++l.used;
    l.small+=leaves[0];l.medium+=leaves[1];l.large+=leaves[2];
    l.cells+=cells;l.matches+=matches;l.ns+=ns;
}
unsigned vkcf_finish_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->finishPolicy():0;
}
void vkcf_finish_record(void* opaque,unsigned layer,unsigned vote,unsigned count,unsigned changed,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->finishPolicy())return;
    if(layer>=8||vote>1||changed>vote||(!vote&&(count||ns))||(vote&&count<2)||
       ((s->finishPolicy()&1u)&&(changed||ns))){
        ++s->errors;
        return;
    }
    auto& b=s->finalLayers[layer];
    ++b.eligible;
    if(vote){++b.votes;b.removed+=s->finishPolicy()>4?count:count-1;b.changed+=changed;b.ns+=ns;}
}
unsigned vkcf_stop_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->stopPolicy():0u;
}
void vkcf_stop_record(void* opaque,unsigned group,unsigned trials,unsigned excluded,unsigned rejected,
                      unsigned better,unsigned missed,uint64_t ns){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->stopPolicy())return;
    if(group>=3||!trials||excluded>trials||rejected+better>excluded||missed>1||missed>excluded||
       ((s->stopPolicy()&1u)&&(rejected||better||missed||ns))){
        ++s->errors;return;
    }
    auto& l=s->stopClasses[group];
    ++l.blocks;l.trials+=trials;l.excluded+=excluded;l.rejected+=rejected;l.better+=better;l.missed+=missed;l.ns+=ns;
}
unsigned vkcf_early_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->early():0u;
}
void vkcf_early_record(void* opaque,unsigned layer,unsigned proposed,unsigned kept,unsigned refs,unsigned groups,unsigned winners){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->early())return;
    if(layer>=8||!proposed||proposed>127||((refs|kept)&~proposed)||(refs&kept)||bool(refs)!=bool(groups)){
        ++s->errors;return;
    }
    auto bits=[](unsigned v){unsigned n=0;for(;v;v&=v-1)++n;return n;};
    auto& l=s->earlyLayers[layer];
    ++l.blocks;l.proposed+=bits(proposed);l.protectedRefs+=bits(kept);
    l.filtered+=bits(refs);l.groups+=groups;
    if(winners)++l.winners;
    if(winners&refs)++l.hits;
}
unsigned vkcf_rank_policy(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&!s->failures?s->rank():0u;
}
void vkcf_rank_record(void* opaque,unsigned layer,unsigned winner,const unsigned* trials,const unsigned* rejected){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->rank())return;
    if(layer>=8){++s->errors;return;}
    auto& row=s->ranks[layer];
    ++row.blocks;
    if(winner>4){++row.unknown;++s->errors;}
    for(unsigned k=0;k<4;k++){
        if(trials[k])row.trials[k]+=trials[k];
        if(rejected[k])row.rejected[k]+=rejected[k];
        if(winner==k+1)++row.winners[k];
    }
}
unsigned vkcf_gate_rank(void* opaque,const uint32_t* grid,unsigned pitch,unsigned rows,unsigned x,unsigned y,
                        unsigned w,unsigned h,unsigned layer,unsigned last){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->gateMode||!(s->localMode&1u)||(s->mode!=69&&s->mode!=71)||s->failures)return 0;
    return vkcf::av2::gateRank(s->gateMode,grid,pitch,rows,x,y,w,h,layer,last!=0);
}
void vkcf_gate_record(void* opaque,unsigned warp,unsigned pair,unsigned rejected,unsigned better,unsigned area){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->gateMode)return;
    ++s->gateBlocks;
    if(warp+pair){
        s->gateWarp+=warp;s->gatePair+=pair;s->gatePixels+=uint64_t(warp+pair)*area;
        if(rejected)s->gateRejected+=rejected;
        if(better)s->gateBetter+=better;
    }
}
void vkcf_local_record(void* opaque,unsigned kind,unsigned count){
    auto s=static_cast<Session*>(opaque);
    if(s&&kind<4)s->localDropped[kind]+=count;
}
void vkcf_av2_far(void* opaque,unsigned count,uint64_t pixels){
    if(!opaque)return;
    auto& s=*static_cast<Session*>(opaque);
    s.farRejected.fetch_add(count,std::memory_order_relaxed);
    s.rankPixels.fetch_add(pixels,std::memory_order_relaxed);
}
void vkcf_av2_admitted(void* opaque,unsigned weak,unsigned stationary,uint64_t pixels){
    if(!opaque)return;
    auto& s=*static_cast<Session*>(opaque);
    s.rankGroups.fetch_add(1,std::memory_order_relaxed);
    if(weak)s.weakRejected.fetch_add(weak,std::memory_order_relaxed);
    if(stationary)s.stationaryRejected.fetch_add(stationary,std::memory_order_relaxed);
    if(pixels)s.rankPixels.fetch_add(pixels,std::memory_order_relaxed);
}
// The caller has already established that PD1 is coding a luma inter
// block. Use the most cautious advice in its complete footprint.
unsigned vkcf_close_split(void* opaque,const uint32_t* map,unsigned pitch,unsigned rows,
                          unsigned x,unsigned y,unsigned side,unsigned layer,unsigned highest,
                          unsigned band,unsigned coeff){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->split()||!map||s->failures||s->mosaicWrong||!band||band>2||
       (side!=16&&side!=32&&side!=64&&side!=128)||((x|y)&15u)||pitch>512||rows>512||
       x>=16*pitch||y>=16*rows||side>16*pitch-x||side>16*rows-y||(!highest&&layer<3))return 0;
    const unsigned stride=(pitch+3)/4,tiles=stride*((rows+3)/4);
    if(!tiles||pitch*rows<=10*tiles)return 0;
    const bool rapid=s->splitMode>=3;
    if((!highest||!rapid)&&band<2)return 0;
    ++s->splitProbes;
    // Every covered 32x32 quadrant must agree. On retained pictures
    // also require strong 64x64 evidence and preserve textured residuals.
    for(unsigned j=y/32;j<=(y+side-1)/32;j++)for(unsigned i=x/32;i<=(x+side-1)/32;i++){
        const unsigned word=map[9*tiles+(j/2)*stride+i/2];
        if((word>>23)!=(0xc5800000u>>23)||!(word&(1u<<(19+(i&1)+2*(j&1)))))return 0;
        unsigned tier=(word>>(rapid?17:15))&3u;
        if(tier<(highest? (coeff||side>=64?2u:1u) : (coeff?3u:2u)))return 0;
    }
    if(side==16){
        const unsigned flags=map[pitch*rows+(y/16)*pitch+x/16]>>10;
        if((flags&31u)!=31u)return 0;
    }
    ++s->splitAccepted;
    if(coeff)++s->splitResidual;
    s->splitArea+=side*side;
    return s->splitMode&1u;
}
unsigned vkcf_plan_pd1(void* opaque,const uint32_t* map,unsigned pitch,unsigned rows,
                       unsigned x,unsigned y,unsigned w,unsigned h,unsigned layer,unsigned highest){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->plan()||!map||s->failures||s->mosaicWrong||w<32||h<32||
       w>256||h>256||pitch>512||rows>512||x>=16*pitch||y>=16*rows||
       w>16*pitch-x||h>16*rows-y||(!highest&&layer<2))return 0;
    const unsigned stride=(pitch+3)/4,tiles=stride*((rows+3)/4);
    if(!tiles||pitch*rows<=10*tiles)return 0;
    const bool rapid=s->planMode>=3;
    const unsigned shift=rapid?17:15;
    unsigned tier=3;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        const unsigned word=map[9*tiles+j*stride+i];
        if((word>>24)!=0xc5u)return 0;
        tier=std::min(tier,(word>>shift)&3u);
        if(!tier)return 0;
    }
    // Back off one level on retained frames. On the second temporal
    // layer accept only the strongest signal and avoid candidate caps.
    if(!highest){
        if(layer==2)tier=unsigned(tier==3);
        else if(!rapid)--tier;
        else tier=std::min(2u,tier);
    }
    if(!tier)return 0;
    ++s->planRanks[tier-1];
    s->planPixels+=w*h;
    return s->planMode&1u?tier:0;
}
// Only invoked on superblocks which would otherwise run the complete PD0.
// Bit 16 authorizes the map. The low bits flag 64x64 regions to refine.
unsigned vkcf_mosaic_pd0(void* opaque,const uint32_t* map,unsigned pitch,unsigned rows,
                         unsigned x,unsigned y,unsigned side,unsigned layer){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->mosaic()||s->failures||s->mosaicWrong||!map||!layer||side<128||side>256||
       ((x|y|side)&63u)||x+side>pitch*16||y+side>rows*16)return 0;
    const unsigned stride=(pitch+3)/4,tiles=stride*((rows+3)/4),cells=pitch*rows;
    if(cells<=10*tiles)return 0;
    ++s->mosaicTried;
    const bool fast=s->mosaicMode>=3;
    unsigned mask=0,weak=0,clear=0;
    for(unsigned j=0;j<side/64;j++)for(unsigned i=0;i<side/64;i++){
        const unsigned a=x/64+i,b=y/64+j;
        unsigned votes=map[9*tiles+b*stride+a];
        const unsigned decision=map[cells+4*b*pitch+4*a];
        if((votes>>24)!=0xc5u||!(decision&224u))return 0;
        const unsigned stable=votes&31u,inter=(votes>>5)&31u,clean=(votes>>10)&31u;
        if(stable>16||inter>stable||clean>inter)return 0;
        const bool trusted=(decision>>16)&&(decision&256u);
        if(!trusted){
            if(layer==1||stable<(fast?8u:13u)||inter<(fast?2u:7u))return 0;
            mask|=1u<<(4*j+i);
            ++weak;
        }
        clear+=clean;
    }
    const unsigned total=(side/64)*(side/64);
    if(layer==1&&clear<total*(fast?7u:12u))return 0;
    if(weak*2>total*(fast?2u:1u))return 0;
    ++s->mosaicAccepted;s->mosaicLow+=layer==1;s->mosaicWeak+=weak;
    return (s->mosaicMode&1u)?0x10000u|mask:0u;
}
void vkcf_av2_tree(void* opaque,unsigned md){
    auto s=static_cast<Session*>(opaque);
    if(!s)return;
    if(md==0)++s->trees;
    else if(md==1)++s->fastModes;
    else if(md==2)++s->guidedBlocks;
    else if(md==3)++s->intraDrops;
    else if(md==UINT32_MAX)++s->restoredTrees;
    else if(md==UINT32_MAX-1)++s->refinementsSaved;
    else if(md>=4)s->refDrops+=md-4;
}
void* vkcf_gdf_begin(void* opaque,int intra,const int16_t* alpha,const int16_t* weight,const int32_t* bias,
                     const int8_t* lut,const int (*coords)[2]){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->mode<9||(s->mode>=44&&!s->combinedCdef())||s->failures)return nullptr;
    try{
        std::unique_lock<av2::FieldMutex> guard(s->fieldLock);
        if(s->failures)return nullptr;
        if(!s->gdf){
            auto t=vkcf_me_clock();
            if(s->mode>=11){
                if(!s->field)return nullptr;
                s->gdf=std::make_unique<av2::Gdf>(s->field->engine,2*s->field->plane,s->cacheGdf());
            }else{
                s->gpu=std::make_unique<compute::Search>(true,av2::Gdf::inBytes,av2::Gdf::outBytes);
                s->gdf=std::make_unique<av2::Gdf>(*s->gpu,0);
            }
            s->setup+=vkcf_me_clock()-t;
        }
        s->gdf->begin(intra!=0,alpha,weight,bias,lut,coords);
        ++s->gdfFrames;
        guard.release(); // same optimizing thread releases at vkcf_gdf_end
        return s;
    }catch(...){s->failed(__func__,__LINE__);return nullptr;}
}
int vkcf_gdf_frame(void* opaque,unsigned w,unsigned h,const uint16_t* guide,unsigned gs,
                   uint16_t* rec,unsigned rs,const uint16_t* src,unsigned ss,const uint16_t* above,
                   const uint16_t* below,unsigned bs,unsigned stripes){
    auto s=static_cast<Session*>(opaque);
    if(!s||!s->gdfPlanes||s->failures||!s->gdf)return 0;
    const auto t=vkcf_me_clock();
    const auto bytes=s->gdf->frame(w,h,guide,gs,rec,rs,src,ss,above,below,bs,stripes);
    s->gdfNs+=vkcf_me_clock()-t;
    if(!bytes)return 0;
    s->gdfPlaneBytes+=bytes;
    ++s->gdfPlanar;
    if(s->gdf->pc.guide==s->gdf->pc.rec)++s->gdfShared;
    // Audit must retain the CPU's boundary setup and scoring.
    return !s->auditGdf();
}
void vkcf_gdf_flush(void* opaque){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->failures||!s->gdf->count)return;
    try{
        auto t=vkcf_me_clock();
        auto n=s->gdf->count;
        auto diff=s->gdf->execute(s->auditGdf());
        if(s->gdf->pc.pitch)s->gdfFrameUnits+=n;
        s->gdfExec.add(t);
        s->gdfUnits+=n;
        if(s->auditGdf()){s->checks+=n;s->gdfChecks+=n;s->gdfErrors+=diff;s->errors+=diff;}
    }catch(...){s->failed(__func__,__LINE__);}
}
int vkcf_gdf_unit(void* opaque,unsigned w,unsigned h,const uint16_t* guide,unsigned gs,uint16_t* rec,unsigned rs,
                  const uint16_t* src,unsigned ss,uint16_t*const* lap,unsigned ls,const uint32_t* cls,unsigned cs,
                  int64_t* orig,int64_t* a,int64_t* b,int64_t* c,int64_t* d){
    auto s=static_cast<Session*>(opaque);
    if(!s||s->failures)return 0;
    try{
        if(s->gdf->count==av2::Gdf::capacity)vkcf_gdf_flush(opaque);
        if(s->failures)return 0;
        auto t=vkcf_me_clock();
        s->gdf->pack(w,h,guide,gs,rec,rs,src,ss,lap,ls,cls,cs,{orig,a,b,c,d});
        s->gdfNs+=vkcf_me_clock()-t;
        s->gdfPixels+=uint64_t(w)*h;
        return s->auditGdf()?0:1;
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_gdf_check(void* opaque,int64_t orig,const int64_t* flg){
    auto s=static_cast<Session*>(opaque);
    if(s&&s->auditGdf()&&!s->failures&&s->gdf->count)
        s->gdf->units[s->gdf->count-1].expected={orig,flg[0],flg[1],flg[2],flg[3]};
}
int vkcf_gdf_resident(void* opaque){
    auto s=static_cast<Session*>(opaque);
    return s&&s->cacheGdf()&&!s->failures;
}
int vkcf_gdf_apply(void* opaque,unsigned mode,unsigned scale,unsigned n,const int* flags,const int64_t* costs){
    auto s=static_cast<Session*>(opaque);
    if(!vkcf_gdf_resident(s))return 0;
    try{
        auto t=vkcf_me_clock();
        if(!s->gdf->apply(mode,scale,n,flags,costs))return 0;
        s->gdfApply.add(t);
        s->appliedUnits+=s->gdf->selected;
        s->appliedPixels+=s->gdf->selectedPixels;
        return int(s->gdfReuse);
    }catch(...){s->failed(__func__,__LINE__);return 0;}
}
void vkcf_gdf_publish(void* opaque){
    auto s=static_cast<Session*>(opaque);
    auto t=vkcf_me_clock();
    auto errors=s->gdf->publish(s->gdfReuse==2);
    if(s->gdfReuse==2){
        s->gdfCompared+=s->gdf->selectedPixels;
        s->checks+=s->gdf->selectedPixels;
        s->gdfMismatch+=errors;s->errors+=errors;
    }
    s->gdfPublish.add(t);
}
void vkcf_gdf_end(void* opaque){
    if(opaque){vkcf_gdf_flush(opaque);static_cast<Session*>(opaque)->fieldLock.unlock();}
}
void vkcf_me_search(void* opaque,vkcf_sad_cpu fn,uint8_t* src,uint32_t ss,uint8_t* ref,uint32_t rs,
                    uint32_t h,uint32_t w,uint64_t* sad,int16_t* x,int16_t* y,
                    uint32_t pitch,uint8_t skip,int16_t nx,int16_t ny){
    auto s=static_cast<Session*>(opaque);
    auto cpu=[&](){fn(src,ss,ref,rs,h,w,sad,x,y,pitch,skip,nx,ny);};
    if(!s||s->mode>=4||(!s->mode&&s->report.empty()))return cpu();
    auto timed=[&](){auto t=vkcf_me_clock();cpu();s->simd.add(t);return vkcf_me_clock()-t;};
    compute::Region r{src,ref,ss,pitch,w,h,pitch?rs/pitch:0,unsigned(nx),unsigned(ny),
                      unsigned(skip&&w==16&&h<=16)};
    // Keep the tiny pre-HME/HME0 windows and clipped SIMD tails in SVT.
    // In particular, AVX512's 16-wide search differs from the scalar grid.
    if((w!=32&&w!=64)||h%4||nx%8||!r.valid()||rs!=r.step*pitch){timed();return;}
    ++s->eligible;
    uint64_t work=uint64_t(w)*h*nx*ny;
    auto& b=s->buckets[work<65536?0:work<262144?1:work<1048576?2:work<4194304?3:4];
    // The 5070 Laptop trials showed no break-even point below 1M
    // pixel comparisons, even after excluding device initialization.
    bool automatic=s->mode==1;
    auto count=b.samples.load();
    bool sample=automatic&&count<13;
    if(!s->mode||s->failures||(automatic&&(work<1048576||b.errors||
       (!sample&&b.gpu.load()*10>=b.cpu.load()*9)))){timed();return;}
    // Do not stall other SVT workers behind pipeline initialization.
    if(sample && b.probing.test_and_set()){timed();return;}
    struct Release {
        Bucket* b;
        ~Release(){if(b)b->probing.clear();}
    } release{sample?&b:nullptr};
    auto t=vkcf_me_clock();
    try{if(!s->submit(r)){timed();return;}}catch(...){s->failed(__func__,__LINE__);timed();return;}
    auto elapsed=vkcf_me_clock()-t;
    auto dx=int16_t(r.index%r.nx),dy=int16_t(r.index/r.nx);
    if(s->mode==3||sample){
        auto reference=timed();
        ++s->checks;
        if(*sad!=r.cost||*x!=dx||*y!=dy){++s->errors;++b.errors;++s->widths[w];if(*sad!=r.cost)++s->diffCost;else ++s->diffVector;}
        if(count){b.cpu+=reference;b.gpu+=elapsed;}
        ++b.samples;
        return;
    }
    *sad=r.cost;*x=dx;*y=dy;
    ++s->used;
}
