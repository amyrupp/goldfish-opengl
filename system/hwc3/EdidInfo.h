#pragma once

#include <cinttypes>
#include <optional>
#include <string_view>

namespace aidl::android::hardware::graphics::composer3::impl {

struct EdidInfo {
    uint32_t mWidthMillimeters = 0;
    uint32_t mHeightMillimeters = 0;

    static std::optional<EdidInfo> parse(std::basic_string_view<uint8_t> blob);
};

}  // namespace aidl::android::hardware::graphics::composer3::impl
