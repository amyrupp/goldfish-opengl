#include <android/hardware/graphics/mapper/3.0/IMapper.h>
#include "cb_handle_30.h"

using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;

namespace MapperV3 = ::android::hardware::graphics::mapper::V3_0;

using IMapper3 = MapperV3::IMapper;
using Error3 = MapperV3::Error;

class GoldfishMapper : public IMapper3 {
public:
    Return<void> importBuffer(const hidl_handle& /*rawHandle*/,
                              importBuffer_cb /*_hidl_cb*/) {
        return {};
    }

    Return<Error3> freeBuffer(void* /*buffer*/) {
        return Error3::NONE;
    }

    Return<void> lock(void* /*buffer*/,
                      uint64_t /*cpuUsage*/,
                      const Rect& /*accessRegion*/,
                      const hidl_handle& /*acquireFence*/,
                      lock_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> lockYCbCr(void* /*buffer*/,
                           uint64_t /*cpuUsage*/,
                           const Rect& /*accessRegion*/,
                           const hidl_handle& /*acquireFence*/,
                           lockYCbCr_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> unlock(void* /*buffer*/, unlock_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> createDescriptor(const BufferDescriptorInfo& description,
                                  createDescriptor_cb hidl_cb) {
        hidl_vec<uint32_t> raw;
        encodeBufferDescriptorInfo(description, &raw);
        hidl_cb(Error3::NONE, raw);
        return {};
    }

    Return<void> isSupported(const IMapper::BufferDescriptorInfo& description,
                             isSupported_cb hidl_cb) {
        auto r = isSupportedImpl(description);
        hidl_cb(r.first, r.second);
        return {};
    }

    Return<Error3> validateBufferSize(void* buffer,
                                      const BufferDescriptorInfo& descriptor,
                                      uint32_t stride) {
        const cb_handle_30_t* cb = cb_handle_30_t::from(buffer);
        return cb ? validateBufferSizeImpl(*cb, descriptor, stride) : Error3::BAD_BUFFER;
    }

    Return<void> getTransportSize(void* buffer,
                                  getTransportSize_cb hidl_cb) {
        const cb_handle_30_t* cb = cb_handle_30_t::from(buffer);
        if (cb) {
            hidl_cb(Error3::NONE, cb->numFds, cb->numInts);
        } else {
            hidl_cb(Error3::BAD_BUFFER, 0, 0);
        }

        return {};
    }

    std::pair<Error3, bool> isSupportedImpl(
            const IMapper::BufferDescriptorInfo& /*description*/) const {
        return {Error3::NONE, true};  // TODO
    }

    Error3 validateBufferSizeImpl(const cb_handle_t& /*cb*/,
                                  const BufferDescriptorInfo& /*descriptor*/,
                                  uint32_t /*stride*/) {
        return Error3::NONE;  // TODO
    }

    static void encodeBufferDescriptorInfo(const BufferDescriptorInfo& d,
                                           hidl_vec<uint32_t>* raw) {
        raw->resize(5);

        (*raw)[0] = d.width;
        (*raw)[1] = d.height;
        (*raw)[2] = d.layerCount;
        (*raw)[3] = static_cast<uint32_t>(d.format);
        (*raw)[4] = d.usage & UINT32_MAX;
    }
};

extern "C" IMapper3* HIDL_FETCH_IMapper(const char* /*name*/) {
    return new GoldfishMapper;
}
