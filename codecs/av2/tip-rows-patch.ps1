param([string]$AV2)
$ErrorActionPreference='Stop'
$t="$AV2/Source/Lib/Codec/avm_compat/av2/common/tip.c"
Update-Source $t 'static AVM_INLINE void decide_tip_setting_and_setup_tip_frame(
    AV2_COMMON *const cm, PictureBufferDesc *source_pic) {' @'
#include "vkcf_hooks.h"
typedef struct VkcfTipJob {
    AV2_COMMON *cm;
    MACROBLOCKD *worker[8];
    int rows,cols,unit;
} VkcfTipJob;
static void vkcf_tip_range(void *opaque,unsigned id,unsigned begin,unsigned end){
    VkcfTipJob *job=(VkcfTipJob*)opaque;
    MACROBLOCKD *xd=job->worker[id];
    const int step=job->unit>>TMVP_MI_SZ_LOG2;
    for(unsigned i=begin;i<end;i++){
        tip_build_frame_row(job->cm,xd,(int)i*step,0,job->rows,job->cols,job->cols,
                            job->unit,MAX_BLOCK_SIZE_WITH_SAME_MV,0);
    }
}
// Only the final 10-bit reference build writes disjoint planes here.
// No previous-frame MV publication, border extension or scratch is shared.
static int vkcf_build_rows(AV2_COMMON *cm,MACROBLOCKD *xd,void *owner){
    const unsigned n=vkcf_tip_workers(owner);
    if(n<2||n>8||cm->seq_params.bit_depth!=AVM_BITS_10||TMVP_MI_SZ_LOG2!=3||
       cm->seq_params.subsampling_x!=1||cm->seq_params.subsampling_y!=1||
       av2_num_planes(cm)!=3||cm->features.tip_frame_mode!=TIP_FRAME_AS_REF)return 0;
    VkcfTipJob job={0};
    job.cm=cm;
    job.worker[0]=xd;
    job.rows=ROUND_POWER_OF_TWO(cm->mi_params.mi_rows,TMVP_SHIFT_BITS);
    job.cols=ROUND_POWER_OF_TWO(cm->mi_params.mi_cols,TMVP_SHIFT_BITS);
    job.unit=get_unit_bsize_for_tip_frame(cm->features.tip_frame_mode,cm->tip_interp_filter,
                    cm->seq_params.enable_tip_refinemv)==BLOCK_16X16?16:8;
    const int step=job.unit>>TMVP_MI_SZ_LOG2;
    if(job.rows<16||job.rows%step||job.cols%step)return 0;
    YV12_BUFFER_CONFIG *buf=&cm->tip_ref.tip_frame->buf;
    uint16_t *serial=NULL;
    if(vkcf_tip_rows_audit(owner)){
        size_t samples=0;
        for(int p=0;p<3;p++)samples+=(size_t)buf->crop_widths[p!=0]*buf->crop_heights[p!=0];
        SVT_CALLOC_NO_CHECK(serial,samples,sizeof(*serial));
        if(!serial){vkcf_tip_rows_check(owner,0,1);return 0;}
        tip_build_frame(cm,xd,0);
        size_t at=0;
        for(int p=0;p<3;p++)for(int y=0;y<buf->crop_heights[p!=0];y++){
            unsigned width=buf->crop_widths[p!=0];
            memcpy(serial+at,buf->buffers[p]+(size_t)y*buf->strides[p!=0],width*sizeof(*serial));
            at+=width;
        }
    }
    unsigned ready=1;
    for(;ready<n;ready++){
        MACROBLOCKD *priv=NULL;
        SVT_CALLOC_NO_CHECK(priv,1,sizeof(*priv));
        if(!priv)break;
        if(tip_init_xd(cm,priv)){SVT_FREE(priv);break;}
        job.worker[ready]=priv;
    }
    if(ready==n){
        vkcf_tip_rows(owner,job.rows/step,vkcf_tip_range,&job);
        avm_extend_frame_borders(buf,av2_num_planes(cm),cm->decoding);
        if(serial){
            size_t at=0;
            unsigned bad=0;
            for(int p=0;p<3;p++)for(int y=0;y<buf->crop_heights[p!=0];y++){
                const uint16_t* line=buf->buffers[p]+(size_t)y*buf->strides[p!=0];
                for(int x=0;x<buf->crop_widths[p!=0];x++)bad+=line[x]!=serial[at++];
            }
            vkcf_tip_rows_check(owner,at,bad);
        }
    }
    if(serial){SVT_FREE(serial);}
    for(unsigned i=1;i<ready;i++){
        tip_free_xd_scratch(job.worker[i]);
        SVT_FREE(job.worker[i]);
    }
    return ready==n;
}

static AVM_INLINE void decide_tip_setting_and_setup_tip_frame(
    AV2_COMMON *const cm, PictureBufferDesc *source_pic, void *owner) {
'@
Update-Source $t '    tip_build_frame(cm, xd, 0 /* copy_refined_mvs */);
  }

  tip_free_xd_scratch(xd);' @'
    if(!vkcf_build_rows(cm,xd,owner))tip_build_frame(cm, xd, 0 /* copy_refined_mvs */);
  }

  tip_free_xd_scratch(xd);
'@
Update-Source $t 'decide_tip_setting_and_setup_tip_frame(cm, source_pic);' 'decide_tip_setting_and_setup_tip_frame(cm, source_pic, owner);'
