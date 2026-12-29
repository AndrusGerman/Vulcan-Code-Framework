param([string]$AV2)
$ErrorActionPreference='Stop'
# Keep the stage indices in sync with Session::report. Each nested observation
# belongs to the enclosing SVT task and must not increase the task count.
$sites=[ordered]@{
    'dlf_process.c'=@(
        'svt_aom_dlf_build_shadows(scs, pcs);',
        'svt_av2_dlf_search(pcs, context_ptr->dlf_xd);',
        'svt_av2_dlf_frame(scs, pcs, context_ptr->dlf_xd);',
        'svt_aom_cdef_build_shadows(scs, pcs);')
    'cdef_process.c'=@(
        'svt_av2_cdef_search(scs, pcs, dlf_results->segment_index, context_ptr->cdef_xd);',
        'svt_av2_cdef_finish(pcs);',
        'svt_av2_cdef_frame(scs, pcs, context_ptr->cdef_xd);',
        'svt_av2_ccso_search_and_frame(scs, pcs, context_ptr->cdef_xd);')
    'rest_process.c'=@(
        'svt_aom_lr_build_shadows(scs, pcs);',
        'svt_av2_gdf_prepare(scs, pcs);',
        'svt_av2_lr_search(scs, pcs);',
        'svt_av2_lr_frame(scs, pcs);',
        'svt_av2_gdf_search(scs, pcs);',
        'svt_av2_gdf_frame(scs, pcs);')
}
$stage=13
foreach($file in $sites.Keys){
    foreach($call in $sites[$file]){
        Update-Source "$AV2/Source/Lib/Codec/$file" $call "{ uint64_t t0_vkcf=vkcf_me_clock(); $call vkcf_me_time(vkcf_owner,$stage,t0_vkcf); }"
        $stage++
    }
}
