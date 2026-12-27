#pragma once
#include "vkcf.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct vkcf_blocks vkcf_blocks;
/* One channel. Entries [0] are for DC, [1] for AC. Flat FP quantization,
   log_scale 0, table bits 3, FP bits 4. Input residuals are signed 10-bit
   differences. These analysis coefficients do not represent an AV2 packet. */
typedef struct vkcf_quant8 {
    uint32_t round[2], quant[2], dequant[2], boost;
} vkcf_quant8;
typedef struct vkcf_result8 {
    int32_t coeff[64], q[64], dq[64];
    uint32_t sad, satd;
} vkcf_result8;
VKCF_API int vkcf_blocks_open(vkcf_blocks**);
/* Consecutive raster blocks, 64 int16_t per block. Up to 1024 per call.
   Serialize calls per handle. Different handles may execute concurrently. */
VKCF_API int vkcf_blocks_run(vkcf_blocks*,const int16_t*,uint32_t count,const vkcf_quant8*,vkcf_result8*);
VKCF_API void vkcf_blocks_close(vkcf_blocks*);
#ifdef __cplusplus
}
#endif
