param([string]$AV2)
$p="$AV2/Source/Lib/Codec/enc_dec_process.c"
Update-Source $p '       p->is_highest_layer || !p->temporal_layer_index || (side!=128 && side!=256) ||' @'
       p->is_highest_layer || (side!=128 && side!=256) ||
'@
Update-Source $p '    unsigned mode=vkcf_seed_policy(p->scs->static_config.vkcf_session);
    if(!mode || (mode<=2 && p->temporal_layer_index<2))return false;
    seed->policy=mode;
    const uint32_t* words=p->vkcf_map+11*tiles;' @'
    const unsigned root=vkcf_root_policy(p->scs->static_config.vkcf_session);
    const unsigned mode=root?root:vkcf_seed_policy(p->scs->static_config.vkcf_session);
    if(!mode || (!root && (!p->temporal_layer_index || (mode<=2 && p->temporal_layer_index<2))))return false;
    if(root && cells<=15*tiles+((pitch+7)/8)*((height+7)/8))return false;
    seed->policy=mode;
    const uint32_t* words=p->vkcf_map+(root?15:11)*tiles;
'@
Update-Source $p '    if(difficult>(mode>=3 && p->temporal_layer_index>=2?side/128:0u))return false;' @'
    const unsigned limit=root?(mode<=2?0u:mode<=4?(side/128)*(side/128):16u):
                              (mode>=3 && p->temporal_layer_index>=2?side/128:0u);
    if(difficult>limit)return false;
'@
Update-Source $p 'static bool vkcf_seed_try(PictureParentControlSet* p,ModeDecisionContext* ctx,unsigned side,VkcfSeed* seed){' @'
// Sample the same upper-left 4x4 unit of each 16x16 cell as the
// partition-match counter. No original image or pixel data leaves SVT.
static void vkcf_measure_roots(PictureParentControlSet* p,ModeDecisionContext* ctx,unsigned side,const VkcfSeed* seed){
    unsigned bins[48][9]={{0}};
    const unsigned pitch=p->vkcf_pitch,cols=(pitch+3)/4,tiles=cols*((p->vkcf_h+3)/4);
    for(unsigned y=0;y<side;y+=16)for(unsigned x=0;x<side;x+=16){
        const unsigned ox=ctx->sb_origin_x+x,oy=ctx->sb_origin_y+y;
        const unsigned vote=p->vkcf_map[pitch*p->vkcf_h+(oy/16)*pitch+ox/16];
        const unsigned mask=(vote>>10)&63;
        const unsigned confidence=mask==63?3:mask==31?2:mask==15?1:0;
        const unsigned code=p->vkcf_map[11*tiles+(oy/64)*cols+ox/64];
        const unsigned cost=ox<32||oy<32?255:(code>>(8*((ox/32)%2+2*((oy/32)%2))))&255;
        const unsigned texture=cost<=8?0:cost<=24?1:cost<=48?2:3;
        const unsigned guess=vkcf_seed_side(seed,x,y);
        unsigned* counts=bins[(guess==32?0:guess==64?16:32)+4*confidence+texture];
        const Pd0Info* v=ctx->pd0_info+(y/4)*MAX_MIB_SIZE+x/4;
        if(v->bsize==BLOCK_INVALID){counts[6]++;continue;}
        const unsigned w=block_size_wide[v->bsize],h=block_size_high[v->bsize];
        counts[w!=h?5:w<32?0:w==32?1:w==64?2:w==128?3:4]++;
        counts[7]+=v->refine_up!=0;
        counts[8]+=v->refine_down!=0;
    }
    vkcf_root_histogram(p->scs->static_config.vkcf_session,p->temporal_layer_index,bins);
}
static bool vkcf_seed_try(PictureParentControlSet* p,ModeDecisionContext* ctx,unsigned side,VkcfSeed* seed){
'@
Update-Source $p '                                matches=vkcf_seed_cells(&seed,md_ctx,sb_size,false);' @'
                                matches=vkcf_seed_cells(&seed,md_ctx,sb_size,false);
                                if(vkcf_root_policy(scs->static_config.vkcf_session))
                                    vkcf_measure_roots(ppcs,md_ctx,sb_size,&seed);
'@
