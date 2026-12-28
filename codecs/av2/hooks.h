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
VKCF_ME uint64_t vkcf_me_clock(void);
VKCF_ME void vkcf_me_time(void*,unsigned,uint64_t);
VKCF_ME int vkcf_av2_field(void*,const uint8_t*,uint32_t,uint32_t,uint32_t,uint64_t,uint32_t*,uint32_t);
VKCF_ME void vkcf_av2_leaf(void*,unsigned);
VKCF_ME void vkcf_av2_tree(void*,unsigned);
VKCF_ME void vkcf_me_search(void*,vkcf_sad_cpu,uint8_t*,uint32_t,uint8_t*,uint32_t,uint32_t,uint32_t,
                            uint64_t*,int16_t*,int16_t*,uint32_t,uint8_t,int16_t,int16_t);
#ifdef __cplusplus
}
#endif
