#pragma once
#include <memory>
struct AVFrame;
namespace vkcf {
class Direct {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Direct();
    ~Direct();
    bool unpack(AVFrame*,uint8_t* dst[3],int stride[3]);
};
}
