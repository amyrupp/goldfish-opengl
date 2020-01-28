#include <android/hardware/graphics/allocator/3.0/IAllocator.h>
#include <android/hardware/graphics/mapper/3.0/IMapper.h>

using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;

using ::android::hardware::graphics::common::V1_2::PixelFormat;

namespace AllocatorV3 = ::android::hardware::graphics::allocator::V3_0;
namespace MapperV3 = ::android::hardware::graphics::mapper::V3_0;

using IAllocator3 = AllocatorV3::IAllocator;
using IMapper3 = MapperV3::IMapper;
using Error3 = MapperV3::Error;
using BufferDescriptorInfo = IMapper3::BufferDescriptorInfo;


class GoldfishAllocator : public IAllocator3 {
public:
    Return<void> dumpDebugInfo(dumpDebugInfo_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> allocate(const hidl_vec<uint32_t>& rawDescriptor,
                          uint32_t count,
                          allocate_cb hidl_cb) {
        BufferDescriptorInfo descriptor;

        if (decodeBufferDescriptorInfo(rawDescriptor, &descriptor)) {
            allocateImpl(descriptor, count, hidl_cb);
        } else {
            hidl_cb(Error3::BAD_DESCRIPTOR, 0, {});
        }

        return {};
    }

private:
    // see GoldfishMapper::encodeBufferDescriptorInfo
    static bool decodeBufferDescriptorInfo(const hidl_vec<uint32_t>& raw,
                                           BufferDescriptorInfo* d) {
        if (raw.size() == 6) {
            d->width = raw[0];
            d->height = raw[1];
            d->layerCount = raw[2];
            d->format = static_cast<PixelFormat>(raw[3]);
            d->usage = raw[4] | (uint64_t(raw[5]) << (sizeof(uint32_t) * CHAR_BIT));

            return true;
        } else {
            return false;
        }
    }

    void allocateImpl(const BufferDescriptorInfo& descriptor,
                      uint32_t count,
                      const allocate_cb& hidl_cb) {
        uint32_t stride = 0;
        hidl_vec<hidl_handle> handles(count);

        for (uint32_t i = 0; i < count; ++i) {
            Error3 e = allocateOne(descriptor, &stride, &handles[i]);
            if (e != Error3::NONE) {
                for (uint32_t j = 0; j < i; ++j) {
                    freeOne(handles[j]);
                }

                hidl_cb(e, 0, {});
                return;
            }
        }

        hidl_cb(Error3::NONE, stride, handles);
    }

    Error3 allocateOne(const BufferDescriptorInfo& /*descriptor*/,
                       uint32_t* /*outStride*/,
                       hidl_handle* /*h*/) {
        return Error3::NONE;
    }

    void freeOne(hidl_handle /*h*/) {}
};

extern "C" IAllocator3* HIDL_FETCH_IAllocator(const char* /*name*/) {
    return new GoldfishAllocator;
}
