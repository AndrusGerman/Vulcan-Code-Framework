param([string]$AV2)
$ErrorActionPreference='Stop'
$codec="$AV2/Source/Lib/Codec"
# The worker owns this scratch only until its destructor. A PCS never retains
# an alias once the worker publishes the picture to CDEF.
Update-Source "$codec/dlf_process.h" '    struct macroblockd* dlf_xd;' @'
    struct macroblockd* dlf_xd;
    uint16_t* vkcf_backup[3];
    size_t vkcf_bytes[3];
'@
Update-Source "$codec/dlf_process.c" '    svt_aom_dlf_xd_free(obj->dlf_xd);' @'
    for(int i=0;i<3;i++)if(obj->vkcf_backup[i]){SVT_FREE(obj->vkcf_backup[i]);}
    svt_aom_dlf_xd_free(obj->dlf_xd);
'@
Update-Source "$codec/dlf_process.c" 'svt_aom_dlf_build_shadows(scs, pcs);' 'svt_aom_dlf_build_shadows(scs, pcs, context_ptr);'
Update-Source "$codec/dlf_process.c" '        svt_aom_dlf_free_shadows(pcs);' @'
        for(int i=0;i<3;i++){
            if(pcs->dlf_shadow_bak[i]==context_ptr->vkcf_backup[i])pcs->dlf_shadow_bak[i]=NULL;
        }
        svt_aom_dlf_free_shadows(pcs);
'@
Update-Source "$codec/deblocking_filter.h" 'svt_aom_dlf_build_shadows(struct SequenceControlSet* scs, PictureControlSet* pcs);' 'svt_aom_dlf_build_shadows(struct SequenceControlSet* scs, PictureControlSet* pcs, DlfContext* worker);'
$dlf="$codec/deblocking_filter.c"
Update-Source $dlf 'svt_aom_dlf_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {' 'svt_aom_dlf_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs, DlfContext* worker) {'
Update-Source $dlf '            SVT_CALLOC_NO_CHECK(pcs->dlf_shadow_bak[pli], 1, sz);
            dlf_load_plane(pcs->dlf_shadow_bak[pli], stride, height, recon_pic, pli, is_16bit);' @'
            if(is_16bit && vkcf_dlf_pool(owner)){
                uint16_t* slot=worker->vkcf_backup[pli];
                if(slot && worker->vkcf_bytes[pli]!=sz){
                    SVT_FREE(worker->vkcf_backup[pli]);
                    slot=NULL;
                }
                const int reuse=slot!=NULL;
                if(!slot){
                    SVT_CALLOC_NO_CHECK(worker->vkcf_backup[pli],1,sz);
                    worker->vkcf_bytes[pli]=sz;
                    slot=worker->vkcf_backup[pli];
                }
                if(reuse){
                    // Restore all halo samples that the plane load does not overwrite.
                    const int loaded=AOMMIN(stride,recon_pic->stride[pli]);
                    if(loaded<stride)for(int y=0;y<height;y++)
                        memset(slot+(size_t)y*stride+loaded,0,(stride-loaded)*sizeof(*slot));
                    memset(slot+(size_t)height*stride,0,(size_t)stride*DLF_SHADOW_PAD*sizeof(*slot));
                }
                pcs->dlf_shadow_bak[pli]=slot;
                vkcf_dlf_slot(owner,sz,reuse);
            }else{
                SVT_CALLOC_NO_CHECK(pcs->dlf_shadow_bak[pli], 1, sz);
            }
            dlf_load_plane(pcs->dlf_shadow_bak[pli], stride, height, recon_pic, pli, is_16bit);
'@
Update-Source $dlf '        SVT_FREE(pcs->dlf_shadow_bak[pli]);' '        if(pcs->dlf_shadow_bak[pli]){SVT_FREE(pcs->dlf_shadow_bak[pli]);}'
