param([string]$AV2)
$ErrorActionPreference='Stop'
$f="$AV2/Source/Lib/Codec"
$pick="$f/avm_compat/av2/encoder/pickcdef.c"
Update-Source "$f/enc_cdef.c" '    ctx.cand_mask[0]      = 0;' @'
    ctx.vkcf_session      = pcs->scs->static_config.vkcf_session;
    ctx.cand_mask[0]      = 0;
'@
Update-Source $pick '    int             best_nb_strength = 0;' @'
    VkcfJoint vkcf_result;
    const int vkcf_status=num_planes>1 && sb_count>0 ?
        vkcf_joint(ctx->vkcf_session,sb_count,TOTAL_STRENGTHS,&mse[0][0][0],&mse[1][0][0],
                   cand[0],cand[1],ncand,&vkcf_result):0;
    int             best_nb_strength = 0;
'@
$call=@'
            tot_mse = joint_strength_search_dual(
                best_lev0, best_lev1, nb_strengths, mse, sb_count, (const int (*)[TOTAL_STRENGTHS])cand, ncand);
'@
Update-Source $pick $call @'
            const int slot = nb_strengths-1;
            const size_t bytes = sizeof(int)*nb_strengths;
            if (vkcf_status==1) {
                tot_mse=vkcf_result.costs[slot];
                memcpy(best_lev0,vkcf_result.y[slot],bytes);
                memcpy(best_lev1,vkcf_result.uv[slot],bytes);
            } else {
                tot_mse = joint_strength_search_dual(
                    best_lev0, best_lev1, nb_strengths, mse, sb_count, (const int (*)[TOTAL_STRENGTHS])cand, ncand);
                if (vkcf_status==2)
                    vkcf_joint_compare(ctx->vkcf_session,tot_mse!=vkcf_result.costs[slot] ||
                        memcmp(best_lev0,vkcf_result.y[slot],bytes) || memcmp(best_lev1,vkcf_result.uv[slot],bytes));
            }
'@
