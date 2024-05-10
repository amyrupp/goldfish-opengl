/*
 * Copyright 2022 The Android Open Source Project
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

#include "GuestFrameComposer.h"

#include <utility>

#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android/hardware/graphics/common/1.0/types.h>
#include <drm_fourcc.h>
#include <libyuv.h>
#include <sync/sync.h>
#include <ui/GraphicBuffer.h>
#include <ui/GraphicBufferAllocator.h>
#include <ui/GraphicBufferMapper.h>

#include "Display.h"
#include "DisplayFinder.h"
#include "Drm.h"
#include "Layer.h"

namespace aidl::android::hardware::graphics::composer3::impl {
namespace {

using ::android::hardware::graphics::common::V1_0::ColorTransform;

uint32_t AlignToPower2(uint32_t val, uint8_t align_log) {
    uint32_t align = 1 << align_log;
    return ((val + (align - 1)) / align) * align;
}

bool LayerNeedsScaling(const Layer& layer) {
    common::Rect crop = layer.getSourceCropInt();
    common::Rect frame = layer.getDisplayFrame();

    int fromW = crop.right - crop.left;
    int fromH = crop.bottom - crop.top;
    int toW = frame.right - frame.left;
    int toH = frame.bottom - frame.top;

    bool not_rot_scale = fromW != toW || fromH != toH;
    bool rot_scale = fromW != toH || fromH != toW;

    bool needs_rot = static_cast<int32_t>(layer.getTransform()) &
                     static_cast<int32_t>(common::Transform::ROT_90);

    return needs_rot ? rot_scale : not_rot_scale;
}

bool LayerNeedsBlending(const Layer& layer) {
    return layer.getBlendMode() != common::BlendMode::NONE;
}

bool LayerNeedsAttenuation(const Layer& layer) {
    return layer.getBlendMode() == common::BlendMode::COVERAGE;
}

struct BufferSpec;

using ConverterFunction = int(*)(const BufferSpec& src, const BufferSpec& dst, bool v_flip);

int CopyDrm8888Format(const BufferSpec& src, const BufferSpec& dst, bool vFlip);
int FlipDrm8888FormatRAndBChannels(const BufferSpec& src, const BufferSpec& dst, bool vFlip);

int ConvertDrmRGB565ToDrmABGR8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip);
int ConvertDrmRGB565ToDrmARGB8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip);

int ConvertDrmYVU420ToDrmABGR8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip);
int ConvertDrmYVU420ToDrmARGB8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip);

ConverterFunction GetConverterForDrmFormat(uint32_t srcDrmFormat, uint32_t dstDrmFormat) {
    switch (dstDrmFormat) {
        case DRM_FORMAT_ARGB8888: {
            switch (srcDrmFormat) {
                case DRM_FORMAT_ARGB8888:
                case DRM_FORMAT_XRGB8888:
                    return &CopyDrm8888Format;
                case DRM_FORMAT_ABGR8888:
                case DRM_FORMAT_XBGR8888:
                    return &FlipDrm8888FormatRAndBChannels;
                case DRM_FORMAT_RGB565:
                    return &ConvertDrmRGB565ToDrmARGB8888;
                case DRM_FORMAT_YVU420:
                    return &ConvertDrmYVU420ToDrmARGB8888;
                default:
                    DEBUG_LOG("Unsupported source drm format: %d(%s) for destination drm format: %d(%s), returning null converter",
                              srcDrmFormat, GetDrmFormatString(srcDrmFormat), dstDrmFormat, GetDrmFormatString(dstDrmFormat));
                    return nullptr;
            }
            break;
        }
        case DRM_FORMAT_ABGR8888: {
            switch (srcDrmFormat) {
                case DRM_FORMAT_ARGB8888:
                case DRM_FORMAT_XRGB8888:
                    return &FlipDrm8888FormatRAndBChannels;
                case DRM_FORMAT_ABGR8888:
                case DRM_FORMAT_XBGR8888:
                    return &CopyDrm8888Format;
                case DRM_FORMAT_RGB565:
                    return &ConvertDrmRGB565ToDrmABGR8888;
                case DRM_FORMAT_YVU420:
                    return &ConvertDrmYVU420ToDrmABGR8888;
                default:
                    DEBUG_LOG("Unsupported source drm format: %d(%s) for destination drm format: %d(%s), returning null converter",
                              srcDrmFormat, GetDrmFormatString(srcDrmFormat), dstDrmFormat, GetDrmFormatString(dstDrmFormat));
                    return nullptr;
            }
            break;
        }
        default: {
            DEBUG_LOG("Unsupported destination drm format: %d(%s), returning null converter", dstDrmFormat, GetDrmFormatString(dstDrmFormat));
            return nullptr;
        }
    }
}

bool IsSupportedSourceDrmFormat(uint32_t drmFormat) {
    switch (drmFormat) {
        case DRM_FORMAT_ARGB8888:
        case DRM_FORMAT_XRGB8888:
        case DRM_FORMAT_ABGR8888:
        case DRM_FORMAT_XBGR8888:
        case DRM_FORMAT_RGB565:
        case DRM_FORMAT_YVU420:
            return true;
        default:
            return false;
    }
}

// Libyuv's convert functions only allow the combination of any rotation
// (multiple of 90 degrees) and a vertical flip, but not horizontal flips.
// Surfaceflinger's transformations are expressed in terms of a vertical flip,
// a horizontal flip and/or a single 90 degrees clockwise rotation (see
// NATIVE_WINDOW_TRANSFORM_HINT documentation on system/window.h for more
// insight). The following code allows to turn a horizontal flip into a 180
// degrees rotation and a vertical flip.
libyuv::RotationMode GetRotationFromTransform(common::Transform transform) {
    uint32_t rotation = 0;
    rotation += (static_cast<int32_t>(transform) & static_cast<int32_t>(common::Transform::ROT_90))
                    ? 1
                    : 0;  // 1 * ROT90 bit
    rotation += (static_cast<int32_t>(transform) & static_cast<int32_t>(common::Transform::FLIP_H))
                    ? 2
                    : 0;  // 2 * VFLIP bit
    return static_cast<libyuv::RotationMode>(90 * rotation);
}

bool GetVFlipFromTransform(common::Transform transform) {
    // vertical flip xor horizontal flip
    bool hasVFlip =
        static_cast<int32_t>(transform) & static_cast<int32_t>(common::Transform::FLIP_V);
    bool hasHFlip =
        static_cast<int32_t>(transform) & static_cast<int32_t>(common::Transform::FLIP_H);
    return hasVFlip ^ hasHFlip;
}

struct BufferSpec {
    uint8_t* buffer;
    std::optional<android_ycbcr> buffer_ycbcr;
    uint32_t width;
    uint32_t height;
    uint32_t cropX;
    uint32_t cropY;
    uint32_t cropWidth;
    uint32_t cropHeight;
    uint32_t drmFormat;
    uint32_t strideBytes;
    uint32_t sampleBytes;

    BufferSpec() = default;

    BufferSpec(uint8_t* buffer, std::optional<android_ycbcr> buffer_ycbcr, uint32_t width,
               uint32_t height, uint32_t cropX, uint32_t cropY, uint32_t cropWidth,
               uint32_t cropHeight, uint32_t drmFormat, uint32_t strideBytes, uint32_t sampleBytes)
        : buffer(buffer),
          buffer_ycbcr(buffer_ycbcr),
          width(width),
          height(height),
          cropX(cropX),
          cropY(cropY),
          cropWidth(cropWidth),
          cropHeight(cropHeight),
          drmFormat(drmFormat),
          strideBytes(strideBytes),
          sampleBytes(sampleBytes) {}

    BufferSpec(uint8_t* buffer, uint32_t width, uint32_t height, uint32_t drmFormat, uint32_t strideBytes)
        : BufferSpec(buffer,
                     /*buffer_ycbcr=*/std::nullopt, width, height,
                     /*cropX=*/0,
                     /*cropY=*/0,
                     /*cropWidth=*/width,
                     /*cropHeight=*/height,
                     /*drmFormat=*/drmFormat,
                     strideBytes,
                     /*sampleBytes=*/4) {}
};

