// Included in backend.cpp's private namespace. Each child reads a closed
// range of contiguous frames from one decoder and owns a separate session.
struct Av2Part {
    Pipe pipe;
    fs::path video,stats;
    uint64_t first=0;
    unsigned count=0;
    double launch=0,feed=0;
    ~Av2Part(){
        pipe.finish();
        error_code ec;
        if(!video.empty())fs::remove(video,ec);
        if(!stats.empty())fs::remove(stats,ec);
    }
};

// IVF is little-endian. This backend targets Windows x64. The number at
// offset 24 counts packets, not displayed pictures. A packet may show two.
struct Av2Assembler {
    ofstream out;
    uint64_t frames=0;
    uint32_t packets=0;
    char header[32]{};
    explicit Av2Assembler(const fs::path& dst):out(dst,ios::binary){
        require(out.good(),"AV2 output open");
    }
    void append(const Av2Part& part){
        require(part.first==frames&&part.count,"AV2 segment order");
        ifstream file(part.video,ios::binary);
        char h[32]{};
        require(file.read(h,32)&&!memcmp(h,"DKIF\0\0\x20\0AV02",12),"Bad AV2 segment header");
        if(!frames){
            memcpy(header,h,32);
            out.write(h,32);
        }else require(!memcmp(header,h,24)&&!memcmp(header+28,h+28,4),"Mismatched AV2 segment");
        uint32_t count;
        memcpy(&count,h+24,4);
        require(count&&count<=part.count&&count<=UINT32_MAX-packets,"AV2 packet count");
        vector<char> buf;
        uint64_t previous=0;
        for(uint32_t i=0;i<count;i++){
            uint32_t size;
            uint64_t pts;
            require(file.read(reinterpret_cast<char*>(&size),4)&&size&&size<=128u*1024*1024&&
                    file.read(reinterpret_cast<char*>(&pts),8),"Corrupt AV2 packet");
            require(pts<part.count&&(i?pts>previous:pts==0),"AV2 presentation order");
            previous=pts;
            pts+=frames;
            buf.resize(size);
            require(bool(file.read(buf.data(),size)),"Short AV2 packet");
            out.write(reinterpret_cast<const char*>(&size),4);
            out.write(reinterpret_cast<const char*>(&pts),8);
            out.write(buf.data(),size);
            require(out.good(),"AV2 packet write");
        }
        require(file.peek()==EOF&&!file.bad(),"Extra AV2 payload");
        frames+=part.count;
        packets+=count;
    }
    void finish(){
        require(packets&&frames,"Empty AV2 stream");
        out.seekp(24);
        out.write(reinterpret_cast<const char*>(&packets),4);
        out.close();
        require(out.good(),"AV2 output close");
    }
};

