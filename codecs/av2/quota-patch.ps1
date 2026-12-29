param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static bool vkcf_gpu_leaf(' @'
typedef struct VkcfQuotaDecision {
    unsigned total,weight[4],after,area,better;
    uint64_t start,ns;
} VkcfQuotaDecision;
// Exact area overlap for subblocks not aligned on the 16x16 motion grid.
// A zero cell is unobserved (partial ME tile), never a cheap prediction.
static unsigned vkcf_quota_weight(const PictureParentControlSet* p,unsigned x,unsigned y,unsigned w,unsigned h){
    const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if(!p->vkcf_map || !tiles || cells<=14*tiles || p->vkcf_capacity<2*cells ||
       !w || !h || x+w>nx*64 || y+h>ny*64 || x+w>p->enhanced_pic->width ||
       y+h>p->enhanced_pic->height)return 0;
    unsigned sum=0;
    for(unsigned j=y/16;j<=(y+h-1)/16;j++){
        const unsigned height=MIN(y+h,16*(j+1))-MAX(y,16*j);
        for(unsigned i=x/16;i<=(x+w-1)/16;i++){
            const unsigned width=MIN(x+w,16*(i+1))-MAX(x,16*i);
            const unsigned word=p->vkcf_map[11*tiles+(j/4)*nx+i/4];
            const unsigned code=(word>>(2*((j&3)+4*(i&3))))&3u;
            if(!code)return 0;
            sum+=width*height*(1u<<(code-1));
        }
    }
    return sum;
}
static void vkcf_quota_init(const PictureParentControlSet* p,const PC_TREE* node,PARTITION_TYPE partition,
                            unsigned count,VkcfQuotaDecision* q){
    for(unsigned k=0;k<count;k++){
        int row,col;
        BLOCK_SIZE size;
        svt_aom_get_av2_partition_subblock_info(k,node->bsize,partition,&row,&col,&size);
        const unsigned weight=vkcf_quota_weight(p,(node->mi_col+col)*MI_SIZE,(node->mi_row+row)*MI_SIZE,
                                                   block_size_wide[size],block_size_high[size]);
        if(!weight){q->total=0;return;}
        q->weight[k]=weight;
        q->total+=weight;
    }
}
// The exact fraction is split into quotient and remainder to avoid
// multiplying a potentially large 64-bit RD cost by the total weight.
static bool vkcf_quota_stop(const VkcfQuotaDecision* q,unsigned i,unsigned count,unsigned policy,
                            int64_t best,int64_t paid){
    if(!q->total || best<=0 || best==INT64_MAX || paid<=0 || paid>=best)return false;
    unsigned rest=0;
    for(unsigned k=i;k<count;k++)rest+=q->weight[k];
    const unsigned factor=policy<=2?55u:policy<=4?78u:96u;
    const uint64_t num=(uint64_t)rest*factor,den=(uint64_t)q->total*100u;
    const uint64_t estimate=((uint64_t)best/den)*num+(((uint64_t)best%den)*num)/den;
    return (uint64_t)(best-paid)<=estimate;
}
static bool vkcf_gpu_leaf(
'@
Update-Source $path '    unsigned vkcf_tested_node=0,vkcf_voted_node=0;' @'
    VkcfQuotaDecision quota_trace[3];
    const unsigned quota_policy=pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 &&
        !chroma_tree && !in_intra_region && !frame_is_intra_only(cm) && ctx->hbd_md &&
        !pc_tree->is_region_root && block_size_wide[pc_tree->bsize]>=16 && block_size_high[pc_tree->bsize]>=16 &&
        block_size_wide[pc_tree->bsize]<=128 && block_size_high[pc_tree->bsize]<=128?
        vkcf_quota_policy(pcs->scs->static_config.vkcf_session):0;
    if(quota_policy)memset(quota_trace,0,sizeof(quota_trace));
    unsigned vkcf_tested_node=0,vkcf_voted_node=0;
'@
Update-Source $path '        const int sub_blocks      = svt_aom_num_av2_partition_subblocks(partition);' @'
        const int sub_blocks      = svt_aom_num_av2_partition_subblocks(partition);
        VkcfQuotaDecision* quota=NULL;
        if(quota_policy && !forced_partition && !search_none_after_rect && sub_blocks>1 && sub_blocks<=4 &&
           best_partition==PARTITION_NONE && pc_tree->rdc.valid && pc_tree->no_split_rdc.valid &&
           pc_tree->blk_data && is_inter_block(&pc_tree->blk_data->mbmi,pc_tree->tree_type) &&
           !svt_av2_is_lossless_segment(pcs,pc_tree->blk_data->segment_id) &&
           (pcs->ppcs->is_highest_layer || pcs->ppcs->temporal_layer_index>=1 || quota_policy>=5)){
            if(partition==PARTITION_HORZ)quota=&quota_trace[0];
            else if(partition==PARTITION_VERT)quota=&quota_trace[1];
            else if(partition==PARTITION_SPLIT)quota=&quota_trace[2];
        }
'@
Update-Source $path '            // searched only once a sub-block gets past the split cost checks above' @'
            // Record only new decisions, after all native stopping rules.
            if(quota && i && !quota->after){
                if(i==1)vkcf_quota_init(pcs->ppcs,pc_tree,partition,sub_blocks,quota);
                if(vkcf_quota_stop(quota,i,sub_blocks,quota_policy,pc_tree->rdc.rd_cost,partition_cost)){
                    quota->after=i;
                    quota->area=block_size_wide[pc_tree->bsize]*block_size_high[pc_tree->bsize]*
                        (sub_blocks-i)/sub_blocks;
                    if(quota_policy&1u){valid_partition=false;break;}
                    quota->start=vkcf_me_clock();
                }
            }
            // searched only once a sub-block gets past the split cost checks above
'@
Update-Source $path '        const PARTITION_TYPE prev_best_partition = best_partition;' @'
        if(quota && quota->start){
            quota->ns=vkcf_me_clock()-quota->start;
            quota->better=valid_partition && partition_cost<pc_tree->rdc.rd_cost;
        }
        const PARTITION_TYPE prev_best_partition = best_partition;
'@
Update-Source $path '    if(vkcf_tested_node){' @'
    if(quota_policy){
        for(unsigned k=0;k<3;k++){
            const VkcfQuotaDecision* q=&quota_trace[k];
            if(!q->total)continue;
            const PARTITION_TYPE shape=k==0?PARTITION_HORZ:k==1?PARTITION_VERT:PARTITION_SPLIT;
            vkcf_quota_record(pcs->scs->static_config.vkcf_session,k,q->after,q->area,q->better,
                q->after && best_partition==shape,q->ns);
        }
    }
    if(vkcf_tested_node){
'@
