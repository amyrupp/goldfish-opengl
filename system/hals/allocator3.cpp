#include <android/hardware/graphics/allocator/3.0/IAllocator.h>
#include <android/hardware/graphics/mapper/3.0/IMapper.h>

#include "glUtils.h"
#include "cb_handle_30.h"
#include "host_connection_session.h"
#include "types.h"
#include "debug.h"

using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_vec;
using ::android::hardware::hidl_bitfield;
using ::android::hardware::Return;
using ::android::hardware::Void;

using ::android::hardware::graphics::common::V1_2::PixelFormat;
using ::android::hardware::graphics::common::V1_0::BufferUsage;

namespace AllocatorV3 = ::android::hardware::graphics::allocator::V3_0;
namespace MapperV3 = ::android::hardware::graphics::mapper::V3_0;

using IAllocator3 = AllocatorV3::IAllocator;
using IMapper3 = MapperV3::IMapper;
using Error3 = MapperV3::Error;
using BufferDescriptorInfo = IMapper3::BufferDescriptorInfo;


class GoldfishAllocator : public IAllocator3 {
public:
    GoldfishAllocator() : m_hostConn(HostConnection::createUnique()) {}

    Return<void> dumpDebugInfo(dumpDebugInfo_cb /*_hidl_cb*/) {
        return {};
    }

