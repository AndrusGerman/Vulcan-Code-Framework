#ifndef VKCF_H
#define VKCF_H
#include <stdint.h>
#include <stddef.h>
#ifdef VKCF_BUILD
#define VKCF_API __declspec(dllexport)
#else
#define VKCF_API __declspec(dllimport)
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define VKCF_ABI_VERSION 1
enum vkcf_result { VKCF_OK=0, VKCF_FAILED=1, VKCF_GPU_ERROR=2, VKCF_INVALID=3, VKCF_UNSUPPORTED=4, VKCF_BUSY=5 };
enum vkcf_backend { VKCF_CPU=0, VKCF_VULKAN_RD30=1, VKCF_AV2_HME=2, VKCF_AV2_AUTO=3 };
/* UTF-8, caller owns all strings until return. Use a fresh .mkv (VVC) or .ivf (AV2) path.
   duration_seconds=0 encodes to EOF. One synchronous job per process. */
typedef struct vkcf_job_v1 {
    uint32_t struct_size;
    const char *codec, *input, *output;
    uint32_t backend, threads, qp, start_seconds, duration_seconds;
} vkcf_job_v1;
VKCF_API uint32_t vkcf_abi_version(void);
VKCF_API int vkcf_has_codec(const char *codec);
VKCF_API int vkcf_encode_file(const vkcf_job_v1 *job);
/* Windows CLI bridge, accepts argv including program name. */
VKCF_API int vkcf_run_w(int argc, wchar_t **argv);
#ifdef __cplusplus
}
#endif
#endif
