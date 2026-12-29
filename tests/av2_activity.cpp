#include "../codecs/av2/activity.hpp"
#include <iostream>
int main(){
    using vkcf::av2::Activity;
    Activity trace;
    if(trace.report().at("span_ms")!=0)return 1;
    constexpr uint64_t ms=1000000;
    // Submitted out of order. Two overlapping MD tasks, one CDEF task and
    // an overlapping lock/fence pair must not inflate the elapsed time.
    trace.record(3,4*ms,8*ms);
    trace.record(5,6*ms,12*ms);
    Activity::fence(&trace,2*ms,5*ms);
    trace.record(Activity::lockWait,ms,3*ms);
    trace.record(3,0,10*ms);
    Activity::fence(&trace,12*ms,14*ms);
    const auto report=trace.report();
    const auto& md=report.at("areas").at("mode_decision");
    const auto& bins=report.at("task_bins_ms");
    if(report.at("dropped")!=0 || report.at("span_ms")!=14 ||
       report.at("md_single_task_ms")!=4 || report.at("wait_union_ms")!=6 ||
       report.at("wait_without_md_ms")!=2 || report.at("intervals")!=6 ||
       md.at("count")!=2 || md.at("peak")!=2 || md.at("worker_ms")!=14 ||
       md.at("wall_ms")!=10 || md.at("alone_ms")!=6 ||
       bins.at("uncovered")!=2 || bins.at("one")!=6 || bins.at("two")!=4 ||
       bins.at("three_four")!=2){
        std::cerr<<report.dump(2)<<'\n';
        return 2;
    }
    const auto gap=trace.report(5*ms,12*ms).at("longest_queue_gap");
    const auto& parts=gap.at("areas");
    if(gap.at("ms")!=7||gap.at("uncovered_ms")!=0||gap.at("overlap_ms")!=4||
       parts.at("mode_decision").at("wall_ms")!=5||parts.at("mode_decision").at("worker_ms")!=8||
       parts.at("mode_decision").at("alone_ms")!=1||parts.at("cdef").at("alone_ms")!=2||
       parts.contains("submit_fence"))return 5;
    if(trace.report(12*ms,17*ms).at("longest_queue_gap").at("uncovered_ms")!=5)return 6;
    if(trace.report(5*ms,5*ms).contains("longest_queue_gap"))return 7;
    Activity mdTrace;
    // POC 7 overlaps itself, then a second picture, CDEF and a fence.
    mdTrace.record(3,3*ms,8*ms,7,2);
    mdTrace.record(3,0,6*ms,7,2);
    mdTrace.record(3,6*ms,10*ms,8,8);
    mdTrace.record(5,ms,2*ms);
    Activity::fence(&mdTrace,4*ms,5*ms);
    mdTrace.record(3,11*ms,13*ms,7,2);
    const auto a=mdTrace.report().at("md_frames");
    const auto& x=a.at("pictures").at(0);
    const auto& y=a.at("pictures").at(1);
    if(a.at("frames")!=2||a.at("invalid")!=0||a.at("multi_ms")!=2||
       a.at("multi_alone_ms")!=2||a.at("peak_frames")!=2||
       x.at("poc")!=7||x.at("peak_workers")!=2||x.at("wall_ms")!=10||
       x.at("tasks")!=3||x.at("worker_ms")!=13||x.at("unique_ms")!=8||
       x.at("alone_ms")!=7||x.at("alone_without_fence_ms")!=6||
       y.at("poc")!=8||y.at("unique_ms")!=2||y.at("layer")!=8||
       y.at("alone_without_fence_ms")!=2)return 8;
    if(mdTrace.report().at("md_frames")!=a)return 9;
    Activity adjacent;
    adjacent.record(3,0,ms,0,1);
    adjacent.record(3,ms,2*ms,1,1);
    if(adjacent.report().at("md_frames").at("peak_frames")!=1)return 10;
    adjacent.record(3,2*ms,3*ms,0,2);
    if(adjacent.report().at("md_frames").at("invalid")==0)return 11;
    trace.record(1,5,4);
    trace.record(Activity::fenceWait+1,4,6);
    trace.record(11,10*ms,13*ms);
    trace.record(16,13*ms,15*ms);
    const auto pipeline=trace.report();
    if(pipeline.at("task_bins_ms").at("uncovered")!=0 ||
       pipeline.at("areas").at("picture_decision").at("alone_ms")!=1 ||
       pipeline.at("areas").at("packetization").at("alone_ms")!=2 ||
       pipeline.at("wait_union_ms")!=6)return 4;
    return trace.report().at("dropped")==2?0:3;
}
