// Optional NVIDIA NVTX3. Use the header bundled with Nsight Systems.
#include "diagnostic28.hpp"
#ifdef VVC_HAVE_NVTX28
#include <nvtx3/nvToolsExt.h>
#endif
namespace diag28 {
bool nvtxAvailable(){
#ifdef VVC_HAVE_NVTX28
    return true;
#else
    return false;
#endif
}
void push(const char* name){
#ifdef VVC_HAVE_NVTX28
    nvtxRangePushA(name);
#else
    (void)name;
#endif
}
void pop(){
#ifdef VVC_HAVE_NVTX28
    nvtxRangePop();
#endif
}
}