    Return<void> allocate(const hidl_vec<uint32_t>& rawDescriptor,
                          uint32_t count,
                          allocate_cb hidl_cb) {
        BufferDescriptorInfo descriptor;

        if (decodeBufferDescriptorInfo(rawDescriptor, &descriptor)) {
            const uint32_t usage = descriptor.usage;

            const bool usageSwWrite = usage & BufferUsage::CPU_WRITE_MASK;
            const bool usageSwRead = usage & BufferUsage::CPU_READ_MASK;
            const bool usageHwTexture = usage & BufferUsage::GPU_TEXTURE;
            const bool usageHwRender = usage & BufferUsage::GPU_RENDER_TARGET;
            const bool usageHwComposer = usage & BufferUsage::COMPOSER_OVERLAY;
            const bool usageHwFb = usage & BufferUsage::COMPOSER_CLIENT_TARGET;
            const bool usageHwCamWrite = usage & BufferUsage::CAMERA_OUTPUT;
            const bool usageHwCamRead = usage & BufferUsage::CAMERA_INPUT;
            const bool usageRGB888Unsupported = usageHwTexture
                || usageHwRender || usageHwComposer || usageHwFb;

            int bpp = 1;
            int glFormat = 0;
            int glType = 0;
            int align = 1;
            bool yuv_format = false;
            EmulatorFrameworkFormat emulatorFrameworkFormat =
                EmulatorFrameworkFormat::GL_COMPATIBLE;

            PixelFormat format;
            int ret = getBufferFormat(descriptor.format, usage, &format);
            if (ret < 0) {
                ALOGE("%s:%d Unsupported format: frameworkFormat=%d, usage=%x",
                      __func__, __LINE__, descriptor.format, usage);
                hidl_cb(Error3::BAD_VALUE, 0, {});
                return {};
            }

            switch (format) {
            case PixelFormat::RGBA_8888:
            case PixelFormat::RGBX_8888:
            case PixelFormat::BGRA_8888:
                bpp = 4;
                glFormat = GL_RGBA;
                glType = GL_UNSIGNED_BYTE;
                break;

            case PixelFormat::RGB_888:
                if (usageRGB888Unsupported) {
                    hidl_cb(Error3::UNSUPPORTED, 0, {});  // we dont support RGB_888 for HW usage
                    return {};
                } else {
                    bpp = 3;
                    glFormat = GL_RGB;
                    glType = GL_UNSIGNED_BYTE;
                }
                break;

            case PixelFormat::RGB_565:
                bpp = 2;
                glFormat = GL_RGB565;
                glType = GL_UNSIGNED_SHORT_5_6_5;
                break;

            case PixelFormat::RGBA_FP16:
                bpp = 8;
                glFormat = GL_RGBA16F;
                glType = GL_HALF_FLOAT;
                break;

            case PixelFormat::RGBA_1010102:
                bpp = 4;
                glFormat = GL_RGB10_A2;
                glType = GL_UNSIGNED_INT_2_10_10_10_REV;
                break;

            case PixelFormat::RAW16:
            case PixelFormat::Y16:
                bpp = 2;
                align = 16 * bpp;
                if (!((usageSwRead || usageHwCamRead) && (usageSwWrite || usageHwCamWrite))) {
                    // Raw sensor data or Y16 only goes between camera and CPU
                    hidl_cb(Error3::UNSUPPORTED, 0, {});  // we dont support RGB_888 for HW usage
                    return {};
                }
                // Not expecting to actually create any GL surfaces for this
                glFormat = GL_LUMINANCE;
                glType = GL_UNSIGNED_SHORT;
                break;

            case PixelFormat::BLOB:
                if (!usageSwRead) {
                    // Blob data cannot be used by HW other than camera emulator
                    // But there is a CTS test trying to have access to it
                    // BUG: https://buganizer.corp.google.com/issues/37719518
                    hidl_cb(Error3::UNSUPPORTED, 0, {});  // we dont support RGB_888 for HW usage
                    return {};
                }
                // Not expecting to actually create any GL surfaces for this
                glFormat = GL_LUMINANCE;
                glType = GL_UNSIGNED_BYTE;
                break;

            case PixelFormat::YCRCB_420_SP:
                yuv_format = true;
                // Not expecting to actually create any GL surfaces for this
                break;

            case PixelFormat::YV12:
                align = 16;
                yuv_format = true;
                // We are going to use RGB8888 on the host for Vulkan
                glFormat = GL_RGBA;
                glType = GL_UNSIGNED_BYTE;
                emulatorFrameworkFormat = EmulatorFrameworkFormat::YV12;
                break;

            case PixelFormat::YCBCR_420_888:
                yuv_format = true;
                // We are going to use RGB888 on the host
                glFormat = GL_RGB;
                glType = GL_UNSIGNED_BYTE;
                emulatorFrameworkFormat = EmulatorFrameworkFormat::YUV_420_888;
                break;

            default:
                ALOGE("%s:%d Unsupported format: format=%d, frameworkFormat=%d, usage=%x",
                      __func__, __LINE__, format, descriptor.format, usage);
                hidl_cb(Error3::UNSUPPORTED, 0, {});
                return {};
            }

            const size_t align1 = align - 1;
            const uint32_t width = descriptor.width;
            const uint32_t height = descriptor.height;
            uint32_t stride;
            size_t bufferSize;

            if (yuv_format) {
                const size_t yStride = (width * bpp + align1) & ~align1;
                const size_t uvStride = (yStride / 2 + align1) & ~align1;
                const size_t uvHeight = height / 2;
                bufferSize = yStride * height + 2 * (uvHeight * uvStride);
                stride = yStride / bpp;
            } else {
                const size_t bpr = (width * bpp + align1) & ~align1;
                bufferSize = bpr * height;
                stride = bpr / bpp;
            }

            allocateImpl(usage,
                         width, height,
                         format, emulatorFrameworkFormat,
                         glFormat, glType,
                         bufferSize, stride,
                         count,
                         hidl_cb);
        } else {
            hidl_cb(Error3::BAD_DESCRIPTOR, 0, {});
        }

        return {};
    }

private:
    // see GoldfishMapper::encodeBufferDescriptorInfo
    static bool decodeBufferDescriptorInfo(const hidl_vec<uint32_t>& raw,
                                           BufferDescriptorInfo* d) {
        if (raw.size() == 5) {
            d->width = raw[0];
            d->height = raw[1];
            d->layerCount = raw[2];
            d->format = static_cast<PixelFormat>(raw[3]);
            d->usage = raw[4];

            return true;
        } else {
            return false;
        }
    }

    void allocateImpl(const uint32_t usage,
                      const uint32_t width, const uint32_t height,
                      const PixelFormat format,
                      const EmulatorFrameworkFormat emulatorFrameworkFormat,
                      const int glFormat, const int glType,
                      const size_t bufferSize, const uint32_t stride,
                      const uint32_t count,
                      const allocate_cb& hidl_cb) {
        std::vector<cb_handle_30_t*> cb_handles;

        for (uint32_t i = 0; i < count; ++i) {
            Error3 e = allocateOne(usage, width, height, format, emulatorFrameworkFormat, glFormat, glType, bufferSize, &cb_handles[i]);
            if (e != Error3::NONE) {
                for (uint32_t j = 0; j < i; ++j) {
                    freeOne(cb_handles[j]);
                }

                hidl_cb(e, 0, {});
                return;
            }
        }

        hidl_vec<hidl_handle> handles(cb_handles.cbegin(), cb_handles.cend());
        hidl_cb(Error3::NONE, stride, handles);
    }