template<class Next,class Check,class Command>
void av2Segments(unsigned chunk,unsigned slots,unsigned mode,unsigned lp,const fs::path& exe,
                 const fs::path& dir,const fs::path& tmp,const fs::path& stats,
                 const vector<int16_t>& pixels,uint64_t goal,bool profile,
                 Next next,Check check,Command command){
    using Timer=std::chrono::steady_clock;
    auto begin=Timer::now();
    auto now=[&]{return std::chrono::duration<double,std::milli>(Timer::now()-begin).count();};
    using Json=nlohmann::json;
    deque<unique_ptr<Av2Part>> jobs;
    Json parts=Json::array();
    uint64_t sent=0;
    unsigned launched=0,peak=0,throttled=0;
    const size_t bytes=pixels.size()*sizeof(int16_t);
    using Budget=vkcf::av2::SegmentMemory;
    Budget budget(bytes,lp);
    auto measure=[&](HANDLE child,Budget::Use& current){
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb=sizeof(counters);
        if(!K32GetProcessMemoryInfo(child,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters)))
            return false;
        current={counters.WorkingSetSize,counters.PrivateUsage};
        budget.observe({counters.PeakWorkingSetSize,counters.PeakPagefileUsage});
        return true;
    };
    double decodeMs=0,feedMs=0,waitMs=0,cpuMs=0;
    Av2Assembler joined(tmp);
    auto collect=[&]{
        check();
        auto& job=*jobs.front();
        Budget::Use usage{};
        double wait=now();
        for(;;){
            measure(job.pipe.process,usage);
            auto result=WaitForSingleObject(job.pipe.process,500);
            if(result==WAIT_OBJECT_0)break;
            require(result==WAIT_TIMEOUT,"AV2 segment wait");
            check();
        }
        wait=now()-wait;
        waitMs+=wait;
        DWORD rc=1;
        require(GetExitCodeProcess(job.pipe.process,&rc)&&!rc,"AV2 segment failed");
        Json metrics;
        {ifstream report(job.stats);report>>metrics;}
        validateAv2(metrics,mode);
        auto packets=joined.packets;
        joined.append(job);
        double used=0,span=0;
        FILETIME birth{},exitTime{},kernel{},user{};
        if(GetProcessTimes(job.pipe.process,&birth,&exitTime,&kernel,&user)){
            auto ticks=[](FILETIME v){return (uint64_t(v.dwHighDateTime)<<32)|v.dwLowDateTime;};
            used=(ticks(kernel)+ticks(user))/1e4;
            if(ticks(exitTime)>ticks(birth))span=(ticks(exitTime)-ticks(birth))/1e4;
        }
        cpuMs+=used;
        if(profile){
            parts.push_back({{"first",job.first},{"frames",job.count},{"packets",joined.packets-packets},
                             {"started_ms",job.launch},{"span_ms",span},{"child_cpu_ms",used},
                             {"feed_ms",job.feed},{"wait_ms",wait},{"metrics",std::move(metrics)}});
        }
        cout<<"AV2 segment | "<<job.first<<" + "<<job.count<<" | "<<joined.frames<<" frames"<<endl;
        jobs.pop_front();
    };
    auto launch=[&]{
        while(!jobs.empty()){
            if(jobs.size()>=slots){collect();continue;}
            MEMORYSTATUSEX m{};m.dwLength=sizeof(m);
            Budget::Use current[4]{};
            bool measured=jobs.size()<=4;
            for(unsigned i=0;measured&&i<jobs.size();i++)
                measured=measure(jobs[i]->pipe.process,current[i]);
            if(!measured||!GlobalMemoryStatusEx(&m)||
               !budget.allows({m.ullAvailPhys,m.ullAvailPageFile},unsigned(jobs.size()),current)){
                ++throttled;
                collect();
                continue;
            }
            break;
        }
        check();
        auto part=make_unique<Av2Part>();
        const auto base=L"part-"+to_wstring(launched++);
        part->video=dir/(base+L".ivf");
        part->stats=dir/(base+L".json");
        part->first=sent;
        part->launch=now();
        part->pipe.launch(exe,command(part->stats,part->video));
        jobs.push_back(std::move(part));
        peak=std::max(peak,unsigned(jobs.size()));
    };
    auto send=[&](const int16_t* buf){
        check();
        auto& part=*jobs.back();
        auto start=now();
        part.pipe.write(buf,bytes);
        const auto spent=now()-start;
        part.feed+=spent;feedMs+=spent;
        ++part.count;++sent;
    };
    // Hold only the start of the next segment. A short final tail belongs
    // to the preceding child, avoiding a standalone intra-only GPU job.
    constexpr unsigned minimum=16;
    vector<int16_t> ahead;
    unsigned held=0;
    for(;;){
        double start=now();
        bool ready=next();
        decodeMs+=now()-start;
        if(!ready)break;
        check();
        if(jobs.empty())launch();
        if(jobs.back()->count<chunk){
            send(pixels.data());
        }else{
            if(ahead.empty())ahead.resize(pixels.size()*minimum);
            memcpy(ahead.data()+size_t(held++)*pixels.size(),pixels.data(),bytes);
            if(held==minimum){
                jobs.back()->pipe.seal();
                launch();
                for(unsigned k=0;k<held;k++)send(ahead.data()+size_t(k)*pixels.size());
                held=0;
            }
        }
    }
    require(!jobs.empty()&&(!goal||sent+held==goal),"AV2 input ended early");
    for(unsigned k=0;k<held;k++)send(ahead.data()+size_t(k)*pixels.size());
    jobs.back()->pipe.seal();
    while(!jobs.empty())collect();
    joined.finish();
    require(joined.frames==sent,"AV2 segment total");
    double elapsed=now();
    if(profile){
        Json j={{"schema",3},{"mode",mode},{"segments",std::move(parts)},{"frames",sent},
                {"packets",joined.packets},{"chunk",chunk},{"workers",slots},{"peak_pending",peak},
                {"memory_throttles",throttled},{"estimated_ram_bytes",budget.ram},
                {"estimated_commit_bytes",budget.commit},{"lp",lp},{"host_timing",{{"decode_ms",decodeMs},{"feed_ms",feedMs},
                {"wait_ms",waitMs},{"child_cpu_ms",cpuMs},{"child_cores",cpuMs/elapsed},{"span_ms",elapsed}}}};
        ofstream report(stats);
        report<<j.dump(2)<<'\n';
        report.close();
        require(report.good(),"AV2 segment report write");
    }
}