int DoFill(const BufferSpec& dst, const Color& color) {
    ATRACE_CALL();

    const uint8_t r = static_cast<uint8_t>(color.r * 255.0f);
    const uint8_t g = static_cast<uint8_t>(color.g * 255.0f);
    const uint8_t b = static_cast<uint8_t>(color.b * 255.0f);
    const uint8_t a = static_cast<uint8_t>(color.a * 255.0f);

    uint32_t pixel = 0xFF000000;
    if (dst.drmFormat == DRM_FORMAT_ABGR8888) {
        pixel = static_cast<uint32_t>(r) |       //
                static_cast<uint32_t>(g) << 8 |  //
                static_cast<uint32_t>(b) << 16 | //
                static_cast<uint32_t>(a) << 24;
    } else if (dst.drmFormat == DRM_FORMAT_ARGB8888) {
        pixel = static_cast<uint32_t>(b) |       //
                static_cast<uint32_t>(g) << 8 |  //
                static_cast<uint32_t>(r) << 16 | //
                static_cast<uint32_t>(a) << 24;
    } else {
        ALOGE("Unhandled format %s in DoFill", GetDrmFormatString(dst.drmFormat));
        return -1;
    }

    // Point to the upper left corner of the crop rectangle.
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;

    libyuv::SetPlane(dstBuffer,
                     static_cast<int>(dst.strideBytes),
                     static_cast<int>(dst.cropWidth),
                     static_cast<int>(dst.cropHeight),
                     pixel);
    return 0;
}

int FlipDrm8888FormatRAndBChannels(const BufferSpec& src, const BufferSpec& dst, bool vFlip) {
    ATRACE_CALL();

    ALOGE("jasonjason doing flip vflip:%d "
      " src.buffer:%p src.w:%d src.h:%d src.cropX:%d src.cropY:%d src.crop_w:%d src.cropHeight:%d src.strideBytes:%d src.sampleBytes:%d"
      " dst.buffer:%p dst.w:%d dst.h:%d dst.cropX:%d dst.cropY:%d dst.crop_w:%d dst.cropHeight:%d dst.strideBytes:%d dst.sampleBytes:%d",
      vFlip,
      src.buffer, src.width, src.height, src.cropX, src.cropY, src.cropWidth, src.cropHeight, src.strideBytes, src.sampleBytes,
      dst.buffer, dst.width, dst.height, dst.cropX, dst.cropY, dst.cropWidth, dst.cropHeight, dst.strideBytes, dst.sampleBytes);

    // Point to the upper left corner of the crop rectangle
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);

    int width = static_cast<int>(src.cropWidth);
    int height = static_cast<int>(src.cropHeight);
    if (vFlip) {
        height = -height;
    }

    return libyuv::ABGRToARGB(srcBuffer, srcStrideBytes,  //
                              dstBuffer, dstStrideBytes,  //
                              width, height);
}

int ConvertDrmRGB565ToDrmABGR8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip) {
    ATRACE_CALL();

    // Point to the upper left corner of the crop rectangle
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);

    int width = static_cast<int>(src.cropWidth);
    int height = static_cast<int>(src.cropHeight);
    if (vFlip) {
        height = -height;
    }

    return libyuv::RGB565ToARGB(srcBuffer, srcStrideBytes,  //
                                dstBuffer, dstStrideBytes,  //
                                width, height);
}

int ConvertDrmRGB565ToDrmARGB8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip) {
    ATRACE_CALL();

    int ret = ConvertDrmRGB565ToDrmABGR8888(src, dst, vFlip);
    if (ret != 0) {
        return ret;
    }

    const int width = static_cast<int>(dst.cropWidth);
    const int height = static_cast<int>(dst.cropHeight);
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);

    return libyuv::ABGRToARGB(dstBuffer, dstStrideBytes,  //
                              dstBuffer, dstStrideBytes,  //
                              width, height);
}

int ConvertDrmYVU420ToDrm8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip, bool rgba) {
    ATRACE_CALL();

    // The following calculation of plane offsets and alignments are based on
    // swiftshader's Sampler::setTextureLevel() implementation
    // (Renderer/Sampler.cpp:225)

    auto& srcBufferYCbCrOpt = src.buffer_ycbcr;
    if (!srcBufferYCbCrOpt) {
        ALOGE("%s called on non ycbcr buffer", __FUNCTION__);
        return -1;
    }
    auto& srcBufferYCbCr = *srcBufferYCbCrOpt;

    // The libyuv::I420ToARGB() function is for tri-planar.
    if (srcBufferYCbCr.chroma_step != 1) {
        ALOGE("%s called with bad chroma step", __FUNCTION__);
        return -1;
    }

    uint8_t* srcY = reinterpret_cast<uint8_t*>(srcBufferYCbCr.y);
    const int strideYBytes = static_cast<int>(srcBufferYCbCr.ystride);
    uint8_t* srcU = reinterpret_cast<uint8_t*>(srcBufferYCbCr.cb);
    const int strideUBytes = static_cast<int>(srcBufferYCbCr.cstride);
    uint8_t* srcV = reinterpret_cast<uint8_t*>(srcBufferYCbCr.cr);
    const int strideVBytes = static_cast<int>(srcBufferYCbCr.cstride);

    // Adjust for crop
    srcY += src.cropY * srcBufferYCbCr.ystride + src.cropX;
    srcV += (src.cropY / 2) * srcBufferYCbCr.cstride + (src.cropX / 2);
    srcU += (src.cropY / 2) * srcBufferYCbCr.cstride + (src.cropX / 2);
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);

    int width = static_cast<int>(dst.cropWidth);
    int height = static_cast<int>(dst.cropHeight);

    if (vFlip) {
        height = -height;
    }

    // YV12 is the same as I420, with the U and V planes swapped
    if (rgba) {
        return libyuv::I420ToARGB(srcY, strideYBytes,  //
                                  srcV, strideVBytes,  //
                                  srcU, strideUBytes,  //
                                  dstBuffer, dstStrideBytes, width, height);
    } else {
        return libyuv::I420ToABGR(srcY, strideYBytes,  //
                                  srcV, strideVBytes,  //
                                  srcU, strideUBytes,  //
                                  dstBuffer, dstStrideBytes, width, height);
    }
}

