#pragma once
#include "converter.hpp"

// Measure complete conversions of the same bounded prefix. Changing VVenC
// thread count may change the stream. Require identical sample hashes.
inline Encoded tune(const Options& request,const fs::path& folder,json& report){
    auto start=Clock::now();
    auto sample=request;
    sample.seconds=request.seconds>0?min(4.,request.seconds):4.;
    struct Choice {
        string name;
        Options opt;
        bool gpu;
        vector<double> times;
        Encoded result;
        string rejected;
    };
    auto baseline=sample;
    baseline.pipeline=baseline.fastRaster=false;
    auto fast=sample;
    fast.pipeline=true;fast.fastRaster=!sample.tz;
    vector<Choice> c={{"cpu",baseline,false},{"cpu-simd",fast,false},{"vulkan",fast,true}};
    if(request.tuneRTX){
        // Compare bounded memory and scheduling profiles on the real input.
        auto compact=fast;
        compact.buffers=2;
        compact.threads=max(1,min(8,fast.threads/2));
        c.push_back({"cpu-compact",compact,false});
        auto grid=fast;
        grid.tz=grid.hierarchy=true;
        grid.fastRaster=grid.dynamicMode=false;
        grid.frac=grid.dmvr=grid.transform=grid.transform16=grid.transform32=0;
        grid.alf=grid.sao=grid.offset=grid.pyramid=0;
        grid.fuse=false;grid.subpel=0;
        grid.resident=false;
        grid.tzMin=128;grid.tzLimit=0;grid.perPicture=32;
        grid.buffers=2;grid.batch=2;
        c.push_back({"tz-compact",grid,true});
        grid.tzMin=1024;grid.buffers=4;grid.slots=2;grid.batch=4;
        c.push_back({"tz-dual",grid,true});
        grid.slots=1;grid.tzMin=128;grid.batch=16;grid.buffers=3;
        grid.frameLimit=request.frameLimit?request.frameLimit:min(4,request.threads);
        grid.fuse=grid.dynamicMode=true;
        grid.subpel=grid.transform=grid.transform16=128;
        c.push_back({"ctu-mctf",grid,true});
    }
    int choices=int(c.size());
    // Store the winning preset only. Never load paths or commands from a profile.
    fs::path cache;
    if(!request.noCache)try{
        const auto& o=request;
        auto stamp=[](const fs::path& p){
            error_code ec;auto t=fs::last_write_time(p,ec);return ec?int64_t(0):int64_t(t.time_since_epoch().count());
        };
        auto env=[](const char* key){const char* v=getenv(key);return string(v?v:"");};
        json key={o.src.u8string(),fs::file_size(o.src),stamp(o.src),stamp(o.app),
            env("PROCESSOR_IDENTIFIER"),env("COMPUTERNAME"),stamp(L"C:/Windows/System32/nvcuda.dll"),
            env("VV_TZ_FENCE"),env("VV_TZ_PORTABLE"),o.tuneRTX,o.start,sample.seconds,o.qp,o.threads,o.preset,o.profile,o.nvdec,o.vkdecode,
            o.classic,o.dynamicMode,o.resident,o.filterAudit,o.tz,o.tzMin,o.perPicture,o.tzLimit,o.slots,o.hierarchy,o.audit,
            o.pyramid,o.frameLimit,o.stripes,o.narrow,o.fuse,o.subpel,o.frac,o.dmvr,o.transform,o.transform16,o.transform32,o.alf,o.offset,o.sao};
        string bytes=key.dump();
        unique_ptr<AVSHA,decltype(&av_free)> h(av_sha_alloc(),av_free);
        if(!h)throw bad_alloc();
        av_sha_init(h.get(),256);av_sha_update(h.get(),reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size());
        uint8_t digest[32];av_sha_final(h.get(),digest);
        ostringstream id;for(auto b:digest)id<<hex<<setw(2)<<setfill('0')<<int(b);
        cache=o.app.parent_path()/"profiles"/(id.str()+".json");
        if(!o.refresh&&fs::exists(cache)&&fs::file_size(cache)<65536){
            ifstream in(cache);json saved;in>>saved;
            for(auto& a:c)if(saved.at("selected")==a.name && saved.at("candidates").is_array() &&
                saved.at("reference_sha256").is_string()){
                auto chosen=a.opt;chosen.seconds=request.seconds;
                auto hit=convert(chosen,a.gpu,folder/"cached.266");
                if(request.seconds==sample.seconds&&hit.hash!=saved["reference_sha256"])break;
                saved["cache_hit"]=true;saved["calibration_ms"]=0.;
                report["tuning"]=saved;
                cout<<"Perfil reutilizado "<<a.name<<endl;
                return hit;
            }
        }
    }catch(const exception& ex){cerr<<"Perfil descartado: "<<ex.what()<<endl;}
    string expected;
    json rows=json::array();
    for(int r=0;r<request.repeat;r++){
        for(int pos=0;pos<choices;pos++){
            int i=r%2?choices-1-pos:pos;
            auto& a=c[i];
            if(!a.rejected.empty())continue;
            cout<<"Auto "<<a.name<<" "<<r+1<<endl;
            try{
                a.result=convert(a.opt,a.gpu,folder/(a.name+".266"));
                if(expected.empty())expected=a.result.hash;
                if(a.result.hash!=expected){
                    a.rejected="Flujo diferente a la referencia";
                    continue;
                }
                a.times.push_back(a.result.report["wall_ms"].get<double>());
            }catch(const std::exception& error){
                if(i==0)throw;
                a.rejected=error.what();
            }
        }
    }
    int best=0;
    double lowest=1e100;
    for(int i=0;i<choices;i++){
        auto& a=c[i];
        json row={{"name",a.name},{"threads",a.opt.threads},{"buffers",a.opt.pipeline?a.opt.buffers:0},
                  {"min_grid",a.opt.tz?a.opt.tzMin:0},{"batch_limit",a.opt.tz?a.opt.batch:0},{"slots",a.opt.tz?a.opt.slots:0},{"times_ms",a.times},{"rejected",a.rejected}};
        if(a.rejected.empty()&&a.times.size()==size_t(request.repeat)){
            auto t=a.times;
            sort(t.begin(),t.end());
            double mid=(t[t.size()/2]+t[(t.size()-1)/2])/2;
            row["median_ms"]=mid;
            if(mid<lowest){best=i;lowest=mid;}
        }
        rows.push_back(row);
    }
    require(lowest<1e100,"Sin candidato reproducible");
    auto& winner=c[best];
    report["tuning"]={{"selected",winner.name},{"sample_seconds",sample.seconds},
        {"candidates",rows},{"calibration_ms",elapsed(start)},{"reference_sha256",expected}};
    report["tuning"]["cache_hit"]=false;
    if(!cache.empty())try{
        fs::create_directories(cache.parent_path());
        auto staging=cache;
        // Use a sibling for the atomic rename even when output is on another disk.
        staging+=to_string(Clock::now().time_since_epoch().count())+".tmp";
        ofstream file(staging);file<<report["tuning"].dump(2);file.close();
        if(file)fs::rename(staging,cache);
    }catch(const exception& e){cerr<<"Perfil sin guardar: "<<e.what()<<endl;}
    cout<<"Seleccionado "<<winner.name<<" "<<lowest<<" ms"<<endl;
    if(request.seconds==sample.seconds)return std::move(winner.result);
    winner.opt.seconds=request.seconds;
    return convert(winner.opt,winner.gpu,folder/"final.266");
}
