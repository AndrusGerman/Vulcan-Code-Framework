param([string]$AV2)
$path="$AV2/Source/Lib/Codec/enc_cdef.c"
Update-Source $path 'void svt_aom_cdef_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {' @'
static int vkcf_view_ok(const PictureBufferDesc* pic, unsigned w) {
    if (!pic || pic->stride[1]!=pic->stride[2]) return 0;
    for (int p=0;p<3;p++)
        if (!pic->buffer[p] || ((uintptr_t)pic->buffer[p]&1u) || pic->stride[p]<(w>>(p!=0))) return 0;
    return 1;
}

// Only the map is owned in this layout. The other five shadow slots stay null.
// Never put a borrowed buffer into a slot released by svt_aom_cdef_free_shadows.
static int vkcf_view_active(const PictureControlSet* pcs) {
    return pcs->cdef_shadow_recon[0] && !pcs->cdef_shadow_src[0] && !pcs->cdef_shadow_recon[1];
}
static void vkcf_view_wrap(YV12_BUFFER_CONFIG* y, PictureControlSet* pcs, int source,
                           int num_planes, int mi_cols, int mi_rows) {
    AV2_COMMON* cm=pcs->ppcs->av2_cm;
    if (!vkcf_view_active(pcs)) {
        cdef_wrap_yv12(y,cm,source?pcs->cdef_shadow_src:pcs->cdef_shadow_recon,num_planes,mi_cols,mi_rows);
        return;
    }
    PictureBufferDesc* pic=pcs->input_frame16bit;
    if (!source) svt_aom_get_recon_pic(pcs,&pic,true);
    uint16_t* buffers[3];
    for (int p=0;p<3;p++) buffers[p]=(uint16_t*)pic->buffer[p];
    cdef_wrap_yv12(y,cm,buffers,3,mi_cols,mi_rows);
    y->strides[0]=pic->stride[0];
    y->strides[1]=pic->stride[1];
}

void svt_aom_cdef_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {
'@
Update-Source $path '        SVT_MALLOC_NO_CHECK(pcs->cdef_shadow_recon[pli], sz+extra);' @'
        // DLF owns both pictures until the segment barrier. CCSO needs the packed shadows.
        void* owner=scs->static_config.vkcf_session;
        if (chroma && is_16bit && vkcf_cdef_direct(owner)) {
            if (!ppcs->ccso_ctrls.enabled && !(map_width&15u) &&
                vkcf_view_ok(input_pic,map_width) && vkcf_view_ok(recon_pic,map_width)) {
                for (int p=0;p<3;p++) {
                    pcs->cdef_shadow_recon[p]=NULL;
                    pcs->cdef_shadow_src[p]=NULL;
                }
                SVT_MALLOC_NO_CHECK(pcs->cdef_shadow_recon[0],extra);
                if (pcs->cdef_shadow_recon[0]) {
                    VkcfCdefUv uv={0};
                    uv.u=(uint16_t*)recon_pic->buffer[1];uv.v=(uint16_t*)recon_pic->buffer[2];
                    uv.u_src=(uint16_t*)input_pic->buffer[1];uv.v_src=(uint16_t*)input_pic->buffer[2];
                    uv.mask=ppcs->cdef_search_ctrls.cand_mask[1];
                    uv.source_stride=input_pic->stride[0];
                    uv.uv_stride=recon_pic->stride[1];
                    uv.uv_source_stride=input_pic->stride[1];
                    uint32_t* map=(uint32_t*)pcs->cdef_shadow_recon[0];
                    map[0]=vkcf_cdef_dispatch(owner,(uint16_t*)recon_pic->buffer[0],recon_pic->stride[0],
                        map_width,height,map+1,(uint16_t*)input_pic->buffer[0],ppcs->cdef_search_ctrls.cand_mask[0],
                        3+(clamp(av2cm->quant_params.base_qindex-2*MAXQ_OFFSET,0,255)>>6),&uv);
                    vkcf_cdef_saved(owner,map_width,height,1);
                    return;
                }
            }
            vkcf_cdef_saved(owner,map_width,height,0);
        }
        SVT_MALLOC_NO_CHECK(pcs->cdef_shadow_recon[pli], sz+extra);
'@
Update-Source $path 'cdef_wrap_yv12(&recon16, av2cm, pcs->cdef_shadow_recon, num_planes, mi_cols, mi_rows);' 'vkcf_view_wrap(&recon16,pcs,0,num_planes,mi_cols,mi_rows);'
Update-Source $path '    // 3. Write the filtered shadow back to the recon.' @'
    if (vkcf_view_active(pcs)) {
        vkcf_cdef_saved(scs->static_config.vkcf_session,recon16.widths[0],recon16.heights[0],2);
        return;
    }
    // 3. Write the filtered shadow back to the recon.
'@
Update-Source $path 'cdef_wrap_yv12(&frame, av2cm, pcs->cdef_shadow_recon, num_planes, mi_cols, mi_rows);' 'vkcf_view_wrap(&frame,pcs,0,num_planes,mi_cols,mi_rows);'
Update-Source $path 'cdef_wrap_yv12(&ref, av2cm, pcs->cdef_shadow_src, num_planes, mi_cols, mi_rows);' 'vkcf_view_wrap(&ref,pcs,1,num_planes,mi_cols,mi_rows);'
Update-Source $path 'pcs->cdef_shadow_recon[0]+(size_t)frame.strides[0]*frame.heights[0]' 'pcs->cdef_shadow_recon[0]+(vkcf_view_active(pcs)?0:(size_t)frame.strides[0]*frame.heights[0])'