int ConvertDrmYVU420ToDrmABGR8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip) {
    return ConvertDrmYVU420ToDrm8888(src, dst, vFlip, /*rgba*/true);
}

int ConvertDrmYVU420ToDrmARGB8888(const BufferSpec& src, const BufferSpec& dst, bool vFlip) {
    return ConvertDrmYVU420ToDrm8888(src, dst, vFlip, /*rgba*/false);
}

int DoConversion(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
    ALOGE("jasonjason doing conversion "
        " src.buffer:%p src.w:%d src.h:%d src.cropX:%d src.cropY:%d src.crop_w:%d src.cropHeight:%d src.strideBytes:%d src.sampleBytes:%d"
        " dst.buffer:%p dst.w:%d dst.h:%d dst.cropX:%d dst.cropY:%d dst.crop_w:%d dst.cropHeight:%d dst.strideBytes:%d dst.sampleBytes:%d",
        src.buffer, src.width, src.height, src.cropX, src.cropY, src.cropWidth, src.cropHeight, src.strideBytes, src.sampleBytes,
        dst.buffer, dst.width, dst.height, dst.cropX, dst.cropY, dst.cropWidth, dst.cropHeight, dst.strideBytes, dst.sampleBytes);

    ConverterFunction func = GetConverterForDrmFormat(src.drmFormat, dst.drmFormat);
    if (!func) {
        // GetConverterForDrmFormat should've logged the issue for us.
        return -1;
    }
    return func(src, dst, v_flip);
}

int CopyDrm8888Format(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
    ATRACE_CALL();

    // Point to the upper left corner of the crop rectangle
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);
    int width = static_cast<int>(src.cropWidth);
    int height = static_cast<int>(src.cropHeight);

    if (v_flip) {
        height = -height;
    }

    // HAL formats are named based on the order of the pixel components on the
    // byte stream, while libyuv formats are named based on the order of those
    // pixel components in an integer written from left to right. So
    // libyuv::FOURCC_ARGB is equivalent to HAL_PIXEL_FORMAT_BGRA_8888.
    auto ret = libyuv::ARGBCopy(srcBuffer, srcStrideBytes,  //
                                dstBuffer, dstStrideBytes,  //
                                width, height);
    return ret;
}

int DoRotation(const BufferSpec& src, const BufferSpec& dst, libyuv::RotationMode rotation,
               bool v_flip) {
    ATRACE_CALL();

    // Point to the upper left corner of the crop rectangles
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);
    int width = static_cast<int>(src.cropWidth);
    int height = static_cast<int>(src.cropHeight);

    if (v_flip) {
        height = -height;
    }

    return libyuv::ARGBRotate(srcBuffer, srcStrideBytes,  //
                              dstBuffer, dstStrideBytes,  //
                              width, height, rotation);
}

int DoScaling(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
    ATRACE_CALL();

    // Point to the upper left corner of the crop rectangles
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);
    const int srcWidth = static_cast<int>(src.cropWidth);
    int srcHeight = static_cast<int>(src.cropHeight);
    const int dstWidth = static_cast<int>(dst.cropWidth);
    const int dstHeight = static_cast<int>(dst.cropHeight);

    if (v_flip) {
        srcHeight = -srcHeight;
    }

    return libyuv::ARGBScale(srcBuffer, srcStrideBytes, srcWidth, srcHeight, dstBuffer,
                             dstStrideBytes, dstWidth, dstHeight, libyuv::kFilterBilinear);
}

int DoAttenuation(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
    ATRACE_CALL();

    // Point to the upper left corner of the crop rectangles
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);
    const int width = static_cast<int>(dst.cropWidth);
    int height = static_cast<int>(dst.cropHeight);
    if (v_flip) {
        height = -height;
    }

    return libyuv::ARGBAttenuate(srcBuffer, srcStrideBytes,  //
                                 dstBuffer, dstStrideBytes,  //
                                 width, height);
}

int DoBlending(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
    ATRACE_CALL();

    // Point to the upper left corner of the crop rectangles
    uint8_t* srcBuffer = src.buffer + src.cropY * src.strideBytes + src.cropX * src.sampleBytes;
    uint8_t* dstBuffer = dst.buffer + dst.cropY * dst.strideBytes + dst.cropX * dst.sampleBytes;
    const int srcStrideBytes = static_cast<int>(src.strideBytes);
    const int dstStrideBytes = static_cast<int>(dst.strideBytes);
    const int width = static_cast<int>(dst.cropWidth);
    int height = static_cast<int>(dst.cropHeight);
    if (v_flip) {
        height = -height;
    }

    // libyuv's ARGB format is hwcomposer's BGRA format, since blending only cares
    // for the position of alpha in the pixel and not the position of the colors
    // this function is perfectly usable.
    return libyuv::ARGBBlend(srcBuffer, srcStrideBytes,  //
                             dstBuffer, dstStrideBytes,  //
                             dstBuffer, dstStrideBytes,  //
                             width, height);
}

