param([string]$AV2)
$p="$AV2/Source/Lib/Codec/enc_dec_process.c"
Update-Source $p 'static unsigned vkcf_seed_cells(const VkcfSeed* seed,ModeDecisionContext* ctx,unsigned side,bool apply){' @'
// For rectangular policies the two masks are mutually exclusive. They
// replace four 32x32 leaves with a pair sharing one orientation.
static BLOCK_SIZE vkcf_seed_rect(const VkcfSeed* seed,unsigned x,unsigned y){
    unsigned word=seed->roots[(y/128)*2+x/128];
    unsigned slot=(x/64%2)+2*(y/64%2);
    if(word&(1u<<(12+slot)))return BLOCK_64X32;
    if(word&(1u<<(16+slot)))return BLOCK_32X64;
    return BLOCK_32X32;
}
static unsigned vkcf_seed_cells(const VkcfSeed* seed,ModeDecisionContext* ctx,unsigned side,bool apply){
'@
Update-Source $p '        Pd0Info* unit=ctx->pd0_info+(y/4)*MAX_MIB_SIZE+x/4;' @'
        if(size==32 && seed->policy>=19){
            info.bsize=vkcf_seed_rect(seed,x,y);
        }else if(size==32 && seed->policy>=13){
            const unsigned word=seed->roots[(y/128)*2+x/128];
            const unsigned bit=(x/64%2)+2*(y/64%2);
            info.refine_up=(word>>(12+bit))&1u;
            info.refine_down=(word>>(16+bit))&1u;
        }
        Pd0Info* unit=ctx->pd0_info+(y/4)*MAX_MIB_SIZE+x/4;
'@
Update-Source $p '        if((word&~0x71fu)!=0xd4000000u || ((word&16u)&&(word&15u)) || ((word>>8)&7u)>4)return false;' @'
        const unsigned fields=mode>=13?0xff71fu:0x71fu;
        const unsigned up=(word>>12)&15u,down=(word>>16)&15u;
        if((word&~fields)!=0xd4000000u || ((word&16u)&&(word&15u)) || ((word>>8)&7u)>4 ||
           (mode>=25 && down) || (mode>=27 && !p->temporal_layer_index && up) ||
           (mode>=19 && (up&down)) || ((up|down)&~word) || ((mode==13||mode==14)&&down) || ((mode==15||mode==16)&&up))return false;
'@
Update-Source $p '    seed->accepted=1;
    if(!(mode&1u))return false;' @'
    seed->accepted=1;
    if(mode>=13){
        unsigned up=0,down=0;
        for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++){
            up+=(seed->roots[i]>>(12+j))&1u;
            down+=(seed->roots[i]>>(16+j))&1u;
        }
        vkcf_root_refines(p->scs->static_config.vkcf_session,p->temporal_layer_index,up,down);
    }
    if(!(mode&1u))return false;
'@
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
    // In intermediate reference layers, defer a whole SB to native PD0
    // if over a quarter of its 64x64 nodes were flagged as difficult.
    if((mode==29 || mode==30) && p->temporal_layer_index>0 && p->temporal_layer_index<4 &&
       difficult>(side/128)*(side/128))return false;
'@
Update-Source $p 'static bool vkcf_seed_try(PictureParentControlSet* p,ModeDecisionContext* ctx,unsigned side,VkcfSeed* seed){' @'
// Sample the same upper-left 4x4 unit of each 16x16 cell as the
// partition-match counter. No original image or pixel data leaves SVT.
static void vkcf_measure_roots(PictureParentControlSet* p,ModeDecisionContext* ctx,unsigned side,const VkcfSeed* seed){
    unsigned bins[80][11]={{0}};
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
        unsigned kind=guess==32?0:guess==64?1:2;
        if(!kind && seed->policy>=19){
            BLOCK_SIZE shape=vkcf_seed_rect(seed,x,y);
            if(shape==BLOCK_64X32)kind=3;
            if(shape==BLOCK_32X64)kind=4;
        }
        unsigned* counts=bins[16*kind+4*confidence+texture];
        const Pd0Info* v=ctx->pd0_info+(y/4)*MAX_MIB_SIZE+x/4;
        if(v->bsize==BLOCK_INVALID){counts[6]++;continue;}
        const unsigned w=block_size_wide[v->bsize],h=block_size_high[v->bsize];
        counts[w!=h?5:w<32?0:w==32?1:w==64?2:w==128?3:4]++;
        counts[9]+=v->bsize==BLOCK_64X32;
        counts[10]+=v->bsize==BLOCK_32X64;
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
