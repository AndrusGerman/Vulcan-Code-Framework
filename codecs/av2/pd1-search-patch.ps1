param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
# Limit timing to calls inside the PD1 setup interval, including when
# the encoder reuses these routines in other decision passes.
foreach($name in 'read_refine_me_mvs','md_subpel_me_unpruned_refs','pme_search'){
    $arg=if($name -eq 'pme_search'){', PictureBufferDesc* input_pic'}else{''}
    $signature="static void $name(PictureControlSet* pcs, ModeDecisionContext* ctx$arg"
    Update-Source $path "$signature) {" "$signature, void* timing_owner) {"
    $call=if($arg){"$name(pcs, ctx, input_pic"}else{"$name(pcs, ctx"}
    Update-Source $path "$call);" "$call, profile_setup ? detail_owner : NULL);"
}
$call='                md_me_refinement(pcs, ctx, input_pic, input_origin_index, ref, &me_mv.x, &me_mv.y);'
Update-Source $path $call @'
                const Mv inherited=me_mv;
                const uint64_t tick=timing_owner?vkcf_me_clock():0;
                md_me_refinement(pcs, ctx, input_pic, input_origin_index, ref, &me_mv.x, &me_mv.y);
                if(timing_owner)vkcf_pd1_search(timing_owner,0,blk_geom->bwidth*blk_geom->bheight,
                    me_mv.as_int!=inherited.as_int,tick);
'@
$call='                ctx->post_subpel_me_mv_cost[ref] = md_subpel_search(SPEL_ME, pcs, ctx, local_ctrls, ref, &me_mv);'
Update-Source $path $call @'
                const Mv before_me=me_mv;
                const uint64_t tick=timing_owner?vkcf_me_clock():0;
                ctx->post_subpel_me_mv_cost[ref] = md_subpel_search(SPEL_ME, pcs, ctx, local_ctrls, ref, &me_mv);
                if(timing_owner)vkcf_pd1_search(timing_owner,local_ctrls.max_precision==FULL_PEL?1:2,
                    blk_geom->bwidth*blk_geom->bheight,before_me.as_int!=me_mv.as_int,tick);
'@
$call=@'
            ctx->post_subpel_me_mv_cost[ref] = md_subpel_search(
                SPEL_ME, pcs, ctx, ctx->md_subpel_me_ctrls, ref, &me_mv);
'@
Update-Source $path $call @'
            const uint64_t tick=timing_owner?vkcf_me_clock():0;
            ctx->post_subpel_me_mv_cost[ref] = md_subpel_search(
                SPEL_ME, pcs, ctx, ctx->md_subpel_me_ctrls, ref, &me_mv);
            if(timing_owner)vkcf_pd1_search(timing_owner,3,ctx->blk_geom->bwidth*ctx->blk_geom->bheight,
                ctx->fp_me_mv[ref].as_int!=me_mv.as_int,tick);
'@
$call=@'
        md_full_pel_search(pcs,
                           ctx,
                           input_pic,
                           ref_pic,
                           input_origin_index,
                           ctx->md_pme_ctrls.dist_type,
'@
Update-Source $path $call ("        const uint64_t tick=timing_owner?vkcf_me_clock():0;`n"+$call)
Update-Source $path '                           &pme_mv_cost,
                           hbd_md);' @'
                           &pme_mv_cost,
                           hbd_md);
        if(timing_owner)vkcf_pd1_search(timing_owner,4,ctx->blk_geom->bwidth*ctx->blk_geom->bheight,
            best_search_mv.as_int!=best_mvp.as_int,tick);
'@
$call=@'
            post_subpel_pme_mv_cost = (uint32_t)md_subpel_search(
                SPEL_PME, pcs, ctx, ctx->md_subpel_pme_ctrls, ref, &best_search_mv);
'@
Update-Source $path $call @'
            const Mv before_pme=best_search_mv;
            const uint64_t sub_tick=timing_owner?vkcf_me_clock():0;
            post_subpel_pme_mv_cost = (uint32_t)md_subpel_search(
                SPEL_PME, pcs, ctx, ctx->md_subpel_pme_ctrls, ref, &best_search_mv);
            if(timing_owner)vkcf_pd1_search(timing_owner,5,ctx->blk_geom->bwidth*ctx->blk_geom->bheight,
                best_search_mv.as_int!=before_pme.as_int,sub_tick);
'@