std::optional<BufferSpec> GetBufferSpec(GrallocBuffer& buffer,
                                        GrallocBufferView& bufferView,
                                        common::Rect bufferCrop = {}) {
    auto bufferFormatOpt = buffer.GetDrmFormat();
    if (!bufferFormatOpt) {
        ALOGE("Failed to get gralloc buffer format.");
        return std::nullopt;
    }
    uint32_t bufferFormat = *bufferFormatOpt;

    auto bufferWidthOpt = buffer.GetWidth();
    if (!bufferWidthOpt) {
        ALOGE("Failed to get gralloc buffer width.");
        return std::nullopt;
    }
    uint32_t bufferWidth = *bufferWidthOpt;

    auto bufferHeightOpt = buffer.GetHeight();
    if (!bufferHeightOpt) {
        ALOGE("Failed to get gralloc buffer height.");
        return std::nullopt;
    }
    uint32_t bufferHeight = *bufferHeightOpt;

    uint8_t* bufferData = nullptr;
    uint32_t bufferStrideBytes = 0;
    std::optional<android_ycbcr> bufferYCbCrData;

    if (bufferFormat == DRM_FORMAT_NV12 || bufferFormat == DRM_FORMAT_NV21 ||
        bufferFormat == DRM_FORMAT_YVU420) {
        bufferYCbCrData = bufferView.GetYCbCr();
        if (!bufferYCbCrData) {
            ALOGE("%s failed to get raw ycbcr from view.", __FUNCTION__);
            return std::nullopt;
        }
    } else {
        auto bufferDataOpt = bufferView.Get();
        if (!bufferDataOpt) {
            ALOGE("%s failed to lock gralloc buffer.", __FUNCTION__);
            return std::nullopt;
        }
        bufferData = reinterpret_cast<uint8_t*>(*bufferDataOpt);

        auto bufferStrideBytesOpt = buffer.GetMonoPlanarStrideBytes();
        if (!bufferStrideBytesOpt) {
            ALOGE("%s failed to get plane stride.", __FUNCTION__);
            return std::nullopt;
        }
        bufferStrideBytes = *bufferStrideBytesOpt;
    }

    if (bufferCrop.left == 0 && bufferCrop.right == 0 && bufferCrop.top == 0 && bufferCrop.bottom == 0) {
        bufferCrop.right = static_cast<int32_t>(bufferWidth);
        bufferCrop.bottom = static_cast<int32_t>(bufferHeight);
    }

    uint32_t bufferCropX = static_cast<uint32_t>(bufferCrop.left);
    uint32_t bufferCropY = static_cast<uint32_t>(bufferCrop.top);
    uint32_t bufferCropWidth = static_cast<uint32_t>(bufferCrop.right - bufferCrop.left);
    uint32_t bufferCropHeight = static_cast<uint32_t>(bufferCrop.bottom - bufferCrop.top);

    return BufferSpec(bufferData, bufferYCbCrData, bufferWidth, bufferHeight, bufferCropX,
                      bufferCropY, bufferCropWidth, bufferCropHeight, bufferFormat,
                      bufferStrideBytes, GetDrmFormatBytesPerPixel(bufferFormat));
}

}  // namespace

HWC3::Error GuestFrameComposer::init() {
    DEBUG_LOG("%s", __FUNCTION__);

    HWC3::Error error = mDrmClient.init();
    if (error != HWC3::Error::None) {
        ALOGE("%s: failed to initialize DrmClient", __FUNCTION__);
        return error;
    }

    return HWC3::Error::None;
}

HWC3::Error GuestFrameComposer::registerOnHotplugCallback(const HotplugCallback& cb) {
    return mDrmClient.registerOnHotplugCallback(cb);
    return HWC3::Error::None;
}

HWC3::Error GuestFrameComposer::unregisterOnHotplugCallback() {
    return mDrmClient.unregisterOnHotplugCallback();
}

HWC3::Error GuestFrameComposer::onDisplayCreate(Display* display) {
    const uint32_t displayId = static_cast<uint32_t>(display->getId());
    int32_t displayConfigId;
    int32_t displayWidth;
    int32_t displayHeight;

    HWC3::Error error = display->getActiveConfig(&displayConfigId);
    if (error != HWC3::Error::None) {
        ALOGE("%s: display:%" PRIu32 " has no active config", __FUNCTION__, displayId);
        return error;
    }

    error = display->getDisplayAttribute(displayConfigId, DisplayAttribute::WIDTH, &displayWidth);
    if (error != HWC3::Error::None) {
        ALOGE("%s: display:%" PRIu32 " failed to get width", __FUNCTION__, displayId);
        return error;
    }

    error = display->getDisplayAttribute(displayConfigId, DisplayAttribute::HEIGHT, &displayHeight);
    if (error != HWC3::Error::None) {
        ALOGE("%s: display:%" PRIu32 " failed to get height", __FUNCTION__, displayId);
        return error;
    }

    auto it = mDisplayInfos.find(displayId);
    if (it != mDisplayInfos.end()) {
        ALOGE("%s: display:%" PRIu32 " already created?", __FUNCTION__, displayId);
    }

    DisplayInfo& displayInfo = mDisplayInfos[displayId];

    uint32_t bufferStride;
    buffer_handle_t bufferHandle;

    auto status = ::android::GraphicBufferAllocator::get().allocate(
        static_cast<uint32_t>(displayWidth),   //
        static_cast<uint32_t>(displayHeight),  //
        ::android::PIXEL_FORMAT_BGRA_8888,     //
        /*layerCount=*/1,                      //
        ::android::GraphicBuffer::USAGE_HW_COMPOSER |
            ::android::GraphicBuffer::USAGE_SW_READ_OFTEN |
            ::android::GraphicBuffer::USAGE_SW_WRITE_OFTEN,  //
        &bufferHandle,                                       //
        &bufferStride,                                       //
        "RanchuHwc");
    if (status != ::android::OK) {
        ALOGE("%s: failed to allocate composition buffer for display:%" PRIu32, __FUNCTION__,
              displayId);
        return HWC3::Error::NoResources;
    }

    displayInfo.compositionResultBuffer = bufferHandle;

    auto [drmBufferCreateError, drmBuffer] = mDrmClient.create(bufferHandle);
    if (drmBufferCreateError != HWC3::Error::None) {
        ALOGE("%s: failed to create drm buffer for display:%" PRIu32, __FUNCTION__, displayId);
        return drmBufferCreateError;
    }
    displayInfo.compositionResultDrmBuffer = std::move(drmBuffer);

    if (displayId == 0) {
        auto [flushError, flushSyncFd] =
            mDrmClient.flushToDisplay(displayId, displayInfo.compositionResultDrmBuffer, -1);
        if (flushError != HWC3::Error::None) {
            ALOGW(
                "%s: Initial display flush failed. HWComposer assuming that we are "
                "running in QEMU without a display and disabling presenting.",
                __FUNCTION__);
            mPresentDisabled = true;
        }
    }

    std::optional<std::vector<uint8_t>> edid = mDrmClient.getEdid(displayId);
    if (edid) {
        display->setEdid(*edid);
    }

    return HWC3::Error::None;
}

HWC3::Error GuestFrameComposer::onDisplayDestroy(Display* display) {
    auto displayId = display->getId();

    auto it = mDisplayInfos.find(displayId);
    if (it == mDisplayInfos.end()) {
        ALOGE("%s: display:%" PRIu64 " missing display buffers?", __FUNCTION__, displayId);
        return HWC3::Error::BadDisplay;
    }

    DisplayInfo& displayInfo = mDisplayInfos[displayId];

    ::android::GraphicBufferAllocator::get().free(displayInfo.compositionResultBuffer);

    mDisplayInfos.erase(it);

    return HWC3::Error::None;
}

