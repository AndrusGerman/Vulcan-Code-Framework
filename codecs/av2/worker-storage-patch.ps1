param([string]$AV2)
$md="$AV2/Source/Lib/Codec/md_process.c"
# Preserve one private, zero-initialized slice per worker. The original
# destructor still releases any children inside av2x before the outer slice.
Update-Source $md '#include "md_process.h"' @'
#include "md_process.h"
#include "vkcf_hooks.h"
'@
function Set-WorkerStorage([string]$field,[int]$kind,[string]$count,[string]$allocation){
    $free="SVT_FREE_ARRAY(obj->$field);"
    $replacement=@"
{
        void* view=NULL;
        if(vkcf_frame_table(NULL,$kind,sizeof(*ctx->$field)*(size_t)($count),&view)){
            ctx->$field=view;
        }else{
            $allocation
        }
    }
"@
    Update-Source $md $allocation $replacement
    Update-Source $md $free "if(vkcf_storage_return(obj->$field)){obj->$field=NULL;}else{$free}"
}
Set-WorkerStorage rate_est_table 5 1 'SVT_CALLOC_ARRAY(ctx->rate_est_table, 1);'
Set-WorkerStorage mode_cache 6 mode_cache_size 'SVT_CALLOC_ARRAY(ctx->mode_cache, mode_cache_size);'
Set-WorkerStorage av2x 7 1 'SVT_CALLOC(ctx->av2x, 1, sizeof(*(ctx->av2x)));'
Set-WorkerStorage fast_cand_array 8 max_can_count 'SVT_MALLOC_ARRAY(ctx->fast_cand_array, max_can_count);'
