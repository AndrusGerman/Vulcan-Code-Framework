#pragma once
#include "converter.hpp"

// Measure complete conversions of the same bounded prefix. Changing VVenC
// thread count can change the stream, so all candidates use the supplied count.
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
    Choice c[]={{"cpu",baseline,false},{"cpu-simd",fast,false},{"vulkan",fast,true}};
    string expected;
    json rows=json::array();
    for(int r=0;r<request.repeat;r++){
        for(int pos=0;pos<3;pos++){
            int i=r%2?2-pos:pos;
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
    for(int i=0;i<3;i++){
        auto& a=c[i];
        json row={{"name",a.name},{"times_ms",a.times},{"rejected",a.rejected}};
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
    cout<<"Seleccionado "<<winner.name<<" "<<lowest<<" ms"<<endl;
    if(request.seconds==sample.seconds)return std::move(winner.result);
    winner.opt.seconds=request.seconds;
    return convert(winner.opt,winner.gpu,folder/"final.266");
}
