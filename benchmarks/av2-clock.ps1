# Observe wall-clock discontinuities without changing the user's power plan.
# A long scheduling stall can also trigger this check. Never subtract it from
# the measured time or replace the sample with a selectively timed retry.
if(-not ('VkcfBench.ClockGuard' -as [type])){
Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
namespace VkcfBench {
    public sealed class ClockGuard : IDisposable {
        [DllImport("kernel32.dll")]
        private static extern bool QueryUnbiasedInterruptTime(out ulong ticks);
        [StructLayout(LayoutKind.Sequential, Size=12)]
        private struct Power { public byte Line; }
        [DllImport("kernel32.dll")]
        private static extern bool GetSystemPowerStatus(out Power power);
        private static int Line(){
            Power status;
            return GetSystemPowerStatus(out status)?status.Line:255;
        }
        private readonly object sync=new object();
        private readonly Timer timer;
        private readonly long start;
        private readonly ulong awake;
        private long last;
        private bool done;
        public double MaxGapMs {get;private set;}
        public double SuspendedMs {get;private set;}
        public int PowerLine {get;private set;}
        public bool Changed {get;private set;}
        public bool Valid {get{return done && !Changed && MaxGapMs<5000 && SuspendedMs<1000;}}
        public ClockGuard(){
            if(!QueryUnbiasedInterruptTime(out awake))throw new InvalidOperationException("Active system clock unavailable");
            PowerLine=Line();
            start=last=Stopwatch.GetTimestamp();
            timer=new Timer(Sample,null,250,250);
        }
        private void Sample(object state){
            lock(sync){
                if(done)return;
                if(Line()!=PowerLine)Changed=true;
                long now=Stopwatch.GetTimestamp();
                MaxGapMs=Math.Max(MaxGapMs,(now-last)*1000.0/Stopwatch.Frequency);
                last=now;
            }
        }
        public void Dispose(){
            lock(sync){
                if(done)return;
                Sample(null);
                done=true;
                timer.Dispose();
                ulong end;
                if(!QueryUnbiasedInterruptTime(out end) || end<awake)
                    throw new InvalidOperationException("Active system clock regressed");
                SuspendedMs=Math.Max(0,(last-start)*1000.0/Stopwatch.Frequency-(end-awake)/10000.0);
            }
        }
    }
}
'@
}
function Assert-Av2Timing([string]$Directory){
    if(Test-Path -LiteralPath "$Directory/timing-invalid.json"){
        throw "Interrupción en la serie $Directory. Se conservan los resultados de calidad."
    }
    $line=$null
    $timings=@(Import-Csv -LiteralPath "$Directory/times.csv")
    if(!$timings.Count){throw "Registro de tiempos vacío en $Directory"}
    foreach($sample in $timings){
        if($sample.powerLine -notin '0','1','255' -or ($null -ne $line -and $line -ne $sample.powerLine)){
            throw "Cambio de alimentación o sin registro en $Directory"
        }
        $line=$sample.powerLine
        if($sample.timingValid -ne 'True' -or [string]::IsNullOrWhiteSpace($sample.watchdogGapMs) -or
           [string]::IsNullOrWhiteSpace($sample.suspendedMs) -or [double]$sample.watchdogGapMs -lt 0 -or [double]$sample.suspendedMs -lt 0 -or
           ![double]::IsFinite([double]$sample.watchdogGapMs) -or ![double]::IsFinite([double]$sample.suspendedMs) -or
           [double]$sample.watchdogGapMs -ge 5000 -or [double]$sample.suspendedMs -ge 1000){
            throw "Medición interrumpida o sin comprobación de reloj en $Directory"
        }
    }
}
