/*
 * Copyright 2019 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <cutils/native_handle.h>
#include <android/hardware/graphics/allocator/3.0/IAllocator.h>
#include <android/hardware/graphics/mapper/3.0/IMapper.h>

#include "cbmanager.h"

namespace android {
namespace {
using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_vec;
using ::android::hardware::graphics::common::V1_2::PixelFormat;
using ::android::hardware::graphics::common::V1_0::BufferUsage;

namespace IMapper3ns = ::android::hardware::graphics::mapper::V3_0;
namespace IAllocator3ns = ::android::hardware::graphics::allocator::V3_0;

class CbManagerHidlV3Impl : public CbManager::CbManagerImpl {
public:
    CbManagerHidlV3Impl(::android::sp<IMapper3ns::IMapper> mapper,
                        ::android::sp<IAllocator3ns::IAllocator> allocator)
      : mMapper(mapper), mAllocator(allocator) {}

    const cb_handle_t* allocateBuffer(int width, int height, int format) {
        using IMapper3ns::Error;
        using IMapper3ns::BufferDescriptor;

        IMapper3ns::IMapper::BufferDescriptorInfo descriptor_info;
        descriptor_info.width = width;
        descriptor_info.height = height;
        descriptor_info.layerCount = 1;
        descriptor_info.format = static_cast<PixelFormat>(format);
        descriptor_info.usage =
            BufferUsage::COMPOSER_OVERLAY | BufferUsage::GPU_RENDER_TARGET;
        Error hidl_err = Error::NONE;

        BufferDescriptor descriptor;
        mMapper->createDescriptor(descriptor_info,
                                  [&](const Error &_error,
                                      const BufferDescriptor &_descriptor) {
            hidl_err = _error;
            descriptor = _descriptor;
        });
        if (hidl_err != Error::NONE) {
          return nullptr;
        }

        hidl_handle raw_handle = nullptr;
        mAllocator->allocate(descriptor, 1,
                             [&](const Error &_error,
                                 uint32_t /*_stride*/,
                                 const hidl_vec<hidl_handle> &_buffers) {
            hidl_err = _error;
            raw_handle = _buffers[0];
        });
        if (hidl_err != Error::NONE) {
            return nullptr;
        }

        const cb_handle_t *buf = nullptr;
        mMapper->importBuffer(raw_handle, [&](const Error &_error,
                                              void *_buf) {
            hidl_err = _error;
            buf = cb_handle_t::from(_buf);
        });
        if (hidl_err != Error::NONE) {
          return nullptr;
        }

        return buf;
    }

    void freeBuffer(const cb_handle_t* _h) {
        using IMapper3ns::Error;

        cb_handle_t* h = const_cast<cb_handle_t*>(_h);

        mMapper->freeBuffer(h);
        native_handle_close(h);
        native_handle_delete(h);
    }

private:
    const ::android::sp<IMapper3ns::IMapper> mMapper;
    const ::android::sp<IAllocator3ns::IAllocator> mAllocator;
};

std::unique_ptr<CbManager::CbManagerImpl> buildHidlImpl() {
    {
        ::android::sp<IMapper3ns::IMapper> mapper =
            IMapper3ns::IMapper::getService();
        ::android::sp<IAllocator3ns::IAllocator> allocator =
            IAllocator3ns::IAllocator::getService();
        if (mapper && allocator) {
            return std::make_unique<CbManagerHidlV3Impl>(mapper, allocator);
        }
    }

    ALOGE("%s:%d: no IMapper and IAllocator implementations found",
          __func__, __LINE__);
    return nullptr;
}

}  // namespace

CbManager::CbManager() : mImpl(buildHidlImpl()) {}

}  // namespace android
