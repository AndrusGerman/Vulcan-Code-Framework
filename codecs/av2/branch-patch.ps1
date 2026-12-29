param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '    // NONE moves after HORZ/VERT for a block whose partition is not forced' @'
    unsigned vkcf_tested_node=0,vkcf_voted_node=0;
    uint64_t vkcf_node_start=0;
    // NONE moves after HORZ/VERT for a block whose partition is not forced
'@
Update-Source $path '        // Only prune optional splits after SVT evaluated a valid unsplit inter mode.' @'
        // Use the precomputed reference agreement at the first optional
        // branch. Never infer permission to skip a mandatory shape from ME.
        if(!vkcf_tested_node && pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 &&
            partition!=PARTITION_NONE && !forced_partition && !search_none_after_rect &&
            best_partition==PARTITION_NONE && pc_tree->rdc.valid && pc_tree->no_split_rdc.valid &&
            !chroma_tree && !in_intra_region && !frame_is_intra_only(cm) &&
            !pc_tree->is_region_root && pc_tree->blk_data && ctx->hbd_md &&
            is_inter_block(&pc_tree->blk_data->mbmi,pc_tree->tree_type)){
            const PictureParentControlSet* p=pcs->ppcs;
            const unsigned mode=vkcf_finish_policy(pcs->scs->static_config.vkcf_session);
            if(mode>=5){
                const unsigned x=mi_col*MI_SIZE,y=mi_row*MI_SIZE;
                const unsigned w=blk_size,h=block_size_high[pc_tree->bsize];
                const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
                const unsigned cells=p->vkcf_pitch*p->vkcf_h;
                const MB_MODE_INFO* m=&pc_tree->blk_data->mbmi;
                const unsigned a=(unsigned)m->ref_frame[0],b=(unsigned)m->ref_frame[1];
                const bool broad=mode>=7;
                vkcf_tested_node=w*h;
                if(p->vkcf_map && tiles && cells>14*tiles && p->vkcf_capacity>=2*cells &&
                   w>=16 && h>=16 && w<=128 && h<=128 && x+w<=(unsigned)cm->width &&
                   y+h<=(unsigned)cm->height && x+w<=nx*64 && y+h<=ny*64 &&
                   (p->is_highest_layer || p->temporal_layer_index>=(broad?1:2)) &&
                   (!pc_tree->blk_data->block_has_coeff || (broad &&
                       (p->is_highest_layer || p->temporal_layer_index>=2))) &&
                   !svt_av2_is_lossless_segment(pcs,pc_tree->blk_data->segment_id) &&
                   a<7 && !is_tip_ref_frame(m->ref_frame[0]) && !m->use_intrabc[0] &&
                   (m->ref_frame[1]==NONE_FRAME || (b<7 && !is_tip_ref_frame(m->ref_frame[1])))){
                    unsigned common=127;
                    for(unsigned j=y/32;j<=(y+h-1)/32 && common;j++)
                        for(unsigned i=x/32;i<=(x+w-1)/32;i++)
                            common&=p->vkcf_map[11*tiles+(j/2)*nx+i/2]>>(8*((i&1)+2*(j&1)));
                    const unsigned refs=(1u<<a)|(m->ref_frame[1]==NONE_FRAME?0u:(1u<<b));
                    if(broad?(common&refs)!=0:(common&refs)==refs){
                        vkcf_voted_node=1;
                        if(mode&1u)break;
                        vkcf_node_start=vkcf_me_clock();
                    }
                }
            }
        }
        // Only prune optional splits after SVT evaluated a valid unsplit inter mode.
'@
Update-Source $path '    // After searching all partitions, set the chosen partition' @'
    // Audited times are inclusive of descendants. The comparison is made
    // before the separate extended-SDP search, which still runs in both modes.
    if(vkcf_tested_node){
        vkcf_finish_record(pcs->scs->static_config.vkcf_session,pcs->ppcs->temporal_layer_index,
            vkcf_voted_node,vkcf_voted_node?vkcf_tested_node:0,
            vkcf_voted_node && best_partition!=PARTITION_NONE,
            vkcf_node_start?vkcf_me_clock()-vkcf_node_start:0);
    }
    // After searching all partitions, set the chosen partition
'@
