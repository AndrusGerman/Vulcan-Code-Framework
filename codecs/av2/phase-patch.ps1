param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Copy-Item "$PSScriptRoot/phase-pick.h" "$AV2/Source/API/vkcf_phase_pick.h"
Update-Source $path '                     unsigned int*,int_mv*,const VkcfCenterQuery*,void*);' @'
                     unsigned int*,int_mv*,const VkcfCenterQuery*,void*,const VkcfPhaseHint*);
#include "vkcf_phase_pick.h"
'@
Update-Source $path '    VkcfCenterQuery query;
    int besterr;' @'
    VkcfCenterQuery query;
    void* phase_owner=pcs->scs->static_config.vkcf_session;
    VkcfPhaseHint hint={0};
    const PictureParentControlSet* owner=pcs->ppcs;
    if(xd->bd==AVM_BITS_10 && ctx->pd_pass==PD_PASS_1 && owner->vkcf_level==56 &&
       ctx->blk_geom->bwidth*ctx->blk_geom->bheight>1024 && ref>=0 && ref<7 &&
       ms_params.forced_stop!=FULL_PEL && pb_mv_precision>=MV_PRECISION_HALF_PEL &&
       ctx->blk_org_x+ctx->blk_geom->bwidth<=owner->enhanced_pic->width &&
       ctx->blk_org_y+ctx->blk_geom->bheight<=owner->enhanced_pic->height){
        const unsigned policy=vkcf_phase_policy(phase_owner);
        if(policy && (policy>=5 || owner->temporal_layer_index>0) &&
           (policy>=3 || owner->is_highest_layer) && !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
            hint.mode=policy;
            hint.pme=search_stage==SPEL_PME;
            if(policy>=7){
                hint.steps=vkcf_response_steps(owner->vkcf_map,owner->vkcf_capacity,owner->vkcf_pitch,owner->vkcf_h,
                    ctx->blk_org_x,ctx->blk_org_y,ctx->blk_geom->bwidth,ctx->blk_geom->bheight,
                    (unsigned)ref,owner->temporal_layer_index);
            }else hint.valid=vkcf_phase_pick(owner->vkcf_map,owner->vkcf_capacity,owner->vkcf_pitch,owner->vkcf_h,
                ctx->blk_org_x,ctx->blk_org_y,ctx->blk_geom->bwidth,ctx->blk_geom->bheight,(unsigned)ref,
                policy,subpel_start_mv.col,subpel_start_mv.row,&hint.dx,&hint.dy);
        }
    }
    int besterr;
'@
Update-Source $path '                                 &query,pcs->scs->static_config.vkcf_session);' @'
                                 &query,pcs->scs->static_config.vkcf_session,NULL);
    }else if(hint.mode){
        besterr=vkcf_seed_search(xd,cm,&ms_params,subpel_start_mv,&best_mv,&not_used,&pred_sse,NULL,
                                 NULL,phase_owner,&hint);
'@
$m="$AV2/Source/Lib/Codec/avm_compat/av2/encoder/mcomp2.c"
Update-Source $m '                     const VkcfCenterQuery* seed,void* session) {' @'
                     const VkcfCenterQuery* seed,void* session,const VkcfPhaseHint* hint) {
'@
Update-Source $m '  if (!round) return besterr;

  for (int iter = 0; iter < round; ++iter) {
    MV iter_center_mv = *bestmv;' @'
  if (!round) return besterr;
  MV response_mv=*bestmv;
  unsigned response_err=besterr;

  for (int iter = 0; iter < round; ++iter) {
    MV iter_center_mv = *bestmv;
'@
Update-Source $m 'last_mv_search_list,NULL,NULL);' 'last_mv_search_list,NULL,NULL,NULL);'
Update-Source $m '    if(seed && seed->taps && !iter && hstep==4 && !iter_center_mv.row && !iter_center_mv.col){' @'
    // Probe at most one neighbor on the real reconstruction. In audit
    // mode all outputs are private and the untouched SVT loop runs below.
    MV phase_mv=iter_center_mv;
    unsigned phase_err=besterr;
    int shadow=0;
    if(!iter && hint && hint->mode<7 && hstep==4){
      const unsigned area=var_params->w*var_params->h;
      MV candidate=iter_center_mv;
      candidate.col+=hint->dx;
      candidate.row+=hint->dy;
      const unsigned moved=hint->dx!=0 || hint->dy!=0;
      if(!hint->valid || !av2_is_subpelmv_in_range(mv_limits,candidate)){
        vkcf_phase_record(session,hint->pme,area,0,0,0,0);
      }else{
        unsigned phase_sse=*sse1;
        int phase_dist=*distortion,improved=0;
        if(moved)check_better(xd,cm,&candidate,&phase_mv,mv_limits,var_params,mv_cost_params,
                              &phase_err,&phase_sse,&phase_dist,&improved);
        if(hint->mode&1u){
          *bestmv=phase_mv;
          besterr=phase_err;
          *sse1=phase_sse;
          *distortion=phase_dist;
          vkcf_phase_record(session,hint->pme,area,1,moved,improved,0);
          hstep>>=1;
          continue;
        }
        shadow=1;
      }
    }
    if(seed && seed->taps && !iter && hstep==4 && !iter_center_mv.row && !iter_center_mv.col){
'@
Update-Source $m '    hstep >>= 1;
  }

  return besterr;
}

int av2_find_best_sub_pixel_tree(' @'
    if(hint && hint->mode>=7){
      if(!iter && (!hint->steps || hint->steps>=(unsigned)round)){
        vkcf_phase_record(session,hint->pme,var_params->w*var_params->h,0,0,0,0);
      }else if(hint->steps && hint->steps<(unsigned)round){
        if((unsigned)(iter+1)==hint->steps){
          if(hint->mode&1u){
            vkcf_phase_record(session,hint->pme,var_params->w*var_params->h,1,0,0,0);
            break;
          }
          response_mv=*bestmv;
          response_err=besterr;
        }
        if(iter+1==round)vkcf_phase_record(session,hint->pme,var_params->w*var_params->h,1,0,0,
            CHECK_MV_EQUAL(response_mv,*bestmv) && response_err==besterr);
      }
    }
    if(shadow)vkcf_phase_record(session,hint->pme,var_params->w*var_params->h,1,
        hint->dx!=0 || hint->dy!=0,!CHECK_MV_EQUAL(phase_mv,iter_center_mv),
        CHECK_MV_EQUAL(phase_mv,*bestmv) && phase_err==besterr);
    hstep >>= 1;
  }

  return besterr;
}

int av2_find_best_sub_pixel_tree(
'@
