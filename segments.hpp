#pragma once
#include "converter.hpp"
#include <future>
#include <process.h>

inline int writeFragment(const Options& o){
    auto path=o.dst;path+=L".units";
    require(o.dst.extension()==".266"&&!fs::exists(o.dst)&&!fs::exists(path),"Destino de segmento ocupado");
    auto enc=convert(o,o.mode=="vulkan",o.dst);
    json info={{"headers",enc.headers},{"first",enc.first},{"report",enc.report}};
    ofstream meta(path,ios::binary);
    meta<<info.dump()<<'\n';
    for(auto u:enc.units)meta<<u.bytes<<' '<<u.pts<<' '<<u.dts<<' '<<u.key<<'\n';
    meta.close();require(bool(meta),"Metadatos de segmento");
    return 0;
}
inline int spawnPart(const Options& o,const fs::path& path,double start,double seconds,int argc,wchar_t** argv){
    auto quote=[](const fs::path& p){return L"\""+p.wstring()+L"\"";};
    vector<wstring> args={quote(o.app),quote(o.src),quote(path)};
    for(int i=3;i<argc;i++){
        wstring k=argv[i];
        if(k==L"--segmentos"||k==L"--inicio"||k==L"--segundos"||k==L"--hilos"){++i;continue;}
        args.push_back(k);
    }
    args.insert(args.end(),{L"--parte",L"--inicio",to_wstring(start),L"--segundos",to_wstring(seconds),
        L"--hilos",to_wstring(max(1,o.threads/o.segments))});
    vector<const wchar_t*> ptr;
    for(auto& x:args)ptr.push_back(x.c_str());
    ptr.push_back(nullptr);
    return int(_wspawnv(_P_WAIT,o.app.c_str(),ptr.data()));
}
inline Encoded parallelEncode(const Options& o,const fs::path& folder,json& report,int argc,wchar_t** argv){
    auto begin=Clock::now();
    Input in(o.src);
    double dt=av_q2d(av_inv_q(in.fps)),tb=av_q2d(in.v->time_base);
    // Align to a real presentation timestamp. Allow reordering of initial packets.
    in.seek(o.start);
    int64_t first=INT64_MAX,total=0;
    Packet pkt;
    int rc=0;
    unsigned scanned=0;
    while((rc=av_read_frame(in.f,pkt.p))>=0){
        if(++scanned%4096==0)checkCancel();
        if(pkt.p->stream_index==in.v->index&&pkt.p->pts!=AV_NOPTS_VALUE&&
           (pkt.p->pts-in.origin)*tb+0.00051>=o.start){
            first=min(first,pkt.p->pts);++total;
        }
        av_packet_unref(pkt.p);
        if(o.seconds&&total>=64)break;
    }
    if(rc<0&&rc!=AVERROR_EOF)check(rc,"Inspeccion de segmentos");
    require(total>0,"Tramo vacio");
    if(o.seconds)total=llround(o.seconds/dt);
    require(total>=o.segments*2&&total<INT_MAX,"Duracion insuficiente o excesiva");
    Encoded result;result.first=(first-in.origin)*tb;result.raw=folder/"joined.266";
    vector<future<int>> workers;
    vector<fs::path> paths;
    for(int i=0;i<o.segments;i++){
        auto path=folder/("part"+to_string(i)+".266");
        int64_t base=total*i/o.segments,count=total*(i+1)/o.segments-base;
        // Leave a quarter frame for timestamp quantisation on subsequent seeks.
        double start=i?result.first+(base-0.25)*dt:o.start;
        double length=(!o.seconds&&i+1==o.segments)?0:count*dt;
        paths.push_back(path);
        workers.push_back(async(launch::async,[&,path,start,length]{return spawnPart(o,path,start,length,argc,argv);}));
    }
    bool ok=true;
    for(auto& f:workers)if(f.get()!=0)ok=false;
    require(ok,"Fallo un segmento. No se publica el MKV.");
    ofstream joined(result.raw,ios::binary);
    for(int i=0;i<o.segments;i++){
        auto p=paths[i];auto sidecar=p;sidecar+=L".units";
        ifstream meta(sidecar,ios::binary);string line;getline(meta,line);
        auto j=json::parse(line);
        auto headers=j.at("headers").get<vector<uint8_t>>();
        if(!i)result.headers=headers;
        require(headers==result.headers,"Cabeceras incompatibles entre segmentos");
        int64_t base=total*i/o.segments,count=total*(i+1)/o.segments-base;
        require(abs(j["first"].get<double>()-result.first-base*dt)<0.1*dt,"Discontinuidad entre segmentos");
        require(j["report"]["frames"].get<int>()==count,"Segmento incompleto");
        report["runs"].push_back(j["report"]);
        uint64_t bytes=0;
        for(int k=0;k<count;k++){
            Unit u{};
            require(bool(meta>>u.bytes>>u.pts>>u.dts>>u.key)&&u.bytes>0&&(k||u.key),"Inicio de segmento sin acceso aleatorio");
            u.pts+=base;u.dts+=base;
            require(result.units.empty()||u.dts>result.units.back().dts,"DTS de segmento incompatible");
            result.units.push_back(u);bytes+=u.bytes;
        }
        require(bytes==fs::file_size(p),"Segmento truncado");
        ifstream input(p,ios::binary);joined<<input.rdbuf();
        require(bool(joined),"Error al unir video");
    }
    joined.close();
    require(bool(joined)&&result.units.size()==size_t(total),"Fallo al cerrar video");
    double ms=elapsed(begin);
    report["parallel"]={{"segments",o.segments},{"wall_ms",ms},{"frames",total},{"fps",1000.0*total/ms}};
    return result;
}
