#define LOG_TAG "GoldfishComponentCommon"

#include <goldfish_codec2/common/GoldfishComponentCommon.h>

#include <log/log.h>

namespace android {

const std::string GoldfishComponentName::kH264Decoder =
    "c2.goldfish.avc.decoder";
const std::string GoldfishComponentName::kVP8Decoder =
    "c2.goldfish.vp8.decoder";
const std::string GoldfishComponentName::kVP9Decoder =
    "c2.goldfish.vp9.decoder";

// static
bool GoldfishComponentName::isValid(const char *name) {
    return name == kH264Decoder || name == kVP8Decoder || name == kVP9Decoder;
}

// static
bool GoldfishComponentName::isEncoder(const char *name) {
    ALOG_ASSERT(isValid(name));

    (void)name;
    // no encoder
    return false;
}

} // namespace android
