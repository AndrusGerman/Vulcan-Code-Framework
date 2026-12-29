param([string]$AV2)
$codec="$AV2/Source/Lib/Codec"
# The I picture does not populate the motion proposals. Reserve the word
# following the spatial votes and invalidate it on each pooled picture.
Update-Source "$codec/pd_process.c" '    if(!vkcf_av2_open_enabled(session) || pcs->slice_type==I_SLICE || pcs->is_overlay ||' @'
    if(pcs->slice_type==I_SLICE && pcs->vkcf_level==26 && pcs->vkcf_map){
        const unsigned cells=pcs->vkcf_pitch*pcs->vkcf_h;
        const unsigned tiles=((pcs->vkcf_pitch+3)/4)*((pcs->vkcf_h+3)/4);
        if(tiles && cells>14*tiles+1 && pcs->vkcf_capacity>=cells){
            pcs->vkcf_map[14*tiles]=0;
            const PictureBufferDesc* src=pcs->enhanced_pic;
            if(!pcs->is_overlay && !pcs->frame_resize_enabled && pcs->scs->static_config.num_views<=1 &&
               !svt_aom_is_pic_skipped(pcs) && src && src->y_buffer && src->y_stride>=src->width &&
               (src->width+15)/16==pcs->vkcf_pitch && (src->height+15)/16==pcs->vkcf_h){
                VkcfMePlane plane={src->y_buffer,src->y_stride,pcs->picture_number};
                vkcf_key_angles(session,&plane,src->width,src->height,pcs->vkcf_map,cells);
            }
        }
    }
    if(!vkcf_av2_open_enabled(session) || pcs->slice_type==I_SLICE || pcs->is_overlay ||
'@
$path="$codec/product_coding_loop.c"
Update-Source $path '    if(angle.mode){
        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx);' @'
    if(pcs->slice_type==I_SLICE && pcs->ppcs->vkcf_level==26 && ctx->pd_pass==PD_PASS_1 &&
       ctx->hbd_md && !pc_tree->is_region_root && pc_tree->tree_type!=CHROMA_PART){
        const PictureParentControlSet* p=pcs->ppcs;
        const unsigned tiles=((p->vkcf_pitch+3)/4)*((p->vkcf_h+3)/4);
        const unsigned cells=p->vkcf_pitch*p->vkcf_h;
        if(p->vkcf_map && tiles && cells>14*tiles+1 && p->vkcf_capacity>=cells){
            const unsigned policy=p->vkcf_map[14*tiles]^VKCF_KEY_ANGLE_TAG;
            if(policy>=1 && policy<=4)angle.mode=policy;
        }
    }
    if(angle.mode){
        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx);
'@
Update-Source $path '        vkcf_angle_record(detail_owner,pcs->ppcs->temporal_layer_index,angle.trials,angle.removed,' @'
        vkcf_angle_record(detail_owner,pcs->slice_type==I_SLICE?8:pcs->ppcs->temporal_layer_index,angle.trials,angle.removed,
'@
Update-Source $path '                    const bool prior=(angle->failed&angle_dirs)==angle_dirs ||
                                     (angle->mode>=3 && angle->failures>=2);' @'
                    // For key pictures preserve the central and nearest angles
                    // in policies 3/4. Only veto a more distant child after a
                    // rejection in the same family. Inter keeps its own rules.
                    const bool family=(angle->failed&angle_dirs)==angle_dirs;
                    const bool prior=pcs->slice_type==I_SLICE?
                        family && (angle->mode<3 || abs(cand->mbmi.angle_delta[PLANE_TYPE_Y])>=2):
                        family || (angle->mode>=3 && angle->failures>=2);
'@
