param([string]$AV2)
$path="$AV2/Source/Lib/Codec/enc_dec_process.c"
Update-Source $path 'static bool vkcf_pd0(PictureParentControlSet *p, ModeDecisionContext *ctx, unsigned sb_size) {' @'
typedef struct VkcfSeed {
    unsigned policy, accepted, roots[4], leaves[3];
} VkcfSeed;
// One GPU word covers a complete 128x128 subtree. Validate every word
// before touching pd0_info. Preserve the native path for partial SBs.
static unsigned vkcf_seed_side(const VkcfSeed* seed,unsigned x,unsigned y){
    unsigned root=seed->roots[(y/128)*2+x/128];
    return root&16u?128u:root&(1u<<((x/64%2)+2*(y/64%2)))?32u:64u;
}
static unsigned vkcf_seed_cells(const VkcfSeed* seed,ModeDecisionContext* ctx,unsigned side,bool apply){
    unsigned matches=0;
    for(unsigned y=0;y<side;y+=16)for(unsigned x=0;x<side;x+=16){
        unsigned size=vkcf_seed_side(seed,x,y);
        Pd0Info info={.bsize=size==128?BLOCK_128X128:size==64?BLOCK_64X64:BLOCK_32X32,
                      .refine_up=0,.refine_down=0};
        Pd0Info* unit=ctx->pd0_info+(y/4)*MAX_MIB_SIZE+x/4;
        if(!apply){matches+=unit->bsize==info.bsize;continue;}
        for(unsigned j=0;j<4;j++)for(unsigned i=0;i<4;i++)unit[j*MAX_MIB_SIZE+i]=info;
    }
    return matches;
}
static bool vkcf_seed_try(PictureParentControlSet* p,ModeDecisionContext* ctx,unsigned side,VkcfSeed* seed){
    const unsigned x=ctx->sb_origin_x,y=ctx->sb_origin_y,pitch=p->vkcf_pitch,height=p->vkcf_h;
    if(p->vkcf_level!=56 || frame_is_intra_only(p->av2_cm) || !p->vkcf_map ||
       p->is_highest_layer || !p->temporal_layer_index || (side!=128 && side!=256) ||
       side>MAX_MIB_SIZE*MI_SIZE || ((x|y)&127u) || x+side>(unsigned)p->av2_cm->width ||
       y+side>(unsigned)p->av2_cm->height || x+side>16*pitch || y+side>16*height)return false;
    const unsigned cells=pitch*height,tiles=((pitch+3)/4)*((height+3)/4);
    if(!tiles || cells<=14*tiles || p->vkcf_capacity<2*cells)return false;
    unsigned mode=vkcf_seed_policy(p->scs->static_config.vkcf_session);
    if(!mode || (mode<=2 && p->temporal_layer_index<2))return false;
    seed->policy=mode;
    const uint32_t* words=p->vkcf_map+11*tiles;
    const unsigned stride=(pitch+7)/8;
    unsigned difficult=0;
    for(unsigned j=0;j<side/128;j++)for(unsigned i=0;i<side/128;i++){
        unsigned word=words[(y/128+j)*stride+x/128+i];
        if((word&~0x71fu)!=0xd4000000u || ((word&16u)&&(word&15u)) || ((word>>8)&7u)>4)return false;
        difficult+=(word>>8)&7u;
        seed->roots[2*j+i]=word;
    }
    if(difficult>(mode>=3 && p->temporal_layer_index>=2?side/128:0u))return false;
    for(unsigned j=0;j<side;j+=64)for(unsigned i=0;i<side;i+=64){
        unsigned size=vkcf_seed_side(seed,i,j);
        if(size==128)seed->leaves[2]+=!((i|j)&127u);
        else if(size==64)++seed->leaves[1];
        else seed->leaves[0]+=4;
    }
    seed->accepted=1;
    if(!(mode&1u))return false;
    vkcf_seed_cells(seed,ctx,side,true);
    vkcf_av2_tree(p->scs->static_config.vkcf_session,0);
    return true;
}
static bool vkcf_pd0(PictureParentControlSet *p, ModeDecisionContext *ctx, unsigned sb_size) {
'@
Update-Source $path '                        const bool vkcf_use_cpu_pd0 = ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON &&
                            !vkcf_pd0(ppcs,md_ctx,sb_size);' @'
                        VkcfSeed seed={0};
                        const bool vkcf_use_cpu_pd0 = ppcs->multi_pass_pd_level == MULTI_PASS_PD_ON &&
                            !vkcf_pd0(ppcs,md_ctx,sb_size) && !vkcf_seed_try(ppcs,md_ctx,sb_size,&seed);
'@
Update-Source $path '                        vkcf_start = vkcf_me_clock();
                        // PD1 MD Tool(s): default MD Tool(s)
                        md_ctx->pd_pass = PD_PASS_1;' @'
                        if(seed.policy){
                            unsigned matches=0;
                            uint64_t ns=0;
                            if(seed.accepted && vkcf_use_cpu_pd0){
                                ns=vkcf_me_clock()-vkcf_start;
                                matches=vkcf_seed_cells(&seed,md_ctx,sb_size,false);
                            }
                            vkcf_seed_record(scs->static_config.vkcf_session,ppcs->temporal_layer_index,
                                seed.accepted,sb_size,seed.leaves,matches,ns);
                        }
                        vkcf_start = vkcf_me_clock();
                        // PD1 MD Tool(s): default MD Tool(s)
                        md_ctx->pd_pass = PD_PASS_1;
'@
