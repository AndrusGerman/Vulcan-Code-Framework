#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifdef VKCF_BUILD
#define VKCF_ME __declspec(dllexport)
#else
#define VKCF_ME __declspec(dllimport)
#endif
typedef void (*vkcf_sad_cpu)(uint8_t*,uint32_t,uint8_t*,uint32_t,uint32_t,uint32_t,
                            uint64_t*,int16_t*,int16_t*,uint32_t,uint8_t,int16_t,int16_t);
VKCF_ME void* vkcf_me_open(int mode, const char* report);
VKCF_ME int vkcf_me_close(void*);
VKCF_ME void* vkcf_storage_scope(void*);
VKCF_ME int vkcf_storage_take(uint64_t,void**);
VKCF_ME int vkcf_storage_return(void*);
VKCF_ME int vkcf_mi_register(void*,uint64_t,unsigned,unsigned);
VKCF_ME int vkcf_frame_table(void*,unsigned,uint64_t,void**);
VKCF_ME int vkcf_compact_pools(void*);
VKCF_ME unsigned vkcf_restore_filters(void*,unsigned);
// Request the standard SVT search instead of a particular shortcut.
VKCF_ME unsigned vkcf_review(void*,unsigned,unsigned);
VKCF_ME void vkcf_pool_ref(void*,unsigned);
VKCF_ME void vkcf_pool_sample(void*,unsigned,unsigned);
VKCF_ME int vkcf_cdef_enabled(void*);
typedef struct VkcfJoint {
    uint64_t costs[8];
    int y[8][8],uv[8][8];
} VkcfJoint;
VKCF_ME int vkcf_joint(void*,unsigned,unsigned,const uint64_t*,const uint64_t*,
                       const int*,const int*,const int*,VkcfJoint*);