HWC3::Error GuestFrameComposer::onDisplayClientTargetSet(Display*) { return HWC3::Error::None; }

HWC3::Error GuestFrameComposer::onActiveConfigChange(Display* /*display*/) {
    return HWC3::Error::None;
};

HWC3::Error GuestFrameComposer::getDisplayConfigsFromSystemProp(
    std::vector<GuestFrameComposer::DisplayConfig>* configs) {
    DEBUG_LOG("%s", __FUNCTION__);

    std::vector<int> propIntParts;
    parseExternalDisplaysFromProperties(propIntParts);

    while (!propIntParts.empty()) {
        DisplayConfig display_config = {
            .width = propIntParts[1],
            .height = propIntParts[2],
            .dpiX = propIntParts[3],
            .dpiY = propIntParts[3],
            .refreshRateHz = 160,
        };

        configs->push_back(display_config);

        propIntParts.erase(propIntParts.begin(), propIntParts.begin() + 5);
    }

    return HWC3::Error::None;
}

HWC3::Error GuestFrameComposer::validateDisplay(Display* display, DisplayChanges* outChanges) {
    const auto displayId = display->getId();
    DEBUG_LOG("%s display:%" PRIu64, __FUNCTION__, displayId);

    const std::vector<Layer*>& layers = display->getOrderedLayers();

    bool fallbackToClientComposition = false;
    for (Layer* layer : layers) {
        const auto layerId = layer->getId();
        const auto layerCompositionType = layer->getCompositionType();
        const auto layerCompositionTypeString = toString(layerCompositionType);

        if (layerCompositionType == Composition::INVALID) {
            ALOGE("%s display:%" PRIu64 " layer:%" PRIu64 " has Invalid composition", __FUNCTION__,
                  displayId, layerId);
            continue;
        }

        if (layerCompositionType == Composition::CLIENT ||
            layerCompositionType == Composition::CURSOR ||
            layerCompositionType == Composition::SIDEBAND) {
            DEBUG_LOG("%s: display:%" PRIu64 " layer:%" PRIu64
                      " has composition type %s, falling back to client composition",
                      __FUNCTION__, displayId, layerId, layerCompositionTypeString.c_str());
            fallbackToClientComposition = true;
            break;
        }

        if (layerCompositionType == Composition::DISPLAY_DECORATION) {
            return HWC3::Error::Unsupported;
        }

        if (!canComposeLayer(layer)) {
            DEBUG_LOG("%s: display:%" PRIu64 " layer:%" PRIu64
                      " composition not supported, falling back to client composition",
                      __FUNCTION__, displayId, layerId);
            fallbackToClientComposition = true;
            break;
        }
    }

    if (fallbackToClientComposition) {
        for (Layer* layer : layers) {
            const auto layerId = layer->getId();
            const auto layerCompositionType = layer->getCompositionType();

            if (layerCompositionType == Composition::INVALID) {
                continue;
            }

            if (layerCompositionType != Composition::CLIENT) {
                DEBUG_LOG("%s display:%" PRIu64 " layer:%" PRIu64 "composition updated to Client",
                          __FUNCTION__, displayId, layerId);

                outChanges->addLayerCompositionChange(displayId, layerId, Composition::CLIENT);
            }
        }
    }

    // We can not draw below a Client (SurfaceFlinger) composed layer. Change all
    // layers below a Client composed layer to also be Client composed.
    if (layers.size() > 1) {
        for (std::size_t layerIndex = layers.size() - 1; layerIndex > 0; layerIndex--) {
            auto layer = layers[layerIndex];
            auto layerCompositionType = layer->getCompositionType();

            if (layerCompositionType == Composition::CLIENT) {
                for (std::size_t lowerLayerIndex = 0; lowerLayerIndex < layerIndex;
                     lowerLayerIndex++) {
                    auto lowerLayer = layers[lowerLayerIndex];
                    auto lowerLayerId = lowerLayer->getId();
                    auto lowerLayerCompositionType = lowerLayer->getCompositionType();

                    if (lowerLayerCompositionType != Composition::CLIENT) {
                        DEBUG_LOG("%s: display:%" PRIu64 " changing layer:%" PRIu64
                                  " to Client because"
                                  "hwcomposer can not draw below the Client composed "
                                  "layer:%" PRIu64,
                                  __FUNCTION__, displayId, lowerLayerId, layer->getId());

                        outChanges->addLayerCompositionChange(displayId, lowerLayerId,
                                                              Composition::CLIENT);
                    }
                }
            }
        }
    }

    return HWC3::Error::None;
}

