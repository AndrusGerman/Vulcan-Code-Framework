#include <vkcf/vkcf.h>
#include <stdio.h>
#define CHECK(e) do { if (!(e)) { fprintf(stderr,"failed at %d: %s\n",__LINE__,#e); return 1; } } while(0)

int main(int argc, char **argv) {
    vkcf_job_v1 j={0};
    CHECK(vkcf_abi_version()==VKCF_ABI_VERSION);
    CHECK(vkcf_has_codec("vvc") && vkcf_has_codec("H266"));
    CHECK(!vkcf_has_codec("unknown") && !vkcf_has_codec(NULL));
    CHECK(vkcf_encode_file(NULL)==VKCF_INVALID);
    CHECK(vkcf_encode_file(&j)==VKCF_INVALID);
    j.struct_size=sizeof(j);
    j.codec="unknown";
    CHECK(vkcf_encode_file(&j)==VKCF_UNSUPPORTED);
    j.codec="vvc";
    CHECK(vkcf_encode_file(&j)==VKCF_INVALID);
    if(argc==1) return 0;
    CHECK(argc==2);
    j.input=argv[1]; j.threads=8; j.qp=30;
    j.output="cpu.mkv";
    CHECK(vkcf_encode_file(&j)==VKCF_OK);
    j.backend=VKCF_VULKAN_RD30;
    j.output="gpu1.mkv";
    CHECK(vkcf_encode_file(&j)==VKCF_OK);
    j.output="gpu2.mkv";
    CHECK(vkcf_encode_file(&j)==VKCF_OK);
    return 0;
}