VKCF_ME void vkcf_joint_compare(void*,unsigned);
VKCF_ME unsigned vkcf_budget_uses_votes(void*);
VKCF_ME int vkcf_budget_picture(void*,uint64_t,uint32_t,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME unsigned vkcf_budget_delta(void*,uint32_t,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_frame_size(void*,uint64_t,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME int vkcf_planes_enabled(void*);
VKCF_ME int vkcf_dlf_pool(void*);
VKCF_ME void vkcf_dlf_slot(void*,uint64_t,int);
VKCF_ME void vkcf_planes_saved(void*,unsigned,uint64_t,uint64_t);
VKCF_ME int vkcf_tip_bypass(void*);
VKCF_ME int vkcf_lr_probe(void*,const uint16_t*,unsigned,const uint16_t*,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_lr_decision(void*,int,unsigned);
VKCF_ME int vkcf_tip_enabled(void*);
typedef void (*VkcfTipRow)(void*,unsigned,unsigned,unsigned);
VKCF_ME unsigned vkcf_tip_workers(void*);
VKCF_ME int vkcf_tip_rows_audit(void*);
VKCF_ME void vkcf_tip_rows(void*,unsigned,VkcfTipRow,void*);
VKCF_ME void vkcf_tip_rows_check(void*,uint64_t,unsigned);
// Third plane aliases center search only in profiles where that search is disabled.
// Low two header bits must stay zero for vkcf_get_center().
#define VKCF_RECON_TAG 0x52454300u
#define VKCF_MOMENTS_PRESENT 64u
#define VKCF_MOMENTS_AUDIT 128u
typedef struct VkcfMomentSource {
    uintptr_t plane[3];
    unsigned stride[3];
} VkcfMomentSource;
#define VKCF_MOMENT_WORDS ((unsigned)(sizeof(VkcfMomentSource)/sizeof(uint32_t)))
#define VKCF_RMV_TAG 0x524d5600u
#define VKCF_RMV_INDEX(cells) (1u+VKCF_MOMENT_WORDS+19u*(cells))
typedef struct VkcfRmvView {
    VkcfMomentSource source;
    const uint32_t* table;
    const void* worker;
    unsigned nx,ny,mode;
    unsigned queries,aligned,pairs,matched,reversed,errors;
    unsigned probes,centres,forced;
} VkcfRmvView;
VKCF_ME unsigned vkcf_rmv_policy(void*);
VKCF_ME void vkcf_rmv_record(void*,const VkcfRmvView*);
typedef struct VkcfTplPlane {
    const uint16_t* pixels;
    uint32_t stride,view;
    uint64_t poc;
} VkcfTplPlane;
typedef struct VkcfTplScore { uint32_t err, index; } VkcfTplScore;
VKCF_ME unsigned vkcf_tpl_mode(void*);
VKCF_ME unsigned vkcf_tpl_search(void*,unsigned,unsigned,const VkcfTplPlane*,unsigned,const uint32_t*,VkcfTplScore*);
VKCF_ME unsigned vkcf_tpl_search32(void*,unsigned,unsigned,const VkcfTplPlane*,unsigned,const uint32_t*,VkcfTplScore*);
VKCF_ME void vkcf_tpl_wide_count(void*,unsigned,unsigned);
VKCF_ME void vkcf_tpl_count(void*,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_tpl_sad_count(void*,unsigned,unsigned,unsigned);
VKCF_ME unsigned vkcf_tip_moments(void*);
VKCF_ME unsigned vkcf_rd_distortion(void*);
VKCF_ME void vkcf_rd_record(void*,unsigned,unsigned,unsigned,unsigned);
typedef struct VkcfTip8 {
    uint32_t *mv,*result;
    const uint16_t* ref[2];
    unsigned stride[2],w,h,mode,capacity;
    unsigned queries,eligible,early,moving,fractional,off_grid,changed,errors;
} VkcfTip8;
VKCF_ME unsigned vkcf_tip8_policy(void*);
VKCF_ME void vkcf_tip8_record(void*,const VkcfTip8*);
VKCF_ME int vkcf_tip_predict(void*,unsigned,unsigned,const uint16_t*,unsigned,const uint16_t*,unsigned,
                             const uint16_t*,unsigned,const uint32_t*,unsigned,uint32_t*,unsigned,unsigned,unsigned,VkcfTip8*);
VKCF_ME int vkcf_tip_extended(void*,unsigned,unsigned,const uint16_t*,unsigned,const uint16_t*,unsigned,
                              const uint16_t*,unsigned,const uint32_t*,unsigned,uint32_t*,unsigned,unsigned,unsigned);
VKCF_ME int vkcf_tip_map(void*,unsigned,unsigned,const uint16_t*,unsigned,const uint16_t*,unsigned,
                         const uint16_t*,unsigned,const uint32_t*,unsigned,uint32_t*,unsigned,unsigned);
VKCF_ME void vkcf_recon_used(void*,unsigned);
VKCF_ME int vkcf_tip_probe(void*,unsigned,unsigned,const uint16_t*,unsigned,const uint16_t*,unsigned,
                           const uint16_t*,unsigned,const uint32_t*,unsigned);
VKCF_ME int vkcf_cdef_direct(void*);
VKCF_ME void vkcf_cdef_saved(void*,unsigned,unsigned,int);
typedef struct VkcfCdefUv {
    const uint16_t *u,*u_src,*v,*v_src;
    unsigned mask;
    unsigned source_stride, uv_stride, uv_source_stride;
} VkcfCdefUv;
VKCF_ME unsigned vkcf_cdef_dispatch(void*,const uint16_t*,unsigned,unsigned,unsigned,uint32_t*,const uint16_t*,unsigned,int,const VkcfCdefUv*);
VKCF_ME void vkcf_cdef_cost(void*,unsigned,unsigned);
VKCF_ME void vkcf_cdef_used(void*,unsigned,unsigned);
VKCF_ME uint64_t vkcf_me_clock(void);
VKCF_ME void vkcf_md_time(void*,uint64_t,uint64_t,unsigned,unsigned);
VKCF_ME void vkcf_me_time(void*,unsigned,uint64_t);
typedef struct VkcfMePlane {
    const uint8_t* data;
    unsigned stride;
    uint64_t id;
} VkcfMePlane;
VKCF_ME int vkcf_av2_open_enabled(void*);
// Compact grids in the tail of the picture map. Each grid stores one
// 32-bit vote per complete aligned block. Together they fit in 3*cells.
#define VKCF_DIP_GRIDS 7u
#define VKCF_DIP_START(cells) (1u+VKCF_MOMENT_WORDS+20u*(cells))
#define VKCF_DIP_WORDS(cells) (VKCF_DIP_START(cells)+1u+3u*(cells))
#define VKCF_DIP_TAG 0xD1900000u
static inline unsigned vkcf_dip_shape(unsigned i,unsigned *bw,unsigned *bh){
    static const unsigned char sizes[7][2]={{16,16},{32,32},{64,64},{16,32},{32,16},{32,64},{64,32}};
    if(i>=VKCF_DIP_GRIDS)return 0;
    *bw=sizes[i][0];*bh=sizes[i][1];return 1;
}
VKCF_ME unsigned vkcf_dip_policy(void*);
VKCF_ME void vkcf_dip_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME void vkcf_av2_open_prepare_dip(void*,const void*,const VkcfMePlane*,unsigned,unsigned,unsigned,
                                      uint32_t*,unsigned,unsigned*,const void*);
VKCF_ME void vkcf_av2_open_prepare(void*,const void*,const VkcfMePlane*,unsigned,unsigned,unsigned,
                                   uint32_t*,unsigned,unsigned*);
VKCF_ME const void* vkcf_av2_open_segment(void*,const void*);
VKCF_ME int vkcf_av2_open_read(void*,const void*,unsigned,unsigned,unsigned,unsigned,void*,void*);
VKCF_ME int vkcf_av2_open_consume(void*,const void*,unsigned,unsigned,unsigned,unsigned,void*,void*);
VKCF_ME void vkcf_av2_open_release(void*,const void*);
typedef struct VkcfCenterQuery {
    const uint32_t* base;
    const uint32_t* index;
    unsigned stride,step,columns,rows,taps,audit;
} VkcfCenterQuery;
VKCF_ME void vkcf_half_used(void*,unsigned,unsigned,unsigned,unsigned);
typedef struct VkcfCenterPlane {const uint16_t* data;unsigned stride,view;uint64_t poc;} VkcfCenterPlane;
VKCF_ME void vkcf_center_request(void*,unsigned,unsigned,unsigned,unsigned);
VKCF_ME int vkcf_warp_ref_skip(void*,unsigned,unsigned);
VKCF_ME int vkcf_warp_skip(void*,unsigned);
VKCF_ME void vkcf_screen_check(void*,unsigned);
VKCF_ME void vkcf_screen_result(void*,unsigned,unsigned);
VKCF_ME unsigned vkcf_warp_cache_policy(void*);
VKCF_ME void vkcf_warp_reuse(void*,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_warp_extra(void*,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME int vkcf_center_enabled(void*);
VKCF_ME unsigned vkcf_center_dispatch(void*,const VkcfCenterPlane*,unsigned,unsigned,unsigned,uint32_t*,unsigned);
VKCF_ME void vkcf_center_used(void*,unsigned,unsigned);
VKCF_ME int vkcf_av2_md_enabled(void*);
VKCF_ME void vkcf_av2_far(void*,unsigned,uint64_t);
VKCF_ME void vkcf_av2_admitted(void*,unsigned,unsigned,uint64_t);
VKCF_ME void vkcf_av2_fast_record(void*,unsigned,unsigned,unsigned,const uint64_t*);
VKCF_ME void vkcf_pd1_phase(void*,unsigned,unsigned,const uint64_t*);
VKCF_ME void vkcf_pd1_search(void*,unsigned,unsigned,unsigned,uint64_t);
typedef struct VkcfPhaseHint { unsigned mode,pme,valid,steps; int dx,dy; } VkcfPhaseHint;
VKCF_ME unsigned vkcf_phase_policy(void*);
VKCF_ME unsigned vkcf_margin_policy(void*);
VKCF_ME unsigned vkcf_scout_policy(void*);
#define VKCF_RAY_TAG 0x52415900u
#define VKCF_RAY_WORDS(pitch,rows) (VKCF_DIP_START((pitch)*(rows))+1u+2u*(((pitch)+1u)/2u)*(((rows)+1u)/2u))
VKCF_ME unsigned vkcf_ray_policy(void*);
VKCF_ME void vkcf_ray_record(void*,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_origin_policy(void*);
VKCF_ME void vkcf_origin_used(void*,unsigned,unsigned);
VKCF_ME void vkcf_scout_record(void*,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME void vkcf_margin_record(void*,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME void vkcf_phase_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_av2_md_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,const uint64_t*);
typedef struct VkcfTfPic {
    const uint8_t *hi[3], *lo[3];
    uint16_t *dst[3];
    unsigned stride[3];
} VkcfTfPic;
VKCF_ME int vkcf_av2_temporal(void*,const VkcfTfPic*,unsigned,unsigned,unsigned,int,unsigned*,unsigned*);
VKCF_ME int vkcf_av2_field(void*,const uint8_t*,uint32_t,uint32_t,uint32_t,uint64_t,uint32_t*,uint32_t);
VKCF_ME void vkcf_av2_leaf(void*,unsigned);
VKCF_ME unsigned vkcf_close_split(void*,const uint32_t*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME unsigned vkcf_plan_pd1(void*,const uint32_t*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME unsigned vkcf_mosaic_pd0(void*,const uint32_t*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_av2_tree(void*,unsigned);
VKCF_ME void vkcf_local_record(void*,unsigned,unsigned);
VKCF_ME unsigned vkcf_gate_rank(void*,const uint32_t*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
#define VKCF_KEY_ANGLE_TAG 0x4b413200u
VKCF_ME void vkcf_key_angles(void*,const VkcfMePlane*,unsigned,unsigned,uint32_t*,unsigned);
VKCF_ME unsigned vkcf_angle_policy(void*);
VKCF_ME unsigned vkcf_quota_policy(void*);
VKCF_ME void vkcf_quota_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_fan_policy(void*);
VKCF_ME void vkcf_fan_record(void*,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME void vkcf_av2_open_prepare_layer(void*,const void*,const VkcfMePlane*,unsigned,unsigned,unsigned,
                                        uint32_t*,unsigned,unsigned*,const void*,unsigned);
VKCF_ME void vkcf_angle_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_intra_gate_policy(void*);
VKCF_ME void vkcf_intra_gate_record(void*,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_contest_policy(void*);
VKCF_ME void vkcf_contest_search(void*,unsigned,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_contest_record(void*,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_tx_policy(void*);
VKCF_ME void vkcf_tx_result(void*,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_root_policy(void*);
VKCF_ME void vkcf_root_refines(void*,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_root_histogram(void*,unsigned,const unsigned (*)[11]);
VKCF_ME unsigned vkcf_seed_policy(void*);
VKCF_ME void vkcf_seed_record(void*,unsigned,unsigned,unsigned,const unsigned*,unsigned,uint64_t);
VKCF_ME unsigned vkcf_finish_policy(void*);
VKCF_ME void vkcf_finish_record(void*,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_stop_policy(void*);
VKCF_ME void vkcf_stop_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,uint64_t);
VKCF_ME unsigned vkcf_early_policy(void*);
VKCF_ME void vkcf_early_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME unsigned vkcf_rank_policy(void*);
VKCF_ME void vkcf_rank_record(void*,unsigned,unsigned,const unsigned*,const unsigned*);
VKCF_ME void vkcf_gate_record(void*,unsigned,unsigned,unsigned,unsigned,unsigned);
VKCF_ME void vkcf_av2_pair_stats(void*,unsigned,unsigned);
VKCF_ME void vkcf_av2_intra_stats(void*,unsigned);
VKCF_ME void* vkcf_gdf_begin(void*,int,const int16_t*,const int16_t*,const int32_t*,const int8_t*,const int (*)[2]);
VKCF_ME int vkcf_gdf_frame(void*,unsigned,unsigned,const uint16_t*,unsigned,uint16_t*,unsigned,
                           const uint16_t*,unsigned,const uint16_t*,const uint16_t*,unsigned,unsigned);
VKCF_ME int vkcf_gdf_unit(void*,unsigned,unsigned,const uint16_t*,unsigned,uint16_t*,unsigned,
        const uint16_t*,unsigned,uint16_t*const*,unsigned,const uint32_t*,unsigned,
        int64_t*,int64_t*,int64_t*,int64_t*,int64_t*);
VKCF_ME void vkcf_gdf_check(void*,int64_t,const int64_t*);
VKCF_ME void vkcf_gdf_flush(void*);
VKCF_ME int vkcf_gdf_resident(void*);
VKCF_ME int vkcf_gdf_apply(void*,unsigned,unsigned,unsigned,const int*,const int64_t*);
VKCF_ME void vkcf_gdf_publish(void*);
VKCF_ME void vkcf_gdf_end(void*);
VKCF_ME void vkcf_me_search(void*,vkcf_sad_cpu,uint8_t*,uint32_t,uint8_t*,uint32_t,uint32_t,uint32_t,
                            uint64_t*,int16_t*,int16_t*,uint32_t,uint8_t,int16_t,int16_t);
#ifdef __cplusplus
}
#endif
