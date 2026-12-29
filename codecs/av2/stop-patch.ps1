param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,' @'
typedef struct VkcfStopClass {
    unsigned trials, excluded, rejected, better;
    uint64_t ns;
    uint32_t tags[16];
} VkcfStopClass;
typedef struct VkcfStopTrace {
    unsigned policy, ceiling, temporal;
    VkcfStopClass classes[3];
} VkcfStopTrace;
// A partial quadrant disables the shortcut. Do not let one flat patch
// hide a poorly predicted region by averaging across a large block.
static void vkcf_stop_bounds(const PictureParentControlSet* p,const ModeDecisionContext* ctx,VkcfStopTrace* trace,unsigned mode){
    const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!p->vkcf_map || !tiles || cells<=14*tiles || p->vkcf_capacity<2*cells ||
       w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>64*nx || y+h>64*ny || !ctx->hbd_md || ctx->shut_fast_rate)return;
    if(mode>=5){
        // Each bit stands for a reference whose 8x8 field gives little
        // support for affine motion throughout every touched quadrant.
        if(ctx->num_total_refs_md<1 || ctx->num_total_refs_md>7)return;
        unsigned mask=127u;
        for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
            const unsigned q=(i&1)+2*(j&1);
            mask&=p->vkcf_map[12*tiles+(j/2)*nx+i/2]>>(8*q);
        }
        if(!mask)return;
        trace->policy=mode;
        trace->temporal=0;
        trace->ceiling=mask;
        memset(trace->classes,0,sizeof(trace->classes));
        return;
    }
    unsigned ceiling=0,temporal=1;
    for(unsigned j=y/32;j<=(y+h-1)/32;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned q=(i&1)+2*(j&1);
        unsigned b=(p->vkcf_map[12*tiles+(j/2)*nx+i/2]>>(8*q))&255u;
        if(!(b&127u) || (b&127u)>(mode>=3?65u:25u))return;
        ceiling=MAX(ceiling,(b&127u)-1u);
        temporal&=b>>7;
    }
    trace->policy=mode;
    trace->temporal=temporal;
    trace->ceiling=ceiling+(mode>=3?6u:2u);
    memset(trace->classes,0,sizeof(trace->classes));
}
static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,
'@
Update-Source $path 'VkcfDipTrace* dip,VkcfAngleTrace* angle) {' 'VkcfDipTrace* dip,VkcfAngleTrace* angle,VkcfStopTrace* stop) {'
Update-Source $path '    VkcfEarlyRefs early_refs={0};' @'
    VkcfEarlyRefs early_refs={0};
    VkcfStopTrace stop_trace;
    stop_trace.policy=0;
    if(pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 && pcs->slice_type!=I_SLICE &&
       !skip_me && !intra_region_blk && pc_tree->tree_type!=CHROMA_PART && !pc_tree->is_region_root &&
       !ctx->inter_mode_cache[0] && !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
        unsigned mode=vkcf_stop_policy(detail_owner);
        if(mode && (pcs->ppcs->is_highest_layer || pcs->ppcs->temporal_layer_index>=(mode>=3?1:2)))
            vkcf_stop_bounds(pcs->ppcs,ctx,&stop_trace,mode);
    }
'@
Update-Source $path 'angle.mode && cand_class_it==CAND_CLASS_0?&angle:NULL);' @'
angle.mode && cand_class_it==CAND_CLASS_0?&angle:NULL,
                       stop_trace.policy && cand_class_it<=CAND_CLASS_2 &&
                       (cand_class_it!=CAND_CLASS_0 || stop_trace.temporal)?&stop_trace:NULL);
'@
Update-Source $path '    uint64_t gate_translation=UINT64_MAX;' @'
    uint64_t gate_translation=UINT64_MAX;
    VkcfStopClass* sc=stop?&stop->classes[gate_class]:NULL;
    uint64_t stop_dist=UINT64_MAX;
    unsigned stale=0;
    const unsigned patience=stop && stop->policy>=3?2u:4u;
