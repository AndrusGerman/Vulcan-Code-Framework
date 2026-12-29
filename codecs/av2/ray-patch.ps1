param([string]$AV2)
$r="$AV2/Source/Lib/Codec/resource_coordination_process.c"
$p="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $r '            if(center>=2 || moments || dip_mode){
                const unsigned words=dip_mode?VKCF_DIP_WORDS(pcs->vkcf_pitch*pcs->vkcf_h):' @'
            const unsigned rays=vkcf_ray_policy(scs->static_config.vkcf_session);
            if(center>=2 || moments || dip_mode || rays){
                const unsigned words=rays?VKCF_RAY_WORDS(pcs->vkcf_pitch,pcs->vkcf_h):
                    dip_mode?VKCF_DIP_WORDS(pcs->vkcf_pitch*pcs->vkcf_h):
'@
Update-Source $r '            if(dip_mode)pcs->vkcf_map[VKCF_DIP_START(pcs->vkcf_pitch*pcs->vkcf_h)]=0;' @'
            if(dip_mode || rays)pcs->vkcf_map[VKCF_DIP_START(pcs->vkcf_pitch*pcs->vkcf_h)]=0;
'@
Update-Source $p 'typedef struct VkcfAngleTrace {' @'
typedef struct VkcfRayTrace {
    uint64_t mask,ns;
    unsigned mode,trials,removed,rejected;
    uint32_t tags[16];
} VkcfRayTrace;
static uint64_t vkcf_ray_mask(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned mode){
    const unsigned nx=p->vkcf_pitch,ny=p->vkcf_h;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!mode||mode>6||!p->vkcf_map||!p->enhanced_pic||!nx||!ny||nx>512||ny>512||
       p->vkcf_capacity<VKCF_RAY_WORDS(nx,ny)||x<32||y<32||w<16||h<16||
       x+w>p->enhanced_pic->width||y+h>p->enhanced_pic->height||x+w>nx*16||y+h>ny*16)return 0;
    const uint32_t* data=p->vkcf_map+VKCF_DIP_START(nx*ny);
    if(data[0]!=(VKCF_RAY_TAG|mode))return 0;
    // A spanning block needs agreement across every touched quadrant.
    uint64_t mask=UINT64_MAX;
    for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        const uint32_t* q=data+1+2*(j*((nx+1)/2)+i);
        mask&=q[0]|((uint64_t)q[1]<<28);
    }
    return mask;
}
typedef struct VkcfAngleTrace {
    VkcfRayTrace ray;
'@
Update-Source $p '        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx,0);' @'
        angle.ray.mode=0;
        if(pcs->slice_type!=I_SLICE && !pcs->ppcs->temporal_layer_index){
            unsigned rays=vkcf_ray_policy(detail_owner);
            if(rays){
                angle.ray.mask=vkcf_ray_mask(pcs->ppcs,ctx,rays);
                if(angle.ray.mask){
                    angle.ray.mode=rays;
                    angle.ray.trials=angle.ray.removed=angle.ray.rejected=0;
                    angle.ray.ns=0;
                    if(!(rays&1u))memset(angle.ray.tags,0,sizeof(angle.ray.tags));
                }
            }
        }
        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx,0);
'@
Update-Source $p 'if((!angle.mask && !angle.weak) ||' 'if((!angle.mask && !angle.weak && !angle.ray.mode) ||'
Update-Source $p '            uint64_t angle_start=0,fan_start=0;' '            uint64_t angle_start=0,fan_start=0,ray_start=0;'
Update-Source $p '                            fan_start=vkcf_me_clock();
                        }
                    }' @'
                            fan_start=vkcf_me_clock();
                        }
                    }
                    // Only candidates surviving both earlier policies are eligible.
                    // Delta zero stays on the original path for every direction.
                    if(angle->ray.mode && !angle_start && !fan_start && tot_processed_cand &&
                       ctx->mds0_best_cost!=UINT64_MAX){
                        VkcfRayTrace* ray=&angle->ray;
                        const int delta=cand->mbmi.angle_delta[PLANE_TYPE_Y];
                        unsigned bit=vkcf_fan_dir(cand->mbmi.mode);
                        if(bit && delta>=-3 && delta<=3 && abs(delta)>=(ray->mode<=2?2:1)){
                            unsigned pos=0;
                            while(bit>1){bit>>=1;pos+=7;}
                            ++ray->trials;
                            if((ray->mask>>(pos+(unsigned)(delta+3)))&1u){
                                ++ray->removed;
                                if(ray->mode&1u)continue;
                                ray->tags[cand_idx/32]|=1u<<(cand_idx%32);
                                ray_start=vkcf_me_clock();
                            }
                        }
                    }
'@
Update-Source $p '            if(angle_dirs){
                if(fan_dir){' @'
            if(angle_dirs){
                if(ray_start){
                    angle->ray.ns+=vkcf_me_clock()-ray_start;
                    angle->ray.rejected+=rejected;
                }
                if(fan_dir){
'@
Update-Source $p '        if(angle.fan && angle.fan_trials){' @'
        if(angle.ray.mode && angle.ray.trials){
            unsigned missed=0;
            if(win && !(angle.ray.mode&1u)){
                const uintptr_t first=(uintptr_t)ctx->fast_cand_array,addr=(uintptr_t)cand_bf->cand;
                const uintptr_t delta=addr-first,index=delta/sizeof(ModeDecisionCandidate);
                if(addr<first || delta%sizeof(ModeDecisionCandidate) || index>=fast_candidate_total_count)missed=2;
                else if(index<512)missed=(angle.ray.tags[index/32]>>(index%32))&1u;
            }
            vkcf_ray_record(detail_owner,angle.ray.trials,angle.ray.removed,angle.ray.rejected,missed,angle.ray.ns);
        }
        if(angle.fan && angle.fan_trials){
'@
