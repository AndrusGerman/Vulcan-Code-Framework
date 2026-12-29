param([string]$AV2)
$ErrorActionPreference="Stop"
$f="$AV2/Source/Lib/Codec"
Update-Source "$f/pcs.h" '    PictureBufferDesc* enhanced_unscaled_pic;' @'
    PictureBufferDesc* enhanced_unscaled_pic;
    uint32_t *vkcf_map;
    unsigned vkcf_capacity, vkcf_pitch, vkcf_h, vkcf_level;
'@
Update-Source "$f/pcs.c" 'object_ptr->dctor = picture_parent_control_set_dctor;' @'
object_ptr->dctor = picture_parent_control_set_dctor;
    object_ptr->vkcf_map = NULL;
    object_ptr->vkcf_level = 0;
    object_ptr->vkcf_capacity = 1+3*((init_data_ptr->picture_width+15)/16)*((init_data_ptr->picture_height+15)/16);
    if (object_ptr->vkcf_capacity) {
        SVT_MALLOC(object_ptr->vkcf_map, object_ptr->vkcf_capacity * sizeof(uint32_t));
    }
'@
Update-Source "$f/pcs.c" 'static void picture_parent_control_set_dctor(Ptr ptr) {' @'
static void picture_parent_control_set_dctor(Ptr ptr) {
    PictureParentControlSet *owner = (PictureParentControlSet*)ptr;
    if (owner->vkcf_map) { SVT_FREE(owner->vkcf_map); }
'@
Update-Source "$f/resource_coordination_process.c" 'SvtErrorType svt_aom_resource_coordination_kernel_iter(void* context) {' @'
#include "vkcf_hooks.h"
SvtErrorType svt_aom_resource_coordination_kernel_iter(void* context) {
'@
Update-Source "$f/resource_coordination_process.c" '        if (scs->passes == 2 && !context_ptr->end_of_sequence_flag && scs->static_config.pass == ENC_SECOND_PASS &&' @'
        // Single producer. Analysis workers may receive successive pictures out
        // of order, which would otherwise change the temporal reference.
        pcs->vkcf_level = 0;
        if (!context_ptr->end_of_sequence_flag && !pcs->is_overlay && scs->static_config.num_views <= 1 && pcs->enhanced_pic) {
            const PictureBufferDesc* frame = pcs->enhanced_pic;
            pcs->vkcf_pitch = (frame->width+15)/16;
            pcs->vkcf_h = (frame->height+15)/16;
            const int center=vkcf_center_enabled(scs->static_config.vkcf_session);
            const unsigned moments=vkcf_tip_moments(scs->static_config.vkcf_session);
            if(center>=2 || moments){
                const unsigned words=1+(moments?VKCF_MOMENT_WORDS:0)+(moments?19u:center==3?14u:20u)*pcs->vkcf_pitch*pcs->vkcf_h;
                if(pcs->vkcf_capacity<words){
                    uint32_t* expanded=NULL;
                    SVT_MALLOC(expanded,(size_t)words*sizeof(uint32_t));
                    SVT_FREE(pcs->vkcf_map);
                    pcs->vkcf_map=expanded;
                    pcs->vkcf_capacity=words;
                }
            }
            pcs->vkcf_level = vkcf_av2_field(scs->static_config.vkcf_session, frame->y_buffer,
                frame->y_stride, frame->width, frame->height, pcs->picture_number,
                pcs->vkcf_map, pcs->vkcf_capacity);
        }
        if (scs->passes == 2 && !context_ptr->end_of_sequence_flag && scs->static_config.pass == ENC_SECOND_PASS &&
'@
Update-Source "$f/product_coding_loop.c" 'static void md_encode_block(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* const pc_tree,' @'
#include "vkcf_hooks.h"
static void md_encode_block(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* const pc_tree,
'@
Update-Source "$f/product_coding_loop.c" '        ctx->updated_enable_pme = ctx->md_pme_ctrls.enabled;' @'
        ctx->updated_enable_pme = ctx->md_pme_ctrls.enabled;
        const bool vkcf_restore_me=vkcf_vector_class &&
            vkcf_review(pcs->scs->static_config.vkcf_session,3,pcs->ppcs->temporal_layer_index);
        if(vkcf_vector_class && !vkcf_restore_me)ctx->updated_enable_pme = false;
'@
Update-Source "$f/product_coding_loop.c" '    if (pcs->slice_type != I_SLICE && !skip_me) {' @'
    unsigned vkcf_vector_class=0, vkcf_keep_refs=0;
    const unsigned vkcf_profile=(pcs->ppcs->vkcf_level==31 || pcs->ppcs->vkcf_level==32 || pcs->ppcs->vkcf_level==34 || pcs->ppcs->vkcf_level==35 || pcs->ppcs->vkcf_level==37 || pcs->ppcs->vkcf_level==38 || (pcs->ppcs->vkcf_level>=39 && pcs->ppcs->vkcf_level<=43) || (pcs->ppcs->vkcf_level>=54 && pcs->ppcs->vkcf_level<=57))?26:pcs->ppcs->vkcf_level;
    const bool vkcf_guided=vkcf_profile==25 || vkcf_profile==26;
    const bool vkcf_fast_layer=pcs->ppcs->is_highest_layer || (vkcf_profile==26 && pcs->ppcs->temporal_layer_index>=2);
    if((vkcf_profile==18 || vkcf_profile==19 || vkcf_guided) && ctx->pd_pass==PD_PASS_1 && !skip_me &&
       pcs->slice_type!=I_SLICE && !intra_region_blk && vkcf_fast_layer &&
       pc_tree->tree_type!=CHROMA_PART){
        const PictureParentControlSet* owner=pcs->ppcs;
        const unsigned x=(unsigned)ctx->blk_org_x,y=(unsigned)ctx->blk_org_y;
        const unsigned w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
        const unsigned pitch=owner->vkcf_pitch, rows=owner->vkcf_h;
        if(w>=16 && h>=16 && x/16<pitch && y/16<rows && x+w<=pitch*16 && y+h<=rows*16){
            unsigned flags=3;
            // All covered regions must agree on confidence. Retain the union
            // of their references. An unclassified tile cancels pruning.
            for(unsigned j=y/64;j<=(y+h-1)/64;j++)
                for(unsigned i=x/64;i<=(x+w-1)/64;i++){
                    unsigned info=owner->vkcf_map[rows*pitch+j*4*pitch+i*4];
                    flags &= info>>8;
                    if(vkcf_guided)vkcf_keep_refs |= (info>>16)?(info>>16):127;
                }
            if(vkcf_keep_refs==127)vkcf_keep_refs=0;
            vkcf_vector_class=vkcf_profile==18 ? (flags&2) : vkcf_profile==25 ? (flags&1) : flags;
            if(vkcf_guided && (vkcf_keep_refs || vkcf_vector_class))
                vkcf_av2_tree(owner->scs->static_config.vkcf_session,2);
        }
    }
    if (pcs->slice_type != I_SLICE && !skip_me) {
'@
Update-Source "$f/product_coding_loop.c" '            perform_md_reference_pruning(pcs, ctx);' @'
            perform_md_reference_pruning(pcs, ctx);
            if(vkcf_keep_refs && ctx->num_total_refs_md<=7 &&
               !vkcf_review(pcs->scs->static_config.vkcf_session,5,pcs->ppcs->temporal_layer_index)){
                unsigned dropped=0;
                for(unsigned group=0;group<TOT_INTER_GROUP;group++){
                    unsigned active=0;
                    for(int r=0;r<ctx->num_total_refs_md;r++)
                        if(ctx->ref_filtering_res[group][r].do_ref)active|=1u<<r;
                    if(!(active & vkcf_keep_refs))continue;
                    for(int r=2;r<ctx->num_total_refs_md;r++){
                        if((active & ~vkcf_keep_refs) & (1u<<r)){
                            ctx->ref_filtering_res[group][r].do_ref=0;
                            dropped|=1u<<r;
                        }
                    }
                }
                unsigned n=0;
                for(;dropped;dropped&=dropped-1)++n;
                if(n)vkcf_av2_tree(pcs->scs->static_config.vkcf_session,4+n);
            }
'@
Update-Source "$f/product_coding_loop.c" '        read_refine_me_mvs(pcs, ctx);' @'
        const MdSubPelSearchCtrls original_search=ctx->md_subpel_me_ctrls;
        if((vkcf_vector_class&2) && !vkcf_restore_me)ctx->md_subpel_me_ctrls.max_precision=FULL_PEL;
        read_refine_me_mvs(pcs, ctx);
        ctx->md_subpel_me_ctrls=original_search;
'@
Update-Source "$f/product_coding_loop.c" '            if (ctx->md_subpel_me_ctrls.enabled && ctx->md_subpel_me_ctrls.skip_pruned_refs) {' @'
            if ((vkcf_restore_me || !(vkcf_vector_class&2)) && ctx->md_subpel_me_ctrls.enabled && ctx->md_subpel_me_ctrls.skip_pruned_refs) {
'@
Update-Source "$f/product_coding_loop.c" '    set_md_stage_counts(pcs, ctx);' @'
    set_md_stage_counts(pcs, ctx);
    const PictureParentControlSet* owner_vkcf=pcs->ppcs;
    bool vkcf_inter_only=false;
    if((owner_vkcf->vkcf_level==17 || vkcf_vector_class) && vkcf_fast_layer && ctx->pd_pass==PD_PASS_1 &&
       pcs->slice_type!=I_SLICE && pc_tree->tree_type!=CHROMA_PART &&
       ((ctx->md_stage_0_count[CAND_CLASS_1] && ctx->md_stage_1_count[CAND_CLASS_1]) ||
        (ctx->md_stage_0_count[CAND_CLASS_2] && ctx->md_stage_1_count[CAND_CLASS_2]))){
        const unsigned x=(unsigned)ctx->blk_org_x,y=(unsigned)ctx->blk_org_y;
        const unsigned w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
        const unsigned pitch=owner_vkcf->vkcf_pitch,rows=owner_vkcf->vkcf_h;
        if(w>=16 && h>=16 && x/16<pitch && y/16<rows && x+w<=16*pitch && y+h<=16*rows &&
           x/128==(x+w-1)/128 && y/128==(y+h-1)/128 &&
           !vkcf_review(pcs->scs->static_config.vkcf_session,4,pcs->ppcs->temporal_layer_index) &&
           (vkcf_vector_class || owner_vkcf->vkcf_map[pitch*rows+(y/16)*pitch+x/16]==128)){
            vkcf_inter_only=true;
            if(vkcf_guided && ctx->md_stage_1_count[CAND_CLASS_0] && ctx->md_stage_0_count[CAND_CLASS_0])
                vkcf_av2_tree(owner_vkcf->scs->static_config.vkcf_session,3);
            ctx->md_stage_1_count[CAND_CLASS_0]=0;
            ctx->md_stage_1_count[CAND_CLASS_5]=0;
        }
    }
'@
Update-Source "$f/product_coding_loop.c" '            if (skip_mrl_class(pcs, ctx, best_md_stage_cost)) {' @'
            if (vkcf_inter_only || skip_mrl_class(pcs, ctx, best_md_stage_cost)) {
'@
Update-Source "$f/product_coding_loop.c" '    // 1st Full-Loop' @'
    if ((pcs->ppcs->vkcf_level == 8 || (pcs->ppcs->vkcf_level >= 13 && pcs->ppcs->is_highest_layer)) &&
        pcs->slice_type != I_SLICE && ctx->perform_mds1 &&
        ctx->pd_pass == PD_PASS_1 && ctx->md_stage_1_total_count > 1 &&
        ctx->md_stage_1_count[ctx->mds0_best_class_it] &&
        ctx->cand_buff_indices[ctx->mds0_best_class_it][0] == ctx->mds0_best_idx &&
        (unsigned)ctx->blk_org_x / 16 < pcs->ppcs->vkcf_pitch && (unsigned)ctx->blk_org_y / 16 < pcs->ppcs->vkcf_h) {
        unsigned cell = (ctx->blk_org_y / 16) * pcs->ppcs->vkcf_pitch + ctx->blk_org_x / 16;
        unsigned side = pcs->ppcs->vkcf_map[pcs->ppcs->vkcf_pitch*pcs->ppcs->vkcf_h + cell]&255;
        if (side >= 32 && pc_tree->tree_type != CHROMA_PART) {
            for (unsigned c = 0; c < CAND_CLASS_TOTAL; ++c)
                ctx->md_stage_1_count[c] = c == ctx->mds0_best_class_it;
            ctx->md_stage_1_total_count = 1;
            ctx->perform_mds1 = 0;
            vkcf_av2_tree(pcs->scs->static_config.vkcf_session,1);
        }
    }
    // 1st Full-Loop
'@
Update-Source "$f/product_coding_loop.c" 'bool svt_av2_pick_partition(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* pc_tree,' @'
#include "vkcf_hooks.h"
// Both modes require an already coded inter winner. An uncovered or
// unreliable cell vetoes the early exit for the whole partition.
static bool vkcf_gpu_leaf(const PictureParentControlSet *p, unsigned x, unsigned y,
                          unsigned size, const PC_TREE *node) {
    if (!node->blk_data || size<16 || size>128 || x+size>p->vkcf_pitch*16 ||
        y+size>p->vkcf_h*16 || !is_inter_block(&node->blk_data->mbmi,node->tree_type) ||
        node->blk_data->block_has_coeff || (!p->is_highest_layer && p->temporal_layer_index<2))
        return false;
    const bool cautious=p->vkcf_level==42;
    const unsigned pitch=p->vkcf_pitch, stride=(pitch+3)/4;
    const uint32_t *sizes=p->vkcf_map+pitch*p->vkcf_h;
    for(unsigned j=y/64;j<=(y+size-1)/64;j++)for(unsigned i=x/64;i<=(x+size-1)/64;i++){
        unsigned choice=sizes[4*j*pitch+4*i];
        if(!(choice>>16) || (choice&255u)<size)return false;
        if(cautious && (!(choice&256u) || !(p->vkcf_map[j*stride+i]&127u)))return false;
    }
    return true;
}
static bool vkcf_stop_at_leaf(const PictureParentControlSet *p, unsigned x, unsigned y, unsigned side) {
    if (side < 8 || side > 64 || x+side > p->vkcf_pitch*16 || y+side > p->vkcf_h*16)
        return false;
    const unsigned sprint = p->vkcf_level == 6;
    const unsigned scale = side <= 16 ? 4 : side == 32 ? 2 : 1;
    const unsigned max_sad = scale * (sprint ? 256u : 80u);
    const unsigned max_grad = scale * (sprint ? 640u : 192u);
    for (unsigned j=y/16; j<((y+side+15)/16); ++j) {
        for (unsigned i=x/16; i<((x+side+15)/16); ++i) {
            const unsigned v=p->vkcf_map[j*p->vkcf_pitch+i];
            if (((v>>6)&16383u)>max_sad || (v>>20)>max_grad) return false;
        }
    }
    return true;
}
bool svt_av2_pick_partition(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* pc_tree,
'@
Update-Source "$f/product_coding_loop.c" '        pc_tree->partition     = partition;' @'
        // Stop only after all normative checks for the next optional split.
        if ((pcs->ppcs->vkcf_level==42 || pcs->ppcs->vkcf_level==43) &&
            ctx->pd_pass==PD_PASS_1 && !forced_partition && best_partition==PARTITION_NONE &&
            pc_tree->rdc.valid && pc_tree->no_split_rdc.valid && !chroma_tree &&
            !in_intra_region && !frame_is_intra_only(cm) && !pc_tree->is_region_root &&
            is_square_block(pc_tree->bsize) && mi_col*MI_SIZE+blk_size<=cm->width &&
            mi_row*MI_SIZE+blk_size<=cm->height &&
            vkcf_gpu_leaf(pcs->ppcs,mi_col*MI_SIZE,mi_row*MI_SIZE,blk_size,pc_tree)) {
            vkcf_av2_leaf(pcs->scs->static_config.vkcf_session,blk_size);
            break;
        }
        // Prune only optional subtrees with a legal, costed no-split winner.
        if (pcs->ppcs->vkcf_level && pcs->ppcs->vkcf_level <= 6 && best_partition == PARTITION_NONE && !forced_partition &&
            !chroma_tree && !in_intra_region && !frame_is_intra_only(cm) && !pc_tree->is_region_root &&
            is_square_block(pc_tree->bsize) && mi_col*MI_SIZE+blk_size <= cm->width &&
            mi_row*MI_SIZE+blk_size <= cm->height &&
            vkcf_stop_at_leaf(pcs->ppcs, mi_col*MI_SIZE, mi_row*MI_SIZE, blk_size)) {
            vkcf_av2_leaf(pcs->scs->static_config.vkcf_session, blk_size);
            break;
        }
        pc_tree->partition     = partition;
'@
Update-Source "$f/enc_dec_process.c" 'SvtErrorType svt_aom_mode_decision_kernel_iter(void* context) {' @'
#include "vkcf_hooks.h"
static bool vkcf_pd0(PictureParentControlSet *p, ModeDecisionContext *ctx, unsigned sb_size) {
    const unsigned x=ctx->sb_origin_x, y=ctx->sb_origin_y, pitch=p->vkcf_pitch;
    if (p->vkcf_level < 7 || frame_is_intra_only(p->av2_cm) ||
        sb_size < 64 || sb_size > MAX_MIB_SIZE*MI_SIZE || x+sb_size > (unsigned)p->av2_cm->width ||
        y+sb_size > (unsigned)p->av2_cm->height || x+sb_size > 16*pitch || y+sb_size > 16*p->vkcf_h)
        return false;
    const uint32_t *sizes=p->vkcf_map+pitch*p->vkcf_h;
    unsigned mosaic=0;
    if(p->vkcf_level==56 && !p->is_highest_layer && p->temporal_layer_index==1)
        mosaic=vkcf_mosaic_pd0(p->scs->static_config.vkcf_session,p->vkcf_map,pitch,p->vkcf_h,
                               x,y,sb_size,p->temporal_layer_index);
    if(!mosaic && p->vkcf_level>=12 && !p->is_highest_layer &&
        (p->vkcf_level==12 || p->temporal_layer_index<2)) return false;
    // Call SVT before writing any provisional partition data.
    if(vkcf_review(p->scs->static_config.vkcf_session,1,p->temporal_layer_index))return false;
    // Check every overlapping 64x64 region before mutating the SVT tree.
    // The GPU leaves the reference mask empty when prediction is unreliable.
    // Preserve full partition search on difficult reference pictures.
    if(((p->vkcf_level>=37 && p->vkcf_level<=43) || (p->vkcf_level>=54 && p->vkcf_level<=57)) && !p->is_highest_layer) {
        for(unsigned row=y/64;row<=(y+sb_size-1)/64;row++)
            for(unsigned col=x/64;col<=(x+sb_size-1)/64;col++){
                const uint32_t vote=sizes[4*row*pitch+4*col];
                if(!(vote>>16) || ((p->vkcf_level==37 || p->vkcf_level==39 || (p->vkcf_level>=54 && p->vkcf_level<=57)) && !(vote&256u))){
                    if(!mosaic && p->vkcf_level==56)
                        mosaic=vkcf_mosaic_pd0(p->scs->static_config.vkcf_session,p->vkcf_map,pitch,p->vkcf_h,
                                               x,y,sb_size,p->temporal_layer_index);
                    if(mosaic)continue;
                    vkcf_av2_tree(p->scs->static_config.vkcf_session,UINT32_MAX);
                    return false;
                }
            }
    }
    for (unsigned row=0;row<sb_size;row+=16) {
        for (unsigned col=0;col<sb_size;col+=16) {
            unsigned side=sizes[((y+row)/16)*pitch+(x+col)/16]&255;
            if (side!=16 && side!=32 && side!=64 && !(side==128 && p->vkcf_level>=16)) return false;
            if (p->vkcf_level>=12) {
                // Start one depth coarser for smooth UHD regions. Preserve
                // the normal SVT pass for detailed reference superblocks.
                if (side==16 && (!p->is_highest_layer || p->vkcf_level==12)) return false;
                if(p->vkcf_level>=23){
                    side=MIN(side,sb_size);
                    if(side==16)side=32;
                }else side=side==128 && sb_size>=128 ? 128 : side==16 ? 32 : 64;
            }
            // Keep one consistent 128x128 split for all four siblings.
            if(mosaic){
                unsigned bit=4*(row/64)+(col/64);
                if(mosaic & (1u<<bit))side=32;
                else if((mosaic & (0x33u<<(bit&10u))) && side==128)side=64;
            }
            Pd0Info choice = {.bsize=side==128 ? BLOCK_128X128 : side==64 ? BLOCK_64X64 : side==32 ? BLOCK_32X32 : BLOCK_16X16,
                .refine_up=0, .refine_down=(p->vkcf_level==7 && side<=32)};
            for (unsigned r=0;r<4;r++) for (unsigned c=0;c<4;c++)
                ctx->pd0_info[(row/4+r)*MAX_MIB_SIZE+col/4+c]=choice;
        }
    }
    vkcf_av2_tree(p->scs->static_config.vkcf_session,0);
    return true;
}
SvtErrorType svt_aom_mode_decision_kernel_iter(void* context) {
'@
Update-Source "$f/enc_dec_process.c" '                        if (ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON) {' @'
                        uint64_t vkcf_start = vkcf_me_clock();
                        const bool vkcf_use_cpu_pd0 = ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON &&
                            !vkcf_pd0(ppcs,md_ctx,sb_size);
                        if (vkcf_use_cpu_pd0) {
'@
Update-Source "$f/enc_dec_process.c" '                        // PD1 MD Tool(s): default MD Tool(s)' @'
                        if (vkcf_use_cpu_pd0)
                            vkcf_me_time(scs->static_config.vkcf_session,2,vkcf_start);
                        vkcf_start = vkcf_me_clock();
                        // PD1 MD Tool(s): default MD Tool(s)
'@
Update-Source "$f/enc_dec_process.c" '                        // Check that the first partition isn' @'
                        vkcf_me_time(scs->static_config.vkcf_session,3,vkcf_start);
                        // Check that the first partition isn
'@

# Start after the FIFO read. Count successful work items only, excluding the
# idle wait. The nested timers (HME, full pel, PD0 and PD1) overlap these.
function Add-StageClock([string]$file,[string]$kernel,[string]$stage) {
    $path="$f/$file.c"
    $src=[IO.File]::ReadAllText($path).Replace("`r","")
    $marker="SvtErrorType svt_aom_${kernel}_kernel_iter(void* context) {"
    $i=$src.IndexOf($marker)
    if($i -lt 0){throw "Kernel $kernel"}
    $j=$src.IndexOf("`n}",$i)
    if($j -lt 0){throw "End kernel $kernel"}
    $body=$src.Substring($i,$j-$i)
    $anchor=[regex]::Match($body,'(?m)^\s*(?:SequenceControlSet\*\s+)?scs\s*=\s*(?:\(SequenceControlSet\*\))?pcs->scs;')
    $stop=[regex]::Match($body,'(?m)^\s*return (?:SVT_ErrorNone|output_status);\s*$')
    if(!$anchor.Success -or !$stop.Success -or $stop.Index -lt $anchor.Index){throw "Clock $file"}
    $next=$body.Insert($stop.Index,"`n        vkcf_me_time(vkcf_owner,vkcf_phase,vkcf_begin);")
    $next=$next.Insert($anchor.Index+$anchor.Length,"`n        void *vkcf_owner=scs->static_config.vkcf_session;`n        const unsigned vkcf_phase=$stage;`n        uint64_t vkcf_begin=vkcf_me_clock();")
    if($file -eq 'enc_dec_process'){
        # The downstream stages can recycle pcs before this worker returns.
        $next=$next.Replace('const unsigned vkcf_phase=7;',@'
const uint64_t vkcf_poc=pcs->picture_number;
        const unsigned vkcf_layer=pcs->ppcs->temporal_layer_index;
        const unsigned vkcf_is_intra=pcs->slice_type==I_SLICE;
'@)
        $next=$next.Replace('vkcf_me_time(vkcf_owner,vkcf_phase,vkcf_begin);',
            'vkcf_md_time(vkcf_owner,vkcf_begin,vkcf_poc,vkcf_layer,vkcf_is_intra);')
        if(!$next.Contains('vkcf_md_time(') -or !$next.Contains('vkcf_poc=')){throw 'MD picture clock'}
    }
    Update-Source $path $body ("#include `"vkcf_hooks.h`"`n"+$next)
}
Add-StageClock me_process motion_estimation '(in_results_ptr->task_type == TASK_TFME ? 5 : 4)'
Add-StageClock src_ops_process tpl_disp 6
Add-StageClock enc_dec_process mode_decision 7
Add-StageClock dlf_process dlf 8
Add-StageClock cdef_process cdef 9
Add-StageClock rest_process rest 10
Add-StageClock ec_process entropy_coding 11
Add-StageClock src_ops_process source_based_operations 12
Update-Source "$f/enc_mode_config.c" '#include "enc_mode_config.h"' @'
#include "enc_mode_config.h"
#include "vkcf_hooks.h"
'@
Update-Source "$f/enc_mode_config.c" '    // TUNE_VMAF: CDEF is off on the highest temporal layer' @'
    const bool vkcf_light = (pcs->vkcf_level >= 12 && !is_islice && !is_base &&
        (pcs->is_highest_layer || (pcs->vkcf_level >= 13 && pcs->vkcf_level != 25 && pcs->temporal_layer_index >= 2)));
    // Preserve explicit SVT overrides, sequence capability flags and tuning.
    // Modes 1..3 only revisit the last layer. Mode 4 keeps the original
    // filter decisions on all light pictures as a quality control.
    // At configuration time the map still has its initial route. The
    // session knows its final mode before open-loop ME publishes votes.
    const unsigned restore = vkcf_light ?
        vkcf_restore_filters(scs->static_config.vkcf_session,pcs->is_highest_layer) : 0;
    if (vkcf_light && restore!=4 && scs->static_config.cdef_level == DEFAULT)
        cdef_search_level = cdef_search_level && (!pcs->is_highest_layer || (restore&2)) ? 7 : 0;
    // TUNE_VMAF: CDEF is off on the highest temporal layer
'@
Update-Source "$f/enc_mode_config.c" '        wn = svt_aom_get_wn_filter_level_default(enc_mode, scs->static_config.fast_decode, init_input_resolution);' @'
        wn = svt_aom_get_wn_filter_level_default(enc_mode, scs->static_config.fast_decode, init_input_resolution);
        if (vkcf_light && restore!=4 && scs->static_config.enable_restoration_filtering == DEFAULT) wn=0;
'@
Update-Source "$f/enc_mode_config.c" '    // TUNE_VMAF: CCSO and GDF are off on the highest temporal layer' @'
    if (vkcf_light && restore!=4) {
        ccso_lvl=0;
        if (pcs->is_highest_layer && !(restore&1) && scs->static_config.enable_gdf == DEFAULT) gdf_level=0;
    }
    // TUNE_VMAF: CCSO and GDF are off on the highest temporal layer
'@
