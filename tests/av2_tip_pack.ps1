#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
Assert-Av2TipPack @{}
$bad=0
foreach($audit in $true,$false){
    foreach($case in 'ok','mode','frame','groups','cells','checked','wrong','errors','recon','blocks','gate','zero','fraction','missing','null'){
        $a=@{mode=1+[int]$audit;frames=2;cells=64800;groups=508;checked=64800*[int]$audit;errors=0}
        $p=@{tip_pack=$a;tip_gpu=@{mode=3;blocks=259200;compute=@{calls=2}};recon_gpu=@{mode=1;frames=2}}
        switch($case){
            mode {$a.mode=3-$a.mode}
            frame {$a.frames++}
            groups {$a.groups--}
            cells {$a.cells++}
            checked {$a.checked++}
            wrong {$p.tip_gpu.compute.calls++}
            errors {$a.errors++}
            recon {$p.recon_gpu.mode=2}
            blocks {$p.tip_gpu.blocks++}
            gate {$p.intra_gate=@{mode=1}}
            zero {$a.frames=0}
            fraction {$a.groups=508.1}
            missing {$a.Remove('checked')}
            null {$a.cells=$null}
        }
        try{Assert-Av2TipPack $p -Audit:$audit}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted TIP reduction $case"}
    }
}
"TIP reduction rejected $bad invalid traces"
