#pragma once

#include <inttypes.h>

namespace android {

// The offset and stride of a video frame plane.
struct VideoFramePlane {
    uint32_t mOffset;
    uint32_t mStride;
};

enum class HalPixelFormat : uint32_t {
    UNKNOWN = 0x0,
    YCbCr_420_888 = 0x23,
    YV12 = 0x32315659,
    NV12 = 0x3231564e,
};

enum class InputCodec {
    H264,
    VP8,
    VP9,
};

} // namespace android
