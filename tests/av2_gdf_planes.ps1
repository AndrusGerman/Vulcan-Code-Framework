$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
Assert-Av2GdfPlanes @{} 0
$rejected=0
foreach($mode in 1,2){
    $r=@{mode=$mode;frames=2;shared=1;units=4080;legacy_bytes=4080L*27968;
         uploaded_bytes=2L*3840*(2160*5+4*34*2)+8L*4080}
    $g=@{frames=2;units=4080;checked=4080*($mode-1);differences=0}
    $p=@{mode=71;gdf=$g;gdf_planes=$r;gdf_reuse=@{units=3000;staged_units=3000;staging_bytes=16777216}}
    Assert-Av2GdfPlanes $p $mode 3840 2160
    foreach($case in 'absent','missing','disabled','wrong','audit','differences','shared','legacy',
        'capacity','missingUnit','empty','columns','rows','storage','string','badCount','negative','total','over','bytes','partial'){
        $q=@{mode=71;gdf=$g.Clone();gdf_planes=$r.Clone();gdf_reuse=$p.gdf_reuse.Clone()}
        $w=3840;$h=2160;$expected=$mode
        switch($case){
            absent {$q.Remove('gdf_planes')}
            missing {$q.gdf_planes.Remove('shared')}
            disabled {$expected=0}
            wrong {$expected=3-$mode}
            audit {$q.gdf.checked++}
            differences {$q.gdf.differences=1}
            shared {$q.gdf_planes.shared=3}
            legacy {$q.gdf_planes.legacy_bytes++}
            capacity {$q.gdf_planes.frames=1}
            missingUnit {$q.gdf_planes.units--}
            empty {$q.gdf_planes.frames=0}
            columns {$w=3838}
            rows {$h=2162}
            storage {$q.gdf_planes.uploaded_bytes++}
            string {$q.gdf_planes.units='4080'}
            badCount {$q.gdf.units=4079}
            negative {$q.gdf_planes.shared=-1}
            total {$q.gdf.frames=1}
            over {$q.gdf_reuse.staged_units=3001}
            bytes {$q.gdf_reuse.staging_bytes=8192}
            partial {$q.gdf_reuse.staged_units=1}
        }
        try{Assert-Av2GdfPlanes $q $expected $w $h}catch{$rejected++;continue}
        throw "Accepted $case"
    }
}
"Rejected $rejected inconsistent GDF plane profiles"
