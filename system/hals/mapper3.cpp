#include <android/hardware/graphics/mapper/3.0/IMapper.h>

using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;

namespace MapperV3 = ::android::hardware::graphics::mapper::V3_0;

typedef MapperV3::IMapper IMapper3;
typedef MapperV3::Error Error3;

class GoldfishMapper : public IMapper3 {
public:
    Return<void> createDescriptor(const BufferDescriptorInfo& /*description*/, createDescriptor_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> importBuffer(const hidl_handle& /*rawHandle*/, importBuffer_cb /*_hidl_cb*/) {
        return {};
    }

    Return<Error3> freeBuffer(void* /*buffer*/) {
        return Error3::NONE;
    }

    Return<Error3> validateBufferSize(void* /*buffer*/, const BufferDescriptorInfo& /*description*/, uint32_t /*stride*/) {
        return Error3::NONE;
    }

    Return<void> getTransportSize(void* /*buffer*/, getTransportSize_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> lock(void* /*buffer*/, uint64_t /*cpuUsage*/, const Rect& /*accessRegion*/, const hidl_handle& /*acquireFence*/, lock_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> lockYCbCr(void* /*buffer*/, uint64_t /*cpuUsage*/, const Rect& /*accessRegion*/, const hidl_handle& /*acquireFence*/, lockYCbCr_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> unlock(void* /*buffer*/, unlock_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> isSupported(const IMapper::BufferDescriptorInfo& /*description*/, isSupported_cb /*_hidl_cb*/) {
        return {};
    }
};

extern "C" IMapper3* HIDL_FETCH_IMapper(const char* /*name*/) {
    return new GoldfishMapper;
}