HWC3::Error GuestFrameComposer::presentDisplay(
    Display* display, ::android::base::unique_fd* outDisplayFence,
    std::unordered_map<int64_t, ::android::base::unique_fd>* /*outLayerFences*/) {
    const uint32_t displayId = static_cast<uint32_t>(display->getId());
    DEBUG_LOG("%s display:%" PRIu32, __FUNCTION__, displayId);

    if (mPresentDisabled) {
        return HWC3::Error::None;
    }

    auto it = mDisplayInfos.find(displayId);
    if (it == mDisplayInfos.end()) {
        ALOGE("%s: display:%" PRIu32 " not found", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    DisplayInfo& displayInfo = it->second;

    if (displayInfo.compositionResultBuffer == nullptr) {
        ALOGE("%s: display:%" PRIu32 " missing composition result buffer", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    if (displayInfo.compositionResultDrmBuffer == nullptr) {
        ALOGE("%s: display:%" PRIu32 " missing composition result drm buffer", __FUNCTION__,
              displayId);
        return HWC3::Error::NoResources;
    }

    std::optional<GrallocBuffer> compositionResultBufferOpt =
        mGralloc.Import(displayInfo.compositionResultBuffer);
    if (!compositionResultBufferOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to import buffer", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    std::optional<uint32_t> compositionResultBufferDrmFormatOpt =
        compositionResultBufferOpt->GetDrmFormat();
    if (!compositionResultBufferDrmFormatOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to query buffer format", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    std::optional<uint32_t> compositionResultBufferWidthOpt =
        compositionResultBufferOpt->GetWidth();
    if (!compositionResultBufferWidthOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to query buffer width", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    std::optional<uint32_t> compositionResultBufferHeightOpt =
        compositionResultBufferOpt->GetHeight();
    if (!compositionResultBufferHeightOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to query buffer height", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    std::optional<uint32_t> compositionResultBufferStrideOpt =
        compositionResultBufferOpt->GetMonoPlanarStrideBytes();
    if (!compositionResultBufferStrideOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to query buffer stride", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    std::optional<GrallocBufferView> compositionResultBufferViewOpt =
        compositionResultBufferOpt->Lock();
    if (!compositionResultBufferViewOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to get buffer view", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    const std::optional<void*> compositionResultBufferDataOpt =
        compositionResultBufferViewOpt->Get();
    if (!compositionResultBufferDataOpt) {
        ALOGE("%s: display:%" PRIu32 " failed to get buffer data", __FUNCTION__, displayId);
        return HWC3::Error::NoResources;
    }

    uint32_t compositionResultBufferDrmFormat = *compositionResultBufferDrmFormatOpt;
    uint32_t compositionResultBufferWidth = *compositionResultBufferWidthOpt;
    uint32_t compositionResultBufferHeight = *compositionResultBufferHeightOpt;
    uint32_t compositionResultBufferStride = *compositionResultBufferStrideOpt;
    uint8_t* compositionResultBufferData =
        reinterpret_cast<uint8_t*>(*compositionResultBufferDataOpt);

    const std::vector<Layer*>& layers = display->getOrderedLayers();

    const bool noOpComposition = layers.empty();
    const bool allLayersClientComposed = std::all_of(
        layers.begin(),  //
        layers.end(),    //
        [](const Layer* layer) { return layer->getCompositionType() == Composition::CLIENT; });

    if (noOpComposition) {
        ALOGW("%s: display:%" PRIu32 " empty composition", __FUNCTION__, displayId);
    } else if (allLayersClientComposed) {
        auto clientTargetBufferOpt = mGralloc.Import(display->waitAndGetClientTargetBuffer());
        if (!clientTargetBufferOpt) {
            ALOGE("%s: failed to import client target buffer.", __FUNCTION__);
            return HWC3::Error::NoResources;
        }
        GrallocBuffer& clientTargetBuffer = *clientTargetBufferOpt;

        HWC3::Error error = composeSourceInto(displayInfo.compositionIntermediateStorage,  //
                                              &clientTargetBuffer,                         //
                                              compositionResultBufferData,                 //
                                              compositionResultBufferDrmFormat,            //
                                              compositionResultBufferWidth,                //
                                              compositionResultBufferHeight,               //
                                              compositionResultBufferStride,               //
                                              4);
        if (error != HWC3::Error::None) {
            ALOGE("%s: display:%" PRIu32 " failed to compose cliet target buffer" PRIu64, __FUNCTION__,
                  displayId);
            return error;
        }
    } else {
        for (Layer* layer : layers) {
            const auto layerId = layer->getId();
            const auto layerCompositionType = layer->getCompositionType();
            if (layerCompositionType != Composition::DEVICE &&
                layerCompositionType != Composition::SOLID_COLOR) {
                continue;
            }

            HWC3::Error error = composeSourceInto(displayInfo.compositionIntermediateStorage,  //
                                                  layer,                                       //
                                                  compositionResultBufferData,                 //
                                                  compositionResultBufferDrmFormat,            //
                                                  compositionResultBufferWidth,                //
                                                  compositionResultBufferHeight,               //
                                                  compositionResultBufferStride,               //
                                                  4);
            if (error != HWC3::Error::None) {
                ALOGE("%s: display:%" PRIu32 " failed to compose layer:%" PRIu64, __FUNCTION__,
                      displayId, layerId);
                return error;
            }
        }
    }

    if (display->hasColorTransform()) {
        HWC3::Error error = applyColorTransform(display->getColorTransform(),     //
                                                compositionResultBufferData,      //
                                                compositionResultBufferWidth,     //
                                                compositionResultBufferHeight,    //
                                                compositionResultBufferDrmFormat, //
                                                compositionResultBufferStride);
        if (error != HWC3::Error::None) {
            ALOGE("%s: display:%" PRIu32 " failed to apply color transform", __FUNCTION__,
                  displayId);
            return error;
        }
    }

    DEBUG_LOG("%s display:%" PRIu32 " flushing drm buffer", __FUNCTION__, displayId);

    auto [error, fence] =
        mDrmClient.flushToDisplay(displayId, displayInfo.compositionResultDrmBuffer, -1);
    if (error != HWC3::Error::None) {
        ALOGE("%s: display:%" PRIu32 " failed to flush drm buffer" PRIu64, __FUNCTION__, displayId);
    }

    *outDisplayFence = std::move(fence);
    return error;
}

bool GuestFrameComposer::canComposeLayer(Layer* layer) {
    const auto layerCompositionType = layer->getCompositionType();
    if (layerCompositionType == Composition::SOLID_COLOR) {
        return true;
    }

    if (layerCompositionType != Composition::DEVICE) {
        return false;
    }

    buffer_handle_t bufferHandle = layer->getBuffer().getBuffer();
    if (bufferHandle == nullptr) {
        ALOGW("%s received a layer with a null handle", __FUNCTION__);
        return false;
    }

    auto bufferOpt = mGralloc.Import(bufferHandle);
    if (!bufferOpt) {
        ALOGE("Failed to import layer buffer.");
        return false;
    }
    GrallocBuffer& buffer = *bufferOpt;

    auto bufferFormatOpt = buffer.GetDrmFormat();
    if (!bufferFormatOpt) {
        ALOGE("Failed to get layer buffer format.");
        return false;
    }
    uint32_t bufferFormat = *bufferFormatOpt;

    if (!IsSupportedSourceDrmFormat(bufferFormat)) {
        return false;
    }

    return true;
}

HWC3::Error GuestFrameComposer::composeSourceInto(
    AlternatingImageStorage& compositionIntermediateStorage,
    CompositionSource src,               //
    std::uint8_t* dstBuffer,             //
    std::uint32_t dstBufferDrmFormat,    //
    std::uint32_t dstBufferWidth,        //
    std::uint32_t dstBufferHeight,       //
    std::uint32_t dstBufferStrideBytes,  //
    std::uint32_t dstBufferBytesPerPixel) {
    ATRACE_CALL();



   BufferSpec dstBufferSpec(
        dstBuffer,
        /*buffer_ycbcr=*/std::nullopt,
        dstBufferWidth,
        dstBufferHeight,
        /*cropX=*/0,
        /*cropY=*/0,
        /*cropWidth=*/dstBufferWidth,
        /*cropHeight=*/dstBufferHeight,
        dstBufferDrmFormat,
        dstBufferStrideBytes,
        dstBufferBytesPerPixel);

        auto& dst = dstBufferSpec;

    ALOGE("jasonjason original bufferspec "
      " dst.buffer:%p dst.w:%d dst.h:%d dst.cropX:%d dst.cropY:%d dst.crop_w:%d dst.cropHeight:%d dst.strideBytes:%d dst.sampleBytes:%d",
      dst.buffer, dst.width, dst.height, dst.cropX, dst.cropY, dst.cropWidth, dst.cropHeight, dst.strideBytes, dst.sampleBytes);

    BufferSpec srcLayerSpec;

    std::optional<GrallocBuffer> srcBufferOpt;
    std::optional<GrallocBufferView> srcBufferViewOpt;
    std::optional<Color> fillColor;
    std::optional<libyuv::RotationMode> rotation;

    bool needsFill = false;
    bool needsConversion = false;
    bool needsScaling = false;
    bool needsRotation = false;
    bool needsTranspose = false;
    bool needsVFlip = false;
    bool needsAttenuation = false;
    bool needsBlending = false;
    bool needsCopy = false;

    if (std::holds_alternative<GrallocBuffer*>(src)) {
        GrallocBuffer* srcBuffer = std::get<GrallocBuffer*>(src);

        srcBufferViewOpt = srcBuffer->Lock();
        if (!srcBufferViewOpt) {
            ALOGE("%s: failed to lock client target buffer.", __FUNCTION__);
            return HWC3::Error::NoResources;
        }
        GrallocBufferView& srcBufferView = *srcBufferViewOpt;

        auto srcLayerSpecOpt = GetBufferSpec(*srcBuffer, srcBufferView);
        if (!srcLayerSpecOpt) {
            return HWC3::Error::NoResources;
        }

        srcLayerSpec = *srcLayerSpecOpt;

        needsConversion = srcLayerSpec.drmFormat != dstBufferDrmFormat;
        needsCopy = !needsConversion;
    } else if (std::holds_alternative<Layer*>(src)) {
        Layer* srcLayer = std::get<Layer*>(src);

        common::Rect srcLayerDisplayFrame = srcLayer->getDisplayFrame();

        dstBufferSpec.cropX =
            static_cast<uint32_t>(srcLayerDisplayFrame.left);
        dstBufferSpec.cropY =
            static_cast<uint32_t>(srcLayerDisplayFrame.top);
        dstBufferSpec.cropWidth =
            static_cast<uint32_t>(srcLayerDisplayFrame.right - srcLayerDisplayFrame.left);
        dstBufferSpec.cropHeight =
            static_cast<uint32_t>(srcLayerDisplayFrame.bottom - srcLayerDisplayFrame.top);

        ALOGE("jasonjason composing from src layer display frame x:%d y:%d w:%d h:%d",
              dstBufferSpec.cropX, dstBufferSpec.cropY, dstBufferSpec.cropWidth, dstBufferSpec.cropHeight);

        rotation = GetRotationFromTransform(srcLayer->getTransform());

        const auto srcLayerCompositionType = srcLayer->getCompositionType();
        if (srcLayerCompositionType == Composition::DEVICE) {
            srcBufferOpt = mGralloc.Import(srcLayer->waitAndGetBuffer());
            if (!srcBufferOpt) {
                ALOGE("%s: failed to import layer buffer.", __FUNCTION__);
                return HWC3::Error::NoResources;
            }
            GrallocBuffer& srcBuffer = *srcBufferOpt;

            srcBufferViewOpt = srcBuffer.Lock();
            if (!srcBufferViewOpt) {
                ALOGE("%s: failed to lock import layer buffer.", __FUNCTION__);
                return HWC3::Error::NoResources;
            }
            GrallocBufferView& srcBufferView = *srcBufferViewOpt;

            auto srcLayerSpecOpt = GetBufferSpec(srcBuffer, srcBufferView, srcLayer->getSourceCropInt());
            if (!srcLayerSpecOpt) {
                return HWC3::Error::NoResources;
            }

            srcLayerSpec = *srcLayerSpecOpt;
        } else if (srcLayerCompositionType == Composition::SOLID_COLOR) {
            fillColor = srcLayer->getColor();
        }

        needsFill = srcLayerCompositionType == Composition::SOLID_COLOR;
        needsConversion = srcLayerCompositionType == Composition::DEVICE &&
                          srcLayerSpec.drmFormat != dstBufferDrmFormat;
        needsScaling = LayerNeedsScaling(*srcLayer);
        needsRotation = rotation != libyuv::kRotate0;
        needsTranspose = needsRotation && rotation != libyuv::kRotate180;
        needsVFlip = GetVFlipFromTransform(srcLayer->getTransform());
        needsAttenuation = LayerNeedsAttenuation(*srcLayer);
        needsBlending = LayerNeedsBlending(*srcLayer);
        needsCopy = !(needsConversion || needsScaling || needsRotation || needsVFlip ||
                        needsAttenuation || needsBlending);
    }

    // Add the destination layer to the bottom of the buffer stack
    std::vector<BufferSpec> dstBufferStack(1, dstBufferSpec);

    // If more than operation is to be performed, a temporary buffer is needed for
    // each additional operation

    // N operations need N destination buffers, the destination layer (the
    // framebuffer) is one of them, so only N-1 temporary buffers are needed.
    // Vertical flip is not taken into account because it can be done together
    // with any other operation.
    int neededIntermediateImages = (needsFill ? 1 : 0) +        //
                                   (needsConversion ? 1 : 0) +  //
                                   (needsScaling ? 1 : 0) +     //
                                   (needsRotation ? 1 : 0) +    //
                                   (needsAttenuation ? 1 : 0) + //
                                   (needsBlending ? 1 : 0) +    //
                                   (needsCopy ? 1 : 0) - 1;

    // Scratch buffers only need to be as large as the actual output area.
    const uint32_t scratchBufferWidth = dstBufferSpec.cropWidth;
    const uint32_t scratchBufferHeight = dstBufferSpec.cropHeight;

    const uint32_t scratchBufferStrideBytes =
        AlignToPower2(scratchBufferWidth * dstBufferBytesPerPixel, 4);
    const uint32_t scratchBufferSizeBytes = scratchBufferHeight * scratchBufferStrideBytes;

    ALOGE("jasonjason scratchBufferSizeBytes:%d", scratchBufferSizeBytes);

    for (uint32_t i = 0; i < neededIntermediateImages; i++) {
        BufferSpec scratchBufferspec(
            compositionIntermediateStorage.getRotatingScratchBuffer(scratchBufferSizeBytes, i),
            scratchBufferWidth, scratchBufferHeight, dstBufferDrmFormat, scratchBufferSizeBytes);
        dstBufferStack.push_back(scratchBufferspec);
    }

    // Filling, conversion, and scaling should always be the first operations, so
    // that every other operation works on equally sized frames (guaranteed to fit
    // in the scratch buffers) in a common format.

    if (needsFill) {
        BufferSpec& dstBufferSpec = dstBufferStack.back();

        int retval = DoFill(dstBufferSpec, *fillColor);
        if (retval) {
            ALOGE("Got error code %d from DoFill function", retval);
        }

        srcLayerSpec = dstBufferSpec;
        dstBufferStack.pop_back();
    }

    // TODO(jemoreira): We are converting to ARGB as the first step under the
    // assumption that scaling ARGB is faster than scaling I420 (the most common).
    // This should be confirmed with testing.
    if (needsConversion) {
        BufferSpec& dstBufferSpec = dstBufferStack.back();
        if (needsScaling || needsTranspose) {
            // If a rotation or a scaling operation are needed the dimensions at the
            // top of the buffer stack are wrong (wrong sizes for scaling, swapped
            // width and height for 90 and 270 rotations).
            // Make width and height match the crop sizes on the source
            uint32_t srcWidth = srcLayerSpec.cropWidth;
            uint32_t srcHeight = srcLayerSpec.cropHeight;
            uint32_t dst_strideBytes = AlignToPower2(srcWidth * dstBufferBytesPerPixel, 4);
            uint32_t neededSize = dst_strideBytes * srcHeight;
            dstBufferSpec.width = srcWidth;
            dstBufferSpec.height = srcHeight;
            // Adjust the stride accordingly
            dstBufferSpec.strideBytes = dst_strideBytes;
            // Crop sizes also need to be adjusted
            dstBufferSpec.cropWidth = srcWidth;
            dstBufferSpec.cropHeight = srcHeight;
            // cropX and y are fine at 0, format is already set to match destination

            // In case of a scale, the source frame may be bigger than the default tmp
            // buffer size
            dstBufferSpec.buffer =
                compositionIntermediateStorage.getSpecialScratchBuffer(neededSize);
        }

        int retval = DoConversion(srcLayerSpec, dstBufferSpec, needsVFlip);
        if (retval) {
            ALOGE("Got error code %d from DoConversion function", retval);
        }
        needsVFlip = false;
        srcLayerSpec = dstBufferSpec;
        dstBufferStack.pop_back();
    }

    if (needsScaling) {
        BufferSpec& dstBufferSpec = dstBufferStack.back();
        if (needsTranspose) {
            // If a rotation is needed, the temporary buffer has the correct size but
            // needs to be transposed and have its stride updated accordingly. The
            // crop sizes also needs to be transposed, but not the x and y since they
            // are both zero in a temporary buffer (and it is a temporary buffer
            // because a rotation will be performed next).
            std::swap(dstBufferSpec.width, dstBufferSpec.height);
            std::swap(dstBufferSpec.cropWidth, dstBufferSpec.cropHeight);
            // TODO (jemoreira): Aligment (To align here may cause the needed size to
            // be bigger than the buffer, so care should be taken)
            dstBufferSpec.strideBytes = dstBufferSpec.width * dstBufferBytesPerPixel;
        }
        int retval = DoScaling(srcLayerSpec, dstBufferSpec, needsVFlip);
        needsVFlip = false;
        if (retval) {
            ALOGE("Got error code %d from DoScaling function", retval);
        }
        srcLayerSpec = dstBufferSpec;
        dstBufferStack.pop_back();
    }

    if (needsRotation) {
        int retval = DoRotation(srcLayerSpec, dstBufferStack.back(), *rotation, needsVFlip);
        needsVFlip = false;
        if (retval) {
            ALOGE("Got error code %d from DoTransform function", retval);
        }
        srcLayerSpec = dstBufferStack.back();
        dstBufferStack.pop_back();
    }

    if (needsAttenuation) {
        int retval = DoAttenuation(srcLayerSpec, dstBufferStack.back(), needsVFlip);
        needsVFlip = false;
        if (retval) {
            ALOGE("Got error code %d from DoBlending function", retval);
        }
        srcLayerSpec = dstBufferStack.back();
        dstBufferStack.pop_back();
    }

    if (needsCopy) {
        int retval = CopyDrm8888Format(srcLayerSpec, dstBufferStack.back(), needsVFlip);
        needsVFlip = false;
        if (retval) {
            ALOGE("Got error code %d from DoBlending function", retval);
        }
        srcLayerSpec = dstBufferStack.back();
        dstBufferStack.pop_back();
    }

    // Blending (if needed) should always be the last operation, so that it reads
    // and writes in the destination layer and not some temporary buffer.
    if (needsBlending) {
        int retval = DoBlending(srcLayerSpec, dstBufferStack.back(), needsVFlip);
        needsVFlip = false;
        if (retval) {
            ALOGE("Got error code %d from DoBlending function", retval);
        }
        // Don't need to assign destination to source in the last one
        dstBufferStack.pop_back();
    }

    return HWC3::Error::None;
}

namespace {

// Returns a color matrix that can be used with libyuv by converting values
// in -1 to 1 into -64 to 64 and converting to column-major.
//
// The input color transform is of the form:
//
// |r.r r.g r.b 0|
// |g.r g.g g.b 0|
// |b.r b.g b.b 0|
// |Tr  Tg  Tb  1|
//
// in row-major form: {r.r, r.g, r.b, 0, g.r, ...}.
HWC3::Error ToLibyuvColorMatrix(const std::array<float, 16>& in, uint32_t drmFormat,
                                std::array<std::int8_t, 16>& out) {
    for (size_t r = 0; r < 4; r++) {
        for (size_t c = 0; c < 4; c++) {
            size_t indexIn = (4 * r) + c;
            size_t indexOut = (4 * c) + r;

            out[indexOut] = static_cast<std::int8_t>(
                std::max(-128, std::min(127, static_cast<int>(in[indexIn] * 64.0f + 0.5f))));
        }
    }

    if (drmFormat == DRM_FORMAT_ABGR8888) {
        // No-op
    } else if (drmFormat == DRM_FORMAT_ARGB8888) {
        std::swap(out[0], out[8]);
        std::swap(out[1], out[9]);
        std::swap(out[2], out[10]);
        std::swap(out[3], out[11]);
    } else {
        ALOGE("Unhandled format %s for libyuv color matrix.", GetDrmFormatString(drmFormat));
        return HWC3::Error::BadParameter;
    }
    return HWC3::Error::None;
}

}  // namespace

HWC3::Error GuestFrameComposer::applyColorTransform(
    const std::array<float, 16>& colorTransform,   //
    std::uint8_t* buffer,                          //
    std::uint32_t bufferWidth,                     //
    std::uint32_t bufferHeight,                    //
    std::uint32_t bufferDrmFormat,                 //
    std::uint32_t bufferStrideBytes) {
    ATRACE_CALL();

    std::array<std::int8_t, 16> colorTransformLibyuv;
    HWC3::Error result = ToLibyuvColorMatrix(colorTransform, bufferDrmFormat, colorTransformLibyuv);
    if (result != HWC3::Error::None) {
        ALOGE("Unable to get color transform.");
        return result;
    }
    libyuv::ARGBColorMatrix(buffer, static_cast<int>(bufferStrideBytes),  //
                            buffer, static_cast<int>(bufferStrideBytes),  //
                            colorTransformLibyuv.data(),                  //
                            static_cast<int>(bufferWidth),                //
                            static_cast<int>(bufferHeight));

    return HWC3::Error::None;
}

}  // namespace aidl::android::hardware::graphics::composer3::impl
