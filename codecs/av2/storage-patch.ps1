param([string]$AV2)
$ErrorActionPreference='Stop'
$enc="$AV2/Source/Lib/Globals/enc_handle.c"
$c="$AV2/Source/Lib/Codec"
$pic="$c/pic_buffer_desc.c"
$pcs="$c/pcs.c"
# Scope the optional allocator to fixed pool construction. Restore TLS on
# all ordinary SVT error returns and after deferred reference construction.
Update-Source $enc 'SVT_API SvtErrorType svt_av2_enc_init(SvtComponentType* svt_enc_component) {' @'
static SvtErrorType vkcf_pool_init(SvtComponentType* component);
SVT_API SvtErrorType svt_av2_enc_init(SvtComponentType* svt_enc_component) {
    EncHandle* h=svt_enc_component?(EncHandle*)svt_enc_component->p_component_private:NULL;
    void* owner=h && h->scs_instance && h->scs_instance->scs ?
        h->scs_instance->scs->static_config.vkcf_session:NULL;
    void* previous=vkcf_storage_scope(owner);
    SvtErrorType result=vkcf_pool_init(svt_enc_component);
    vkcf_storage_scope(previous);
    return result;
}
static SvtErrorType vkcf_pool_init(SvtComponentType* svt_enc_component) {
'@
Update-Source "$c/reference_object.c" '    const SvtErrorType err=svt_reference_object_ctor(obj,&pending->init);' @'
    void* previous=vkcf_storage_scope(session);
    const SvtErrorType err=svt_reference_object_ctor(obj,&pending->init);
    vkcf_storage_scope(previous);
'@
foreach($file in $pic,$pcs){
    Update-Source $file '#include "pic_buffer_desc.h"' @'
#include "pic_buffer_desc.h"
#include "vkcf_hooks.h"
#define VKCF_STORAGE(pointer,bytes,ordinary) do { \
    void* view=NULL; \
    if(vkcf_storage_take((bytes),&view)){ \
        (pointer)=view; SVT_CHECK_MEM(pointer); \
    }else{ ordinary; } \
} while(0)
'@
}
foreach($item in @(@('MALLOC',2),@('CALLOC',1))){
    $line="SVT_$($item[0])_ALIGNED_ARRAY(pic_buf->buffer_alloc, alloc_sz)"
    Update-Source $pic "$line;" "VKCF_STORAGE(pic_buf->buffer_alloc,alloc_sz,$line);" $item[1]
}
Update-Source $pic '    SVT_FREE_ALIGNED_ARRAY(obj->buffer_alloc);' '    if(!vkcf_storage_return(obj->buffer_alloc)){SVT_FREE_ALIGNED_ARRAY(obj->buffer_alloc);}else obj->buffer_alloc=NULL;' 2
Update-Source $enc '        SVT_FREE_ALIGNED_ARRAY(buf->buffer_alloc);' '        if(!vkcf_storage_return(buf->buffer_alloc)){SVT_FREE_ALIGNED_ARRAY(buf->buffer_alloc);}else buf->buffer_alloc=NULL;'
Update-Source $pic '        pool->backing = svt_aom_memalign(ALVALUE, total_size);' @'
        void* view=NULL;
        pool->backing=vkcf_storage_take(total_size,&view)?view:svt_aom_memalign(ALVALUE,total_size);
'@
Update-Source $pic '        svt_aom_free(pool->backing);' '        if(!vkcf_storage_return(pool->backing))svt_aom_free(pool->backing);'
function Set-PictureArray($field,$target,$op,$size){
    $pointer="${target}->$field"
    $line="SVT_${op}_ARRAY($pointer, $size)"
    $line=$line.Replace(", `n",",`n")
    Update-Source $pcs "$line;" "VKCF_STORAGE($pointer,sizeof(*$pointer)*($size),$line);"
    $out=if($target -eq 'mi_params'){"obj->mi_params->$field"}else{"obj->$field"}
    Update-Source $pcs "SVT_FREE_ARRAY($out);" "if(!vkcf_storage_return($out)){SVT_FREE_ARRAY($out);}else $out=NULL;"
}
foreach($name in 'mi_alloc','mi_alloc_sub'){Set-PictureArray $name 'mi_params' 'CALLOC' 'alloc_mi_size'}
foreach($name in 'mi_grid_base','submi_grid_base'){Set-PictureArray $name 'mi_params' 'CALLOC' 'mi_grid_size'}
Set-PictureArray 'coeff_buffer_tcoeff' 'object_ptr' 'MALLOC' 'MAX_MB_PLANE * plane_cnt'
Set-PictureArray 'coeff_buffer_eobs_bobs' 'object_ptr' 'MALLOC' 'MAX_MB_PLANE * 2 * txb_cnt'
Set-PictureArray 'coeff_buffer_entropy_ctx' 'object_ptr' 'MALLOC' 'MAX_MB_PLANE * txb_cnt'
Set-PictureArray 'tpl_frame.tpl_stats_ptr' 'object_ptr' 'MALLOC' "`n                         (uint32_t)((adaptive_picture_width_in_mb) * (adaptive_picture_height_in_mb))"
Set-PictureArray 'tpl_src_stats_buffer' 'object_ptr' 'MALLOC' "`n                             (uint32_t)picture_width_in_mb * (uint32_t)picture_height_in_mb"
Update-Source $pcs '        SVT_MALLOC_2D(object_ptr->me_results, sb_total_count, number_of_pus * max_cand_to_alloc);' @'
        SVT_MALLOC_ARRAY(object_ptr->me_results,sb_total_count);
        const size_t row=(size_t)number_of_pus*max_cand_to_alloc;
        VKCF_STORAGE(object_ptr->me_results[0],sizeof(**object_ptr->me_results)*row*sb_total_count,
                     SVT_MALLOC_ARRAY(object_ptr->me_results[0],row*sb_total_count));
        for(size_t k=1;k<sb_total_count;k++)object_ptr->me_results[k]=object_ptr->me_results[0]+k*row;
'@
Update-Source $pcs '    SVT_FREE_2D(obj->me_results);' @'
    if(obj->me_results && vkcf_storage_return(obj->me_results[0]))obj->me_results[0]=NULL;
    SVT_FREE_2D(obj->me_results);
'@
