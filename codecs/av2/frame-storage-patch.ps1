param([string]$AV2)
$c="$AV2/Source/Lib/Codec"
$pcs="$c/pcs.c"
# Use the same ownership test both on constructor failure and on normal teardown.
# All allocations represent a whole picture slot, never a single frame's scratch.
function Set-FrameTable($field,$alloc,$free,$category){
    $ptr="object_ptr->$field"
    $size="sizeof(*$ptr)"
    $bytes=switch($field){
        'md_rate_est_ctx' {$size}
        'ref_mv_bank_array' {"$size * all_sb"}
        'warp_param_bank_array' {"$size * all_sb"}
        'vkcf_map' {"$size * object_ptr->vkcf_capacity"}
        default {if($field.StartsWith('mse_seg')){"$size * object_ptr->b64_total_count"}else{"$size * mem_size"}}
    }
    $dtor=if($field -eq 'vkcf_map'){"owner->$field"}else{"obj->$field"}
    $replace=@"
{
            void* view=NULL;
            if(vkcf_frame_table(NULL,$category,$bytes,&view)){
                $ptr=view;
            }else{
                $alloc
            }
        }
"@
    Update-Source $pcs $alloc $replace
    Update-Source $pcs $free "if(vkcf_storage_return($dtor)){$dtor=NULL;}else{$free}"
}
# This SVT version has no reader of the legacy CDEF direction array. Fail the
# source patch if any new consumer appears, including in a different file.
$users=Get-ChildItem -LiteralPath "$AV2/Source/Lib" -Recurse -File -Include '*.c','*.h','*.cpp' |
    Select-String -SimpleMatch 'cdef_dir_data'
if(@($users).Count -ne 3 -or @($users|Where-Object {$_.Filename -notin 'pcs.c','pcs.h'}).Count){
    throw 'CDEF direction storage usage changed'
}
Update-Source $pcs '    SVT_MALLOC_ARRAY(object_ptr->cdef_dir_data, object_ptr->b64_total_count);' @'
    object_ptr->cdef_dir_data=NULL;
    if(!vkcf_frame_table(NULL,0,sizeof(*object_ptr->cdef_dir_data)*object_ptr->b64_total_count,NULL)){
        SVT_MALLOC_ARRAY(object_ptr->cdef_dir_data, object_ptr->b64_total_count);
    }
'@
Set-FrameTable 'tpl_mvs' 'SVT_CALLOC(object_ptr->tpl_mvs, 1, mem_size * sizeof(*object_ptr->tpl_mvs));' 'SVT_FREE(obj->tpl_mvs);' 1
foreach($f in 'id_offset_map[rf]','blk_id_map[k][rf]'){
    Set-FrameTable $f "SVT_MALLOC(object_ptr->$f, mem_size * sizeof(*object_ptr->$f));" "SVT_FREE(obj->$f);" 1
}
foreach($f in 'ref_mv_bank_array','warp_param_bank_array'){
    Set-FrameTable $f "SVT_MALLOC_ARRAY(object_ptr->$f, all_sb);" "SVT_FREE_ARRAY(obj->$f);" 2
}
foreach($f in 'mse_seg[0]','mse_seg[1]'){
    Set-FrameTable $f "SVT_MALLOC_ARRAY(object_ptr->$f, object_ptr->b64_total_count);" "SVT_FREE_ARRAY(obj->$f);" 2
}
Set-FrameTable 'md_rate_est_ctx' 'SVT_MALLOC_ARRAY(object_ptr->md_rate_est_ctx, 1);' 'SVT_FREE_ARRAY(obj->md_rate_est_ctx);' 2
Set-FrameTable 'vkcf_map' 'SVT_MALLOC(object_ptr->vkcf_map, object_ptr->vkcf_capacity * sizeof(uint32_t));' 'SVT_FREE(owner->vkcf_map);' 3

# Open motion analysis can request a larger map after construction.
# Expand it once per slot, preserving ownership even on heap fallback.
Update-Source "$c/resource_coordination_process.c" '                    SVT_MALLOC(expanded,(size_t)words*sizeof(uint32_t));
                    SVT_FREE(pcs->vkcf_map);' @'
                    void* view=NULL;
                    if(vkcf_frame_table(scs->static_config.vkcf_session,3,(size_t)words*sizeof(*expanded),&view)){
                        expanded=view;
                    }else{
                        SVT_MALLOC(expanded,(size_t)words*sizeof(*expanded));
                    }
                    if(!vkcf_storage_return(pcs->vkcf_map)){SVT_FREE(pcs->vkcf_map);}
'@

# Entropy coding holds pointers to these chunks until the frame is done.
# Each SB owns its own slots and the per-session allocator never moves them.
Update-Source "$c/coding_loop.c" '#include "rd_cost.h"' "#include `"rd_cost.h`"`n#include `"vkcf_hooks.h`""
Update-Source "$c/coding_loop.c" '        SVT_MALLOC_ARRAY(sb->final_blk_chunk[chunk], FINAL_BLK_CHUNK_SIZE);' @'
        void *view=NULL;
        if(sb->pcs && sb->pcs->scs &&
           vkcf_frame_table(sb->pcs->scs->static_config.vkcf_session,4,
                            sizeof(*sb->final_blk_chunk[chunk])*FINAL_BLK_CHUNK_SIZE,&view)){
            sb->final_blk_chunk[chunk]=view;
        }else{
            SVT_MALLOC_ARRAY(sb->final_blk_chunk[chunk], FINAL_BLK_CHUNK_SIZE);
        }
'@
Update-Source "$c/coding_unit.c" '#include "pcs.h"' "#include `"pcs.h`"`n#include `"vkcf_hooks.h`""
Update-Source "$c/coding_unit.c" '        SVT_FREE_ARRAY(obj->final_blk_chunk[i]);' @'
        if(vkcf_storage_return(obj->final_blk_chunk[i]))obj->final_blk_chunk[i]=NULL;
        else {SVT_FREE_ARRAY(obj->final_blk_chunk[i]);}
'@