'@
Update-Source $path '            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);' @'
            uint64_t stop_start=0;
            if(sc && stop->policy>=5 && cand_idx<512){
                const MB_MODE_INFO* m=&cand->mbmi;
                const unsigned ref=(unsigned)m->ref_frame[0];
                if(ref<7 && ref<(unsigned)ctx->num_total_refs_md && (stop->ceiling&(1u<<ref)) &&
                   m->ref_frame[1]==NONE_FRAME && is_inter_mode(m->mode) && !m->skip_mode &&
                   !m->use_intrabc[0] && !m->bawp_flag[0] && !m->refinemv_flag &&
                   !is_tip_ref_frame(ref) && (m->mode==WARPMV ||
                   (m->motion_mode!=SIMPLE_TRANSLATION && m->motion_mode!=INTERINTRA))){
                    ++sc->trials;
                    // Keep the first viable candidate in each class. A
                    // measured survivor must also have a small luma error.
                    if(tot_processed_cand && stop_dist<=(uint64_t)gate_area*(stop->policy>=13?512u:stop->policy>=7?64u:16u) &&
                       ctx->mds0_best_cost_per_class[gate_class]!=UINT64_MAX){
                        ++sc->excluded;
                        if(stop->policy&1u)continue;
                        sc->tags[cand_idx/32]|=1u<<(cand_idx%32);
                        stop_start=vkcf_me_clock();
                    }
                }
            }else if(sc && stop->policy<=4 && cand_idx<512 && !cand->mbmi.use_intrabc[0] &&
               (gate_class==CAND_CLASS_0 || (is_inter_mode(cand->mbmi.mode) && !cand->mbmi.skip_mode &&
                 !is_tip_ref_frame(cand->mbmi.ref_frame[0])))){
                ++sc->trials;
                const uint64_t limit=(uint64_t)gate_area*stop->ceiling;
                // Intra may give up only if the temporal predictor is clearly
                // better. Inter needs an actual competitive survivor in class.
                const bool covered=gate_class==CAND_CLASS_0?
                    (stop_dist!=UINT64_MAX && stop_dist>limit && sc->trials>patience+1u):stop_dist<=limit;
                if(covered && stale>=patience && tot_processed_cand &&
                   ctx->mds0_best_cost_per_class[gate_class]!=UINT64_MAX){
                    ++sc->excluded;
                    if(stop->policy&1u)continue;
                    sc->tags[cand_idx/32]|=1u<<(cand_idx%32);
                    stop_start=vkcf_me_clock();
                }
            }
            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);
            if(sc){
                const bool improves=!rejected && *cand_bf->fast_cost<ctx->mds0_best_cost_per_class[gate_class];
                if(stop_start){
                    sc->ns+=vkcf_me_clock()-stop_start;
                    sc->rejected+=rejected;
                    sc->better+=improves;
                }else if(improves){
                    stop_dist=cand_bf->luma_fast_dist;
                    stale=0;
                }else ++stale;
            }
'@
Update-Source $path '    if(early_refs.proposed){' @'
    if(stop_trace.policy){
        const uintptr_t begin=(uintptr_t)ctx->fast_cand_array;
        const uintptr_t pos=(uintptr_t)cand_bf->cand;
        const uintptr_t idx=(pos-begin)/sizeof(ModeDecisionCandidate);
        for(unsigned i=0;i<3;i++){
            const VkcfStopClass* sc=&stop_trace.classes[i];
            if(!sc->trials)continue;
            unsigned missed=pos>=begin && (pos-begin)%sizeof(ModeDecisionCandidate)==0 &&
                idx<fast_candidate_total_count && idx<512 && ((sc->tags[idx/32]>>(idx%32))&1u);
            vkcf_stop_record(detail_owner,i,sc->trials,sc->excluded,sc->rejected,sc->better,missed,sc->ns);
        }
    }
    if(early_refs.proposed){
'@
