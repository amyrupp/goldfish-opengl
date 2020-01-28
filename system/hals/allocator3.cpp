#include <android/hardware/graphics/allocator/3.0/IAllocator.h>

using ::android::hardware::graphics::allocator::V3_0::IAllocator;

using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;

class GoldfishAllocator : public IAllocator {
public:
    Return<void> dumpDebugInfo(dumpDebugInfo_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> allocate(const hidl_vec<uint32_t>& /*descriptor*/,
                          uint32_t /*count*/,
                          allocate_cb /*_hidl_cb*/) {
        return {};
    }
};

extern "C" IAllocator* HIDL_FETCH_IAllocator(const char* /*name*/) {
    return new GoldfishAllocator;
}
