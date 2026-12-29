param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
$src=[IO.File]::ReadAllText($path).Replace("`r","")
$i=$src.IndexOf('static bool fast_loop_core(ModeDecisionCandidateBuffer* cand_bf,')
$j=$src.IndexOf('    // Fast Cost',$i)
if($i -lt 0 -or $j -le $i){throw "MDS0 screen boundaries"}
$old=$src.Substring($i,$j-$i)
$predict=@'
    product_prediction_fun_table[is_inter_mode(cand->mbmi.mode) ||
                                 is_intrabc_block(&cand->mbmi, ctx->av2x->e_mbd.tree_type)](
        ctx->hbd_md, ctx, pcs, cand_bf);
'@
$predict=$predict.Replace("`r","")
$dist='        cand_bf->luma_fast_dist = mds0_luma_dist(ctx, cand_bf, input_pic, loc);'
if(!$old.Contains($predict) -or !$old.Contains($dist) -or ([regex]::Matches($old,'return true;')).Count -ne 2){
    throw 'MDS0 screen sites'
}
$helper=@'
// Only a colocated, unscaled, simple translational predictor with no
// enhancement tools is identical to a reference luma crop. Never shorten
// the native list or change its thresholds. Supply its variance earlier.
unsigned vkcf_screen_variance(const PictureControlSet* pcs,ModeDecisionContext* ctx,
                                     const MB_MODE_INFO* m,const PictureBufferDesc* input,
                                     const BlockLocation* loc,uint64_t* cost,bool raw_sse){
    const PictureParentControlSet* p=pcs->ppcs;
    if(p->vkcf_level!=56 || !ctx->hbd_md || !p->vkcf_map || !input ||
       p->vkcf_capacity<1+14*p->vkcf_pitch*p->vkcf_h ||
       (!raw_sse && (ctx->uv_inter_comp_only || ctx->mds_do_ifs)) || ctx->av2x->e_mbd.tree_type==CHROMA_PART ||
       (m->mode!=NEARMV && m->mode!=NEWMV) || m->motion_mode!=SIMPLE_TRANSLATION ||
       m->ref_frame[1]!=NONE_FRAME || m->mv[0].as_int || m->skip_mode ||
       m->bawp_flag[0] || m->refinemv_flag || m->use_intrabc[0])return 0;
    const uint32_t* table=p->vkcf_map+2*p->vkcf_pitch*p->vkcf_h;
    unsigned ref=(unsigned)m->ref_frame[0],count=(table[0]>>8)&7;
    const bool temporal=(table[0]&0xffffff00u)==VKCF_RECON_TAG;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if((raw_sse&&!temporal)||is_tip_ref_frame(m->ref_frame[0]))return 0;
    if(temporal){
        if(!(table[0]&VKCF_MOMENTS_PRESENT) || ref>=7 || ctx->num_total_refs_md<=0 || ref>=(unsigned)ctx->num_total_refs_md ||
           !pcs->ref_pic_ptr_array[ref] || !pcs->ref_pic_ptr_array[ref]->object_ptr ||
           p->vkcf_capacity<1+VKCF_MOMENT_WORDS+19*cells)return 0;
    }else if(ref>=count || count>6)return 0;
    unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned nx=p->enhanced_pic->width/16,ny=p->enhanced_pic->height/16;
    if(!w || !h || ((x|y|w|h)&(temporal?7u:15u)) || x+w>16*nx || y+h>16*ny ||
       !pcs->input_frame16bit || input->y_buffer!=pcs->input_frame16bit->y_buffer ||
       input->y_stride!=pcs->input_frame16bit->y_stride ||
       loc->input_origin_index!=y*input->y_stride+x)return 0;
    const PictureBufferDesc* rec=svt_aom_get_ref_pic16b_buffer((PictureControlSet*)pcs,m->ref_frame[0]);
    const ReferenceObject* obj=(const ReferenceObject*)pcs->ref_pic_ptr_array[ref]->object_ptr;
    if(!rec || rec!=obj->reference_picture16b || rec->width!=p->enhanced_pic->width ||
       rec->height!=p->enhanced_pic->height)return 0;
    int64_t sum=0;
    uint64_t sse=0;
    if(temporal){
        VkcfMomentSource identity;
        memcpy(&identity,table+1+cells,sizeof(identity));
        if(nx!=p->vkcf_pitch || ny!=p->vkcf_h || identity.plane[0]!=(uintptr_t)input->y_buffer ||
           identity.stride[0]!=input->y_stride)return 0;
        unsigned index=0;
        for(unsigned k=1;k<=2;k++)
            if(identity.plane[k]==(uintptr_t)rec->y_buffer && identity.stride[k]==rec->y_stride)index=k;
        if(!index)return 0;
        const uint32_t* base=table+1+cells+VKCF_MOMENT_WORDS+2*(index-1)+4*((y/8)*(2*nx)+x/8);
        for(unsigned j=0;j<h/8;j++)for(unsigned i=0;i<w/8;i++){
            const uint32_t* stats=base+4*(j*(2*nx)+i);
            sum+=(int32_t)stats[0];
            sse+=stats[1];
        }
    }else{
    const uint32_t* base=table+1+2*((ref*ny+y/16)*nx+x/16);
    for(unsigned j=0;j<h/16;j++)for(unsigned i=0;i<w/16;i++){
        const uint32_t* stats=base+2*(j*nx+i);
        sum+=(int32_t)stats[0];
        sse+=stats[1];
    }
    }
    if(raw_sse){*cost=sse;return 1;}
    sum=(sum+2)>>2;
    int64_t var=(int64_t)((sse+8)>>4)-sum*sum/(w*h);
    *cost=var>0?(uint64_t)var:0;
    return (table[0]&(temporal?VKCF_MOMENTS_AUDIT:4u))?2:1;
}
'@
$before=@'
    uint64_t screen_dist=0;
    unsigned screen=vkcf_screen_variance(pcs,ctx,&cand->mbmi,input_pic,loc,&screen_dist,false);
    const unsigned screen_pixels=ctx->blk_geom->bwidth*ctx->blk_geom->bheight;
    if(screen!=1){
'@
$replace=@'
        cand_bf->luma_fast_dist=screen==1?screen_dist:mds0_luma_dist(ctx,cand_bf,input_pic,loc);
        if(screen==2)vkcf_screen_check(pcs->scs->static_config.vkcf_session,cand_bf->luma_fast_dist!=screen_dist);
'@
$end=@'
    if(screen){
        vkcf_screen_result(pcs->scs->static_config.vkcf_session,screen_pixels,0);
        // Full-loop consumers need the predictor for every surviving entry.
        if(screen==1)product_prediction_fun_table[1](ctx->hbd_md,ctx,pcs,cand_bf);
    }
'@
$new=$old.Replace($predict,$before+"`n"+$predict+"`n    }").Replace($dist,$replace)
$new=$new.Replace('return true;', "if(screen)vkcf_screen_result(pcs->scs->static_config.vkcf_session,screen_pixels,1);`n                    return true;")
Update-Source $path $old ($helper+"`n"+$new+$end+"`n")
