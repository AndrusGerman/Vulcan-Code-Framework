param([string]$AV2)
$ErrorActionPreference='Stop'
$r="$AV2/Source/Lib/Codec/enc_rest.c"
Update-Source $r '    lr_wrap_yv12(&src16, av2cm, pcs->lr_shadow_src, num_planes, mi_cols, mi_rows);' @'
    lr_wrap_yv12(&src16, av2cm, pcs->lr_shadow_src, num_planes, mi_cols, mi_rows);
    // Before mutating cur_frame or bridging stripe boundaries, decide
    // whether an optional restoration search is worth its cost.
    void* owner=scs->static_config.vkcf_session;
    const int probe=scs->static_config.encoder_bit_depth==SVT_TEN_BIT ?
        vkcf_lr_probe(owner,recon16.y_buffer,recon16.y_stride,src16.y_buffer,src16.y_stride,
                      recon16.crop_widths[0],recon16.crop_heights[0]):0;
    if(probe==3){
        for(int p=0;p<num_planes;p++){
            av2cm->rst_info[p].frame_restoration_type=RESTORE_NONE;
            av2_set_lr_tools(av2cm->seq_params.lr_tools_disable_mask[p>0?1:0],p,&av2cm->features);
        }
        return;
    }
'@
Update-Source $r '    av2_pick_filter_restoration(&src16, av2cm, x, rdmult, &lpf_sf, &av2cm->rst_frame);' @'
    av2_pick_filter_restoration(&src16, av2cm, x, rdmult, &lpf_sf, &av2cm->rst_frame);
    if(probe){
        unsigned used=0;
        for(int p=0;p<num_planes;p++)used+=av2cm->rst_info[p].frame_restoration_type!=RESTORE_NONE;
        vkcf_lr_decision(owner,probe,used);
    }
'@
