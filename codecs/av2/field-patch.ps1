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
    object_ptr->vkcf_capacity = ((init_data_ptr->picture_width+15)/16)*((init_data_ptr->picture_height+15)/16);
    if (object_ptr->vkcf_capacity) {
        SVT_MALLOC(object_ptr->vkcf_map, object_ptr->vkcf_capacity * sizeof(uint32_t));
    }
'@
Update-Source "$f/pcs.c" 'static void picture_parent_control_set_dctor(Ptr ptr) {' @'
static void picture_parent_control_set_dctor(Ptr ptr) {
    PictureParentControlSet *owner = (PictureParentControlSet*)ptr;
    if (owner->vkcf_map) { SVT_FREE(owner->vkcf_map); }
'@
Update-Source "$f/pic_analysis_process.c" 'SvtErrorType svt_aom_picture_analysis_kernel_iter(void* context) {' @'
#include "vkcf_hooks.h"
SvtErrorType svt_aom_picture_analysis_kernel_iter(void* context) {
'@
Update-Source "$f/pic_analysis_process.c" 'pcs->enhanced_unscaled_pic = pcs->enhanced_pic;' @'
pcs->enhanced_unscaled_pic = pcs->enhanced_pic;
        pcs->vkcf_level = 0;
'@
Update-Source "$f/pic_analysis_process.c" 'svt_aom_picture_pre_processing_operations(pcs, scs);' @'
svt_aom_picture_pre_processing_operations(pcs, scs);
                pcs->vkcf_pitch = (input_pic->width+15)/16;
                pcs->vkcf_h = (input_pic->height+15)/16;
                pcs->vkcf_level = vkcf_av2_field(scs->static_config.vkcf_session, input_pic->y_buffer,
                    input_pic->y_stride, input_pic->width, input_pic->height, pcs->picture_number,
                    pcs->vkcf_map, pcs->vkcf_capacity);
'@
Update-Source "$f/product_coding_loop.c" 'bool svt_av2_pick_partition(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* pc_tree,' @'
#include "vkcf_hooks.h"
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
        // Prune only optional subtrees with a legal, costed no-split winner.
        if (pcs->ppcs->vkcf_level && best_partition == PARTITION_NONE && !forced_partition &&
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
SvtErrorType svt_aom_mode_decision_kernel_iter(void* context) {
'@
Update-Source "$f/enc_dec_process.c" '                        if (ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON) {' @'
                        uint64_t vkcf_start = vkcf_me_clock();
                        if (ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON) {
'@
Update-Source "$f/enc_dec_process.c" '                        // PD1 MD Tool(s): default MD Tool(s)' @'
                        if (ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON)
                            vkcf_me_time(scs->static_config.vkcf_session,2,vkcf_start);
                        vkcf_start = vkcf_me_clock();
                        // PD1 MD Tool(s): default MD Tool(s)
'@
Update-Source "$f/enc_dec_process.c" '                        // Check that the first partition isn' @'
                        vkcf_me_time(scs->static_config.vkcf_session,3,vkcf_start);
                        // Check that the first partition isn
'@