    static int getBufferFormat(const PixelFormat frameworkFormat,
                               const uint32_t usage,
                               PixelFormat* format) {
        if (frameworkFormat == PixelFormat::IMPLEMENTATION_DEFINED) {
            if (usage & BufferUsage::CAMERA_OUTPUT) {
                if (usage & BufferUsage::GPU_TEXTURE) {
                    // Camera-to-display is RGBA
                    *format = PixelFormat::RGBA_8888;
                    return 0;
                } else if (usage & BufferUsage::VIDEO_ENCODER) {
                    // Camera-to-encoder is NV21
                    *format = PixelFormat::YCRCB_420_SP;
                    return 0;
                }
            }
            return -EINVAL;
        } else  {
            *format = frameworkFormat;
            return 0;
        }
    }

    static bool needHostCb(const uint32_t usage, const PixelFormat format) {
        return ((usage & GOLDFISH_GRALLOC_USAGE_GPU_DATA_BUFFER)
                   || (format != HAL_PIXEL_FORMAT_BLOB &&
                       format != HAL_PIXEL_FORMAT_RAW16 &&
                       format != HAL_PIXEL_FORMAT_Y16))
               && (usage & (GRALLOC_USAGE_HW_TEXTURE
                            | GRALLOC_USAGE_HW_RENDER
                            | GRALLOC_USAGE_HW_2D
                            | GRALLOC_USAGE_HW_COMPOSER
                            | GRALLOC_USAGE_HW_VIDEO_ENCODER
                            | GRALLOC_USAGE_HW_FB
                            | GRALLOC_USAGE_SW_READ_MASK));
    }

    Error3 allocateOne(const uint32_t usage,
                       const uint32_t width, const uint32_t height,
                       const PixelFormat format,
                       const EmulatorFrameworkFormat emulatorFrameworkFormat,
                       const int glFormat, const int glType,
                       const size_t bufferSize,
                       cb_handle_30_t** cb) {
        GoldfishAddressSpaceHostMemoryAllocator host_memory_allocator;
        if (!host_memory_allocator.is_opened()) { RETURN_ERROR(Error3::NO_RESOURCES); }

        GoldfishAddressSpaceBlock bufferBits;
        if (host_memory_allocator.hostMalloc(&bufferBits, bufferSize)) { RETURN_ERROR(Error3::NO_RESOURCES); }

        uint32_t hostHandle = 0;
        QEMU_PIPE_HANDLE hostHandleRefCountFd = QEMU_PIPE_INVALID_HANDLE;
        if (need_host_cb(usage, format)) {
            hostHandleRefCountFd = qemu_pipe_open("refcount");
            if (!qemu_pipe_valid(hostHandleRefCountFd)) { RETURN_ERROR(Error3::NO_RESOURCES); }

            const GLenum allocFormat =
                (PixelFormat::RGBX_8888 == format) ? GL_RGB : glFormat;

            const HostConnectionSession conn = m_gr->getHostConnectionSession();
            ExtendedRCEncoderContext *const rcEnc = conn.getRcEncoder();

            hostHandle = rcEnc->rcCreateColorBufferDMA(
                rcEnc,
                width, height,
                allocFormat, emulatorFrameworkFormat);
            if (!hostHandle) {
                qemu_pipe_close(hostHandleRefCountFd);
                RETURN_ERROR(Error3::NO_RESOURCES);
            }
            if (qemu_pipe_write(hostHandleRefCountFd, &hostHandle, sizeof(hostHandle)) != sizeof(hostHandle)) {
                rcEnc->rcCloseColorBuffer(rcEnc, hostHandle);
                qemu_pipe_close(hostHandleRefCountFd);
                RETURN_ERROR(Error3::NO_RESOURCES);
            }
        }

        std::unique_ptr<cb_handle_30_t> handle =
            std::make_unique<cb_handle_30_t>(
                host_memory_allocator.release(), hostHandleRefCountFd,
                hostHandle,
                usage, width, height,
                static_cast<int>(format), glFormat, glType,
                bufferSize, bufferBits.guestPtr(), getpid(),
                bufferBits.size(), bufferBits.offset());
        bufferBits.release();

        *cb = handle.release();

        return Error3::NONE;
    }

    void freeOne(hidl_handle /*h*/) {}

    HostConnectionSession getHostConnectionSession() const {
        return HostConnectionSession(m_hostConn);
    }

    //std::unique_ptr<HostConnection> m_hostConn;  // b/142677230
    HostConnection* m_hostConn;
};

extern "C" IAllocator3* HIDL_FETCH_IAllocator(const char* /*name*/) {
    return new GoldfishAllocator;
}
