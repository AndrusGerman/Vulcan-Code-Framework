param([string]$AV2)
$c="$AV2/Source/Lib/Codec"
$common="$c/avm_compat/av2/common/av2_common_int.h"
Copy-Item "$PSScriptRoot/mi-layout.h" "$AV2/Source/API/vkcf_mi_layout.h"
Update-Source $common '  BLOCK_SIZE mi_alloc_bsize;' @'
  BLOCK_SIZE mi_alloc_bsize;
  uint8_t vkcf_mi_tiled;
'@
Update-Source $common '  return mi_alloc_row * mi_params->mi_alloc_stride + mi_alloc_col;
}' @'
  return mi_alloc_row * mi_params->mi_alloc_stride + mi_alloc_col;
}

#include "vkcf_mi_layout.h"
static INLINE int vkcf_mb_idx(const CommonModeInfoParams *const p,int row,int col) {
  if (!p->vkcf_mi_tiled) return get_alloc_mi_idx(p,row,col);
  return (int)vkcf_mi_tile_slot((unsigned)p->mi_alloc_stride,(unsigned)row,(unsigned)col);
}
'@
# Keep the original sub-MI indices and all grid and transform strides.
Update-Source $common '  const int mi_alloc_idx = get_alloc_mi_idx(mi_params, mi_row, mi_col);
  mi_params->mi_grid_base[mi_grid_idx] = &mi_params->mi_alloc[mi_alloc_idx];' @'
  const int mi_alloc_idx = get_alloc_mi_idx(mi_params, mi_row, mi_col);
  mi_params->mi_grid_base[mi_grid_idx] = &mi_params->mi_alloc[vkcf_mb_idx(mi_params,mi_row,mi_col)];
'@
Update-Source $common '      get_alloc_mi_idx(mi_params, mi_row + blk_row, mi_col + blk_col);' '      vkcf_mb_idx(mi_params, mi_row + blk_row, mi_col + blk_col);'
Update-Source $common '        const int mi_alloc_idx = get_alloc_mi_idx(' '        const int mi_alloc_idx = vkcf_mb_idx('
Update-Source "$c/adaptive_mv_pred.c" 'get_alloc_mi_idx(mi_params,' 'vkcf_mb_idx(mi_params,' 3
Update-Source "$c/pcs.c" '        mi_params->mi_alloc_size = alloc_mi_size;' @'
        mi_params->mi_alloc_size = alloc_mi_size;
        mi_params->vkcf_mi_tiled = (mi_params->mi_alloc_bsize == BLOCK_4X4 &&
            vkcf_mi_register(mi_params->mi_alloc,sizeof(*mi_params->mi_alloc)*(size_t)alloc_mi_size,
                             mi_params->mi_alloc_stride,aligned_mi_rows));
'@
