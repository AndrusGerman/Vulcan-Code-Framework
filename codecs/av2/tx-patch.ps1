param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static void md_stage_3(PictureControlSet* pcs, ModeDecisionContext* ctx, PictureBufferDesc* input_pic,' @'
// A recommendation must cover every 16x16 cell in the candidate and
// agree with at least one of its real PA references. Never infer a
// reconstructed coefficient or change the quantizer from a PA vote.
static unsigned vkcf_tx_bucket(const PictureParentControlSet* p,const ModeDecisionContext* ctx,
                               const MB_MODE_INFO* m,unsigned policy){
    if(!is_inter_mode(m->mode))return 0;
    unsigned a=(unsigned)m->ref_frame[0],b=(unsigned)m->ref_frame[1];
    const unsigned refs=ctx->num_total_refs_md;
    if(!refs || refs>7 || a>=refs || is_tip_ref_frame(m->ref_frame[0]) ||
       m->skip_mode || m->use_intrabc[0] || m->bawp_flag[0] ||
       m->motion_mode!=SIMPLE_TRANSLATION || m->mode==WARPMV)return 1;
    if(has_second_ref(m)){
        if(policy<5 || b>=refs || is_tip_ref_frame(m->ref_frame[1]))return 1;
    }else if(m->ref_frame[1]!=NONE_FRAME)return 1;
    else b=a;
    const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!p->vkcf_map || !tiles || cells<=13*tiles || p->vkcf_capacity<2*cells ||
       w<8 || h<8 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>nx*64 || y+h>ny*64)return 1;
    const uint32_t* words=p->vkcf_map+11*tiles;
    unsigned bucket=3;
    for(unsigned j=y/16;j<=(y+h-1)/16;j++)for(unsigned i=x/16;i<=(x+w-1)/16;i++){
        unsigned k=(j%4)*4+i%4;
        unsigned v=words[2*((j/4)*nx+i/4)+k/8]>>(4*(k%8));
        unsigned ref=v&7;
        if(ref!=a+1 && ref!=b+1)return 1;
        if(!(v&8))bucket=2;
    }
    return bucket;
}

static void md_stage_3(PictureControlSet* pcs, ModeDecisionContext* ctx, PictureBufferDesc* input_pic,
'@
Update-Source $path '    const int16_t mrl_exit_th = ctx->mrls_ctrls.mds3_exit_th;' @'
    void* tx_owner=pcs->scs->static_config.vkcf_session;
    const unsigned tx_policy=pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 && ctx->hbd_md &&
        pcs->slice_type!=I_SLICE && ctx->av2x->e_mbd.tree_type!=CHROMA_PART &&
        (pcs->ppcs->is_highest_layer || pcs->ppcs->temporal_layer_index>=3) &&
        !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)?vkcf_tx_policy(tx_owner):0;
    const int16_t mrl_exit_th = ctx->mrls_ctrls.mds3_exit_th;
'@
Update-Source $path '        av2_full_loop_core(pcs, ctx, cand_bf, input_pic, loc);
        // The new best keeps its TX outputs; the previous best''s set becomes the scratch' @'
        const unsigned tx_bucket=tx_policy?vkcf_tx_bucket(pcs->ppcs,ctx,&cand->mbmi,tx_policy):0;
        const bool saved_txt=ctx->mds_do_txt;
        const unsigned saved_txs=ctx->mds_txs_ctrls.inter_enabled;
        const bool restrict_part=tx_bucket==3 || tx_policy>=7;
        const bool simplify=(tx_policy&1) && tx_bucket>=(tx_policy<3?3u:2u) &&
                            (saved_txt || (restrict_part && saved_txs));
        const bool audit=tx_policy && !(tx_policy&1);
        if(simplify){
            ctx->mds_do_txt=false;
            if(restrict_part)ctx->mds_txs_ctrls.inter_enabled=0;
        }
        const uint64_t start_tx=audit?vkcf_me_clock():0;
        av2_full_loop_core(pcs, ctx, cand_bf, input_pic, loc);
        if(simplify){
            ctx->mds_do_txt=saved_txt;
            ctx->mds_txs_ctrls.inter_enabled=saved_txs;
        }
        if(audit || simplify)vkcf_tx_result(tx_owner,tx_bucket,
            (cand_bf->y_has_coeff?0u:1u)|(saved_txt?2u:0u)|(saved_txs?4u:0u),
            ctx->blk_geom->bwidth*ctx->blk_geom->bheight,start_tx);
        // The new best keeps its TX outputs; the previous best's set becomes the scratch
'@
