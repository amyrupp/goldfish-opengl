#pragma once

#include <string>

namespace android {

// Defines the names of all supported components.
struct GoldfishComponentName {
    static const std::string kH264Decoder;
    static const std::string kVP8Decoder;
    static const std::string kVP9Decoder;

    // Return true if |name| is a valid component name.
    static bool isValid(const char *name);

    // Return true if |name| is a encoder name.
    // Note that |name| should be a valid component name.
    static bool isEncoder(const char *name);
};

} // namespace android
