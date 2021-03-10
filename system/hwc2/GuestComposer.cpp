/*
 * Copyright 2021 The Android Open Source Project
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

#include "GuestComposer.h"

#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <device_config_shared.h>
#include <drm_fourcc.h>
#include <libyuv.h>
#include <ui/GraphicBuffer.h>
#include <ui/GraphicBufferAllocator.h>
#include <ui/GraphicBufferMapper.h>

#include "Device.h"
#include "Display.h"
#include "Drm.h"
#include "Layer.h"

namespace android {
namespace {

uint64_t AlignToPowerOf2(uint64_t val, uint8_t align_log) {
  uint64_t align = 1ULL << align_log;
  return ((val + (align - 1)) / align) * align;
}

bool LayerNeedsScaling(const Layer& layer) {
  hwc_rect_t crop = layer.getSourceCropInt();
  hwc_rect_t frame = layer.getDisplayFrame();

  int from_w = crop.right - crop.left;
  int from_h = crop.bottom - crop.top;
  int to_w = frame.right - frame.left;
  int to_h = frame.bottom - frame.top;

  bool not_rot_scale = from_w != to_w || from_h != to_h;
  bool rot_scale = from_w != to_h || from_h != to_w;

  bool needs_rot = layer.getTransform() & HAL_TRANSFORM_ROT_90;

  return needs_rot ? rot_scale : not_rot_scale;
}

bool LayerNeedsBlending(const Layer& layer) {
  return layer.getBlendMode() != HWC2::BlendMode::None;
}

bool LayerNeedsAttenuation(const Layer& layer) {
  return layer.getBlendMode() == HWC2::BlendMode::Coverage;
}

struct BufferSpec;
typedef int (*ConverterFunction)(const BufferSpec& src, const BufferSpec& dst,
                                 bool v_flip);
int DoCopy(const BufferSpec& src, const BufferSpec& dst, bool v_flip);
int ConvertFromYV12(const BufferSpec& src, const BufferSpec& dst, bool v_flip);

ConverterFunction GetConverterForDrmFormat(uint32_t drm_format) {
  switch (drm_format) {
    case DRM_FORMAT_ABGR8888:
    case DRM_FORMAT_XBGR8888:
      return &DoCopy;
    case DRM_FORMAT_YVU420:
      return &ConvertFromYV12;
  }
  ALOGW("Unsupported format: %d(%s), returning null converter",
        drm_format, GetDrmFormatString(drm_format));
  return nullptr;
}

bool IsDrmFormatSupported(uint32_t drm_format) {
  return GetConverterForDrmFormat(drm_format) != nullptr;
}

/*******************************************************************************
Libyuv's convert functions only allow the combination of any rotation (multiple
of 90 degrees) and a vertical flip, but not horizontal flips.
Surfaceflinger's transformations are expressed in terms of a vertical flip, a
horizontal flip and/or a single 90 degrees clockwise rotation (see
NATIVE_WINDOW_TRANSFORM_HINT documentation on system/window.h for more insight).
The following code allows to turn a horizontal flip into a 180 degrees rotation
and a vertical flip.
*******************************************************************************/
libyuv::RotationMode GetRotationFromTransform(uint32_t transform) {
  uint32_t rotation =
      (transform & HAL_TRANSFORM_ROT_90) ? 1 : 0;          // 1 * ROT90 bit
  rotation += (transform & HAL_TRANSFORM_FLIP_H) ? 2 : 0;  // 2 * VFLIP bit
  return static_cast<libyuv::RotationMode>(90 * rotation);
}

bool GetVFlipFromTransform(uint32_t transform) {
  // vertical flip xor horizontal flip
  return ((transform & HAL_TRANSFORM_FLIP_V) >> 1) ^
         (transform & HAL_TRANSFORM_FLIP_H);
}

struct BufferSpec {
  uint8_t* buffer;
  std::optional<android_ycbcr> buffer_ycbcr;
  int width;
  int height;
  int crop_x;
  int crop_y;
  int crop_width;
  int crop_height;
  uint32_t drm_format;
  int stride_bytes;
  int sample_bytes;

  BufferSpec(uint8_t* buffer,
             std::optional<android_ycbcr> buffer_ycbcr,
             int width,
             int height,
             int crop_x,
             int crop_y,
             int crop_width,
             int crop_height,
             uint32_t drm_format,
             int stride_bytes,
             int sample_bytes)
      : buffer(buffer),
        buffer_ycbcr(buffer_ycbcr),
        width(width),
        height(height),
        crop_x(crop_x),
        crop_y(crop_y),
        crop_width(crop_width),
        crop_height(crop_height),
        drm_format(drm_format),
        stride_bytes(stride_bytes),
        sample_bytes(sample_bytes) {}

  BufferSpec(uint8_t* buffer,
             int width,
             int height,
             int stride_bytes)
      : BufferSpec(buffer,
                   /*buffer_ycbcr=*/std::nullopt,
                   width,
                   height,
                   /*crop_x=*/0,
                   /*crop_y=*/0,
                   /*crop_width=*/width,
                   /*crop_height=*/height,
                   /*drm_format=*/DRM_FORMAT_ABGR8888,
                   stride_bytes,
                   /*sample_bytes=*/4) {}

};

int ConvertFromYV12(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
  // The following calculation of plane offsets and alignments are based on
  // swiftshader's Sampler::setTextureLevel() implementation
  // (Renderer/Sampler.cpp:225)

  auto& src_buffer_ycbcr_opt = src.buffer_ycbcr;
  if (!src_buffer_ycbcr_opt) {
    ALOGE("%s called on non ycbcr buffer", __FUNCTION__);
    return -1;
  }
  auto& src_buffer_ycbcr = *src_buffer_ycbcr_opt;

  // The libyuv::I420ToARGB() function is for tri-planar.
  if (src_buffer_ycbcr.chroma_step != 1) {
    ALOGE("%s called with bad chroma step", __FUNCTION__);
    return -1;
  }

  uint8_t* src_y = reinterpret_cast<uint8_t*>(src_buffer_ycbcr.y);
  int stride_y = src_buffer_ycbcr.ystride;
  uint8_t* src_u = reinterpret_cast<uint8_t*>(src_buffer_ycbcr.cb);
  int stride_u = src_buffer_ycbcr.cstride;
  uint8_t* src_v = reinterpret_cast<uint8_t*>(src_buffer_ycbcr.cr);
  int stride_v = src_buffer_ycbcr.cstride;

  // Adjust for crop
  src_y += src.crop_y * stride_y + src.crop_x;
  src_v += (src.crop_y / 2) * stride_v + (src.crop_x / 2);
  src_u += (src.crop_y / 2) * stride_u + (src.crop_x / 2);
  uint8_t* dstBuffer = dst.buffer + dst.crop_y * dst.stride_bytes +
                        dst.crop_x * dst.sample_bytes;

  // YV12 is the same as I420, with the U and V planes swapped
  return libyuv::I420ToARGB(src_y, stride_y,
                            src_v, stride_v,
                            src_u, stride_u,
                            dstBuffer, dst.stride_bytes,
                            dst.crop_width,
                            v_flip ? -dst.crop_height : dst.crop_height);
}

int DoConversion(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
  return (*GetConverterForDrmFormat(src.drm_format))(src, dst, v_flip);
}

int DoCopy(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
  // Point to the upper left corner of the crop rectangle
  uint8_t* src_buffer = src.buffer + src.crop_y * src.stride_bytes +
                        src.crop_x * src.sample_bytes;
  uint8_t* dstBuffer = dst.buffer + dst.crop_y * dst.stride_bytes +
                        dst.crop_x * dst.sample_bytes;
  int width = src.crop_width;
  int height = src.crop_height;

  if (v_flip) {
    height = -height;
  }

  // HAL formats are named based on the order of the pixel componets on the
  // byte stream, while libyuv formats are named based on the order of those
  // pixel components in an integer written from left to right. So
  // libyuv::FOURCC_ARGB is equivalent to HAL_PIXEL_FORMAT_BGRA_8888.
  auto ret = libyuv::ARGBCopy(src_buffer, src.stride_bytes,
                              dstBuffer, dst.stride_bytes,
                              width, height);
  return ret;
}

int DoRotation(const BufferSpec& src, const BufferSpec& dst,
               libyuv::RotationMode rotation, bool v_flip) {
  // Point to the upper left corner of the crop rectangles
  uint8_t* src_buffer = src.buffer + src.crop_y * src.stride_bytes +
                        src.crop_x * src.sample_bytes;
  uint8_t* dstBuffer = dst.buffer + dst.crop_y * dst.stride_bytes +
                        dst.crop_x * dst.sample_bytes;
  int width = src.crop_width;
  int height = src.crop_height;

  if (v_flip) {
    height = -height;
  }

  return libyuv::ARGBRotate(src_buffer, src.stride_bytes,
                            dstBuffer, dst.stride_bytes,
                            width, height, rotation);
}

int DoScaling(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
  // Point to the upper left corner of the crop rectangles
  uint8_t* src_buffer = src.buffer + src.crop_y * src.stride_bytes +
                        src.crop_x * src.sample_bytes;
  uint8_t* dstBuffer = dst.buffer + dst.crop_y * dst.stride_bytes +
                        dst.crop_x * dst.sample_bytes;
  int src_width = src.crop_width;
  int src_height = src.crop_height;
  int dst_width = dst.crop_width;
  int dst_height = dst.crop_height;

  if (v_flip) {
    src_height = -src_height;
  }

  return libyuv::ARGBScale(src_buffer, src.stride_bytes, src_width, src_height,
                           dstBuffer, dst.stride_bytes, dst_width, dst_height,
                           libyuv::kFilterBilinear);
}

int DoAttenuation(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
  // Point to the upper left corner of the crop rectangles
  uint8_t* src_buffer = src.buffer + src.crop_y * src.stride_bytes +
                        src.crop_x * src.sample_bytes;
  uint8_t* dstBuffer = dst.buffer + dst.crop_y * dst.stride_bytes +
                        dst.crop_x * dst.sample_bytes;
  int width = dst.crop_width;
  int height = dst.crop_height;

  if (v_flip) {
    height = -height;
  }

  return libyuv::ARGBAttenuate(src_buffer, src.stride_bytes,
                               dstBuffer, dst.stride_bytes,
                               width, height);
}

int DoBlending(const BufferSpec& src, const BufferSpec& dst, bool v_flip) {
  // Point to the upper left corner of the crop rectangles
  uint8_t* src_buffer = src.buffer + src.crop_y * src.stride_bytes +
                        src.crop_x * src.sample_bytes;
  uint8_t* dstBuffer = dst.buffer + dst.crop_y * dst.stride_bytes +
                        dst.crop_x * dst.sample_bytes;
  int width = dst.crop_width;
  int height = dst.crop_height;

  if (v_flip) {
    height = -height;
  }

  // libyuv's ARGB format is hwcomposer's BGRA format, since blending only cares
  // for the position of alpha in the pixel and not the position of the colors
  // this function is perfectly usable.
  return libyuv::ARGBBlend(src_buffer, src.stride_bytes,
                           dstBuffer, dst.stride_bytes,
                           dstBuffer, dst.stride_bytes,
                           width, height);
}

std::optional<BufferSpec> GetBufferSpec(
    GrallocBuffer& buffer,
    GrallocBufferView& buffer_view,
    const hwc_rect_t& buffer_crop) {
  auto buffer_format_opt = buffer.GetDrmFormat();
  if (!buffer_format_opt) {
    ALOGE("Failed to get gralloc buffer format.");
    return std::nullopt;
  }
  uint32_t buffer_format = *buffer_format_opt;

  auto buffer_width_opt = buffer.GetWidth();
  if (!buffer_width_opt) {
    ALOGE("Failed to get gralloc buffer width.");
    return std::nullopt;
  }
  uint32_t buffer_width = *buffer_width_opt;

  auto buffer_height_opt = buffer.GetHeight();
  if (!buffer_height_opt) {
    ALOGE("Failed to get gralloc buffer height.");
    return std::nullopt;
  }
  uint32_t buffer_height = *buffer_height_opt;

  uint8_t* buffer_data = nullptr;
  uint32_t buffer_stride_bytes = 0;
  std::optional<android_ycbcr> buffer_ycbcr_data;

  if (buffer_format == DRM_FORMAT_NV12 ||
      buffer_format == DRM_FORMAT_NV21 ||
      buffer_format == DRM_FORMAT_YVU420) {
    buffer_ycbcr_data = buffer_view.GetYCbCr();
    if (!buffer_ycbcr_data) {
      ALOGE("%s failed to get raw ycbcr from view.", __FUNCTION__);
      return std::nullopt;
    }
  } else {
    auto buffer_data_opt = buffer_view.Get();
    if (!buffer_data_opt) {
      ALOGE("%s failed to lock gralloc buffer.", __FUNCTION__);
      return std::nullopt;
    }
    buffer_data = reinterpret_cast<uint8_t*>(*buffer_data_opt);

    auto buffer_stride_bytes_opt = buffer.GetMonoPlanarStrideBytes();
    if (!buffer_stride_bytes_opt) {
      ALOGE("%s failed to get plane stride.", __FUNCTION__);
      return std::nullopt;
    }
    buffer_stride_bytes = *buffer_stride_bytes_opt;
  }

  return BufferSpec(
      buffer_data,
      buffer_ycbcr_data,
      buffer_width,
      buffer_height,
      buffer_crop.left,
      buffer_crop.top,
      buffer_crop.right - buffer_crop.left,
      buffer_crop.bottom - buffer_crop.top,
      buffer_format,
      buffer_stride_bytes,
      GetDrmFormatBytesPerPixel(buffer_format));
}

}  // namespace

HWC2::Error GuestComposer::init() {
  DEBUG_LOG("%s", __FUNCTION__);

  if (!mDrmPresenter.init()) {
    ALOGE("%s: failed to initialize DrmPresenter", __FUNCTION__);
    return HWC2::Error::NoResources;
  }

  return HWC2::Error::None;
}

HWC2::Error GuestComposer::createDisplays(
    Device* device, const AddDisplayToDeviceFunction& addDisplayToDeviceFn) {
  DEBUG_LOG("%s", __FUNCTION__);

  HWC2::Error error = HWC2::Error::None;

  std::vector<DisplayConfig> displayConfigs;

  error = getDisplayConfigsFromDeviceConfig(&displayConfigs);
  if (error != HWC2::Error::None) {
    ALOGE("%s failed to get display configs from device config", __FUNCTION__);
    return error;
  }

  error = getDisplayConfigsFromSystemProp(&displayConfigs);
  if (error != HWC2::Error::None) {
    ALOGE("%s failed to get display configs from system prop", __FUNCTION__);
    return error;
  }

  for (const auto& displayConfig : displayConfigs) {
    auto display = std::make_unique<Display>(*device, this);
    if (display == nullptr) {
      ALOGE("%s failed to allocate display", __FUNCTION__);
      return HWC2::Error::NoResources;
    }

    auto displayId = display->getId();

    error = display->init(displayConfig.width,   //
                          displayConfig.height,  //
                          displayConfig.dpiX,    //
                          displayConfig.dpiY,    //
                          displayConfig.refreshRateHz);
    if (error != HWC2::Error::None) {
      ALOGE("%s failed to initialize display:%" PRIu64, __FUNCTION__,
            displayId);
      return error;
    }

    auto it = mDisplayInfos.find(displayId);
    if (it != mDisplayInfos.end()) {
      ALOGE("%s: display:%" PRIu64 " already created?", __FUNCTION__,
            displayId);
    }

    GuestComposerDisplayInfo& displayInfo = mDisplayInfos[displayId];

    uint32_t bufferStride;
    buffer_handle_t bufferHandle;

    auto status = GraphicBufferAllocator::get().allocate(
        displayConfig.width,     //
        displayConfig.height,    //
        PIXEL_FORMAT_RGBA_8888,  //
        /*layerCount=*/1,        //
        GraphicBuffer::USAGE_HW_COMPOSER |
            GraphicBuffer::USAGE_SW_READ_OFTEN |
            GraphicBuffer::USAGE_SW_WRITE_OFTEN,  //
        &bufferHandle,                            //
        &bufferStride,                            //
        "RanchuHwc");
    if (status != OK) {
      ALOGE("%s failed to allocate composition buffer for display:%" PRIu64,
            __FUNCTION__, displayId);
      return HWC2::Error::NoResources;
    }

    displayInfo.compositionResultBuffer = bufferHandle;

    displayInfo.compositionResultDrmBuffer = std::make_unique<DrmBuffer>(
        displayInfo.compositionResultBuffer, mDrmPresenter);

    error = addDisplayToDeviceFn(std::move(display));
    if (error != HWC2::Error::None) {
      ALOGE("%s failed to add display:%" PRIu64, __FUNCTION__, displayId);
      return error;
    }
  }

  return HWC2::Error::None;
}

HWC2::Error GuestComposer::getDisplayConfigsFromDeviceConfig(
    std::vector<GuestComposer::DisplayConfig>* configs) {
  DEBUG_LOG("%s", __FUNCTION__);

  const auto deviceConfig = cuttlefish::GetDeviceConfig();
  for (const auto& deviceDisplayConfig : deviceConfig.display_config()) {
    DisplayConfig displayConfig = {
        .width = deviceDisplayConfig.width(),
        .height = deviceDisplayConfig.height(),
        .dpiX = deviceDisplayConfig.dpi(),
        .dpiY = deviceDisplayConfig.dpi(),
        .refreshRateHz = deviceDisplayConfig.refresh_rate_hz(),
    };

    configs->push_back(displayConfig);
  }

  return HWC2::Error::None;
}

HWC2::Error GuestComposer::getDisplayConfigsFromSystemProp(
    std::vector<GuestComposer::DisplayConfig>* configs) {
  DEBUG_LOG("%s", __FUNCTION__);

  static constexpr const char kExternalDisplayProp[] =
      "hwservicemanager.external.displays";

  const auto propString = android::base::GetProperty(kExternalDisplayProp, "");
  DEBUG_LOG("%s: prop value is: %s", __FUNCTION__, propString.c_str());

  if (propString.empty()) {
    return HWC2::Error::None;
  }

  const std::vector<std::string> propStringParts =
      android::base::Split(propString, ",");
  if (propStringParts.size() % 5 != 0) {
    ALOGE("%s: Invalid syntax for system prop %s which is %s", __FUNCTION__,
          kExternalDisplayProp, propString.c_str());
    return HWC2::Error::BadParameter;
  }

  std::vector<int> propIntParts;
  for (const std::string& propStringPart : propStringParts) {
    int propIntPart;
    if (!android::base::ParseInt(propStringPart, &propIntPart)) {
      ALOGE("%s: Invalid syntax for system prop %s which is %s", __FUNCTION__,
            kExternalDisplayProp, propString.c_str());
      return HWC2::Error::BadParameter;
    }
    propIntParts.push_back(propIntPart);
  }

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

  return HWC2::Error::None;
}

HWC2::Error GuestComposer::validateDisplay(
    Display* display, std::unordered_map<hwc2_layer_t, HWC2::Composition>*
                          outLayerCompositionChanges) {
  const auto displayId = display->getId();
  DEBUG_LOG("%s display:%" PRIu64, __FUNCTION__, displayId);

  const std::vector<Layer*>& layers = display->getOrderedLayers();

  bool fallbackToClientComposition = false;
  for (Layer* layer : layers) {
    const auto layerId = layer->getId();
    const auto layerCompositionType = layer->getCompositionType();
    const auto layerCompositionTypeString = to_string(layerCompositionType);

    if (layerCompositionType == HWC2::Composition::Invalid) {
      ALOGE("%s display:%" PRIu64 " layer:%" PRIu64 " has Invalid composition",
            __FUNCTION__, displayId, layerId);
      continue;
    }

    if (layerCompositionType == HWC2::Composition::Client ||
        layerCompositionType == HWC2::Composition::Cursor ||
        layerCompositionType == HWC2::Composition::Sideband ||
        layerCompositionType == HWC2::Composition::SolidColor) {
      ALOGW("%s: display:%" PRIu64 " layer:%" PRIu64
            " has composition type %s, falling back to client composition",
            __FUNCTION__, displayId, layerId,
            layerCompositionTypeString.c_str());
      fallbackToClientComposition = true;
      break;
    }

    if (!canComposeLayer(layer)) {
      ALOGW("%s: display:%" PRIu64 " layer:%" PRIu64
            " composition not supported, falling back to client composition",
            __FUNCTION__, displayId, layerId);
      fallbackToClientComposition = true;
      break;
    }
  }

  if (display->hasColorTransform()) {
    fallbackToClientComposition = true;
  }

  if (fallbackToClientComposition) {
    for (Layer* layer : layers) {
      const auto layerId = layer->getId();
      const auto layerCompositionType = layer->getCompositionType();

      if (layerCompositionType == HWC2::Composition::Invalid) {
        continue;
      }
      if (layerCompositionType != HWC2::Composition::Client) {
        DEBUG_LOG("%s display:%" PRIu64 " layer:%" PRIu64
                  "composition updated to Client",
                  __FUNCTION__, displayId, layerId);
        (*outLayerCompositionChanges)[layerId] = HWC2::Composition::Client;
      }
    }
  }

  // We can not draw below a Client (SurfaceFlinger) composed layer. Change all
  // layers below a Client composed layer to also be Client composed.
  if (layers.size() > 1) {
    for (std::size_t layerIndex = layers.size() - 1; layerIndex > 0;
         layerIndex--) {
      auto layer = layers[layerIndex];
      auto layerCompositionType = layer->getCompositionType();

      if (layerCompositionType == HWC2::Composition::Client) {
        for (std::size_t lowerLayerIndex = 0; lowerLayerIndex < layerIndex;
             lowerLayerIndex++) {
          auto lowerLayer = layers[lowerLayerIndex];
          auto lowerLayerId = lowerLayer->getId();
          auto lowerLayerCompositionType = lowerLayer->getCompositionType();

          if (lowerLayerCompositionType != HWC2::Composition::Client) {
            DEBUG_LOG("%s: display:%" PRIu64 " changing layer:%" PRIu64
                      " to Client because"
                      "hwcomposer can not draw below the Client composed "
                      "layer:%" PRIu64,
                      __FUNCTION__, displayId, lowerLayerId, layer->getId());

            (*outLayerCompositionChanges)[lowerLayerId] =
                HWC2::Composition::Client;
          }
        }
      }
    }
  }

  return HWC2::Error::None;
}

HWC2::Error GuestComposer::presentDisplay(Display* display,
                                          int32_t* outRetireFence) {
  const auto displayId = display->getId();
  DEBUG_LOG("%s display:%" PRIu64, __FUNCTION__, displayId);

  auto it = mDisplayInfos.find(displayId);
  if (it == mDisplayInfos.end()) {
    ALOGE("%s: display:%" PRIu64 " not found", __FUNCTION__, displayId);
    return HWC2::Error::NoResources;
  }

  GuestComposerDisplayInfo& displayInfo = it->second;

  if (displayInfo.compositionResultBuffer == nullptr) {
  	ALOGE("%s: display:%" PRIu64 " missing composition result buffer", __FUNCTION__,
          displayId);
  	return HWC2::Error::NoResources;
  }

  std::optional<GrallocBuffer> compositionResultBufferOpt =
      mGralloc.Import(displayInfo.compositionResultBuffer);
  if (!compositionResultBufferOpt) {
    ALOGE("%s: display:%" PRIu64 " failed to import buffer", __FUNCTION__,
          displayId);
    return HWC2::Error::NoResources;
  }

  std::optional<uint32_t> compositionResultBufferWidthOpt =
      compositionResultBufferOpt->GetWidth();
  if (!compositionResultBufferWidthOpt) {
    ALOGE("%s: display:%" PRIu64 " failed to query buffer width", __FUNCTION__,
          displayId);
    return HWC2::Error::NoResources;
  }

  std::optional<uint32_t> compositionResultBufferHeightOpt =
      compositionResultBufferOpt->GetHeight();
  if (!compositionResultBufferHeightOpt) {
    ALOGE("%s: display:%" PRIu64 " failed to query buffer height", __FUNCTION__,
          displayId);
    return HWC2::Error::NoResources;
  }

  std::optional<uint32_t> compositionResultBufferStrideOpt =
      compositionResultBufferOpt->GetMonoPlanarStrideBytes();
  if (!compositionResultBufferStrideOpt) {
    ALOGE("%s: display:%" PRIu64 " failed to query buffer stride", __FUNCTION__,
          displayId);
    return HWC2::Error::NoResources;
  }

  std::optional<GrallocBufferView> compositionResultBufferViewOpt =
      compositionResultBufferOpt->Lock();
  if (!compositionResultBufferViewOpt) {
    ALOGE("%s: display:%" PRIu64 " failed to get buffer view", __FUNCTION__,
          displayId);
    return HWC2::Error::NoResources;
  }

  const std::optional<void*> compositionResultBufferDataOpt =
      compositionResultBufferViewOpt->Get();
  if (!compositionResultBufferDataOpt) {
    ALOGE("%s: display:%" PRIu64 " failed to get buffer data", __FUNCTION__,
          displayId);
    return HWC2::Error::NoResources;
  }

  uint32_t compositionResultBufferWidth = *compositionResultBufferWidthOpt;
  uint32_t compositionResultBufferHeight = *compositionResultBufferHeightOpt;
  uint32_t compositionResultBufferStride = *compositionResultBufferStrideOpt;
  uint8_t* compositionResultBufferData =
      reinterpret_cast<uint8_t*>(*compositionResultBufferDataOpt);

  const std::vector<Layer*>& layers = display->getOrderedLayers();
  for (Layer* layer : layers) {
  	const auto layerId = layer->getId();
    const auto layerCompositionType = layer->getCompositionType();
    if (layerCompositionType != HWC2::Composition::Device) {
      continue;
    }

    HWC2::Error error = composerLayerInto(
    	layer, //
    	compositionResultBufferData, //
    	compositionResultBufferWidth, //
      compositionResultBufferHeight, //
      compositionResultBufferStride, //
      4);
    if (error != HWC2::Error::None) {
      ALOGE("%s: display:%" PRIu64 " failed to compose layer:%" PRIu64, __FUNCTION__, displayId, layerId);
      return error;
    }
  }

  DEBUG_LOG("%s display:%" PRIu64 " flushing drm buffer", __FUNCTION__,
            displayId);
  *outRetireFence = displayInfo.compositionResultDrmBuffer->flush();

  return HWC2::Error::None;
}

bool GuestComposer::canComposeLayer(Layer* layer) {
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

  if (!IsDrmFormatSupported(bufferFormat)) {
    return false;
  }

  return true;
}

HWC2::Error GuestComposer::composerLayerInto(Layer* srcLayer,
						                                std::uint8_t* dstBuffer,
						                                std::uint32_t dstBufferWidth,
						                                std::uint32_t dstBufferHeight,
						                                std::uint32_t dstBufferStrideBytes,
						                                std::uint32_t dstBufferBytesPerPixel){

	libyuv::RotationMode rotation =
      GetRotationFromTransform(srcLayer->getTransform());

  auto srcBufferOpt = mGralloc.Import(srcLayer->waitAndGetBuffer());
  if (!srcBufferOpt) {
    ALOGE("%s: failed to import layer buffer.", __FUNCTION__);
    return HWC2::Error::NoResources;
  }
  GrallocBuffer& srcBuffer = *srcBufferOpt;

  auto srcBufferViewOpt = srcBuffer.Lock();
  if (!srcBufferViewOpt) {
    ALOGE("%s: failed to lock import layer buffer.", __FUNCTION__);
    return HWC2::Error::NoResources;
  }
  GrallocBufferView& srcBufferView = *srcBufferViewOpt;

  hwc_rect_t srcLayerCrop = srcLayer->getSourceCropInt();
  hwc_rect_t srcLayerDisplayFrame = srcLayer->getDisplayFrame();

  auto srcLayerSpecOpt = GetBufferSpec(srcBuffer, srcBufferView, srcLayerCrop);
  if (!srcLayerSpecOpt) {
    return HWC2::Error::NoResources;
  }
  BufferSpec srcLayer_spec = *srcLayerSpecOpt;

  // TODO(jemoreira): Remove the hardcoded fomat.
  bool needs_conversion = srcLayer_spec.drm_format != DRM_FORMAT_XBGR8888;
  bool needs_scaling = LayerNeedsScaling(*srcLayer);
  bool needs_rotation = rotation != libyuv::kRotate0;
  bool needs_transpose = needs_rotation && rotation != libyuv::kRotate180;
  bool needs_vflip = GetVFlipFromTransform(srcLayer->getTransform());
  bool needs_attenuation = LayerNeedsAttenuation(*srcLayer);
  bool needs_blending = LayerNeedsBlending(*srcLayer);
  bool needs_copy = !(needs_conversion || needs_scaling || needs_rotation ||
                      needs_vflip || needs_attenuation || needs_blending);

  BufferSpec dst_layer_spec(
      dstBuffer,
      /*buffer_ycbcr=*/std::nullopt,
      dstBufferWidth,
      dstBufferHeight,
      srcLayerDisplayFrame.left,
      srcLayerDisplayFrame.top,
      srcLayerDisplayFrame.right - srcLayerDisplayFrame.left,
      srcLayerDisplayFrame.bottom - srcLayerDisplayFrame.top,
      DRM_FORMAT_XBGR8888,
      dstBufferStrideBytes,
      dstBufferBytesPerPixel);

  // Add the destination layer to the bottom of the buffer stack
  std::vector<BufferSpec> dest_buffer_stack(1, dst_layer_spec);

  // If more than operation is to be performed, a temporary buffer is needed for
  // each additional operation

  // N operations need N destination buffers, the destination layer (the
  // framebuffer) is one of them, so only N-1 temporary buffers are needed.
  // Vertical flip is not taken into account because it can be done together
  // with any other operation.
  int needed_tmp_buffers = (needs_conversion ? 1 : 0) +
                           (needs_scaling ? 1 : 0) + (needs_rotation ? 1 : 0) +
                           (needs_attenuation ? 1 : 0) +
                           (needs_blending ? 1 : 0) + (needs_copy ? 1 : 0) - 1;

  int mScratchBufferwidth =
      srcLayerDisplayFrame.right - srcLayerDisplayFrame.left;
  int mScratchBufferheight =
      srcLayerDisplayFrame.bottom - srcLayerDisplayFrame.top;
  int mScratchBufferstride_bytes =
      AlignToPowerOf2(mScratchBufferwidth * dstBufferBytesPerPixel, 4);
  int mScratchBuffersize_bytes =
      mScratchBufferheight * mScratchBufferstride_bytes;

  for (int i = 0; i < needed_tmp_buffers; i++) {
    BufferSpec mScratchBufferspec(
        getRotatingScratchBuffer(mScratchBuffersize_bytes, i),
        mScratchBufferwidth,
        mScratchBufferheight,
        mScratchBufferstride_bytes);
    dest_buffer_stack.push_back(mScratchBufferspec);
  }

  // Conversion and scaling should always be the first operations, so that every
  // other operation works on equally sized frames (garanteed to fit in the tmp
  // buffers)

  // TODO(jemoreira): We are converting to ARGB as the first step under the
  // assumption that scaling ARGB is faster than scaling I420 (the most common).
  // This should be confirmed with testing.
  if (needs_conversion) {
    BufferSpec& dstBuffer_spec = dest_buffer_stack.back();
    if (needs_scaling || needs_transpose) {
      // If a rotation or a scaling operation are needed the dimensions at the
      // top of the buffer stack are wrong (wrong sizes for scaling, swapped
      // width and height for 90 and 270 rotations).
      // Make width and height match the crop sizes on the source
      int src_width = srcLayer_spec.crop_width;
      int src_height = srcLayer_spec.crop_height;
      int dst_stride_bytes =
          AlignToPowerOf2(src_width * dstBufferBytesPerPixel, 4);
      size_t needed_size = dst_stride_bytes * src_height;
      dstBuffer_spec.width = src_width;
      dstBuffer_spec.height = src_height;
      // Adjust the stride accordingly
      dstBuffer_spec.stride_bytes = dst_stride_bytes;
      // Crop sizes also need to be adjusted
      dstBuffer_spec.crop_width = src_width;
      dstBuffer_spec.crop_height = src_height;
      // crop_x and y are fine at 0, format is already set to match destination

      // In case of a scale, the source frame may be bigger than the default tmp
      // buffer size
      dstBuffer_spec.buffer = getSpecialScratchBuffer(needed_size);
    }

    int retval = DoConversion(srcLayer_spec, dstBuffer_spec, needs_vflip);
    if (retval) {
      ALOGE("Got error code %d from DoConversion function", retval);
    }
    needs_vflip = false;
    srcLayer_spec = dstBuffer_spec;
    dest_buffer_stack.pop_back();
  }

  if (needs_scaling) {
    BufferSpec& dstBuffer_spec = dest_buffer_stack.back();
    if (needs_transpose) {
      // If a rotation is needed, the temporary buffer has the correct size but
      // needs to be transposed and have its stride updated accordingly. The
      // crop sizes also needs to be transposed, but not the x and y since they
      // are both zero in a temporary buffer (and it is a temporary buffer
      // because a rotation will be performed next).
      std::swap(dstBuffer_spec.width, dstBuffer_spec.height);
      std::swap(dstBuffer_spec.crop_width, dstBuffer_spec.crop_height);
      // TODO (jemoreira): Aligment (To align here may cause the needed size to
      // be bigger than the buffer, so care should be taken)
      dstBuffer_spec.stride_bytes = dstBuffer_spec.width * dstBufferBytesPerPixel;
    }
    int retval = DoScaling(srcLayer_spec, dstBuffer_spec, needs_vflip);
    needs_vflip = false;
    if (retval) {
      ALOGE("Got error code %d from DoScaling function", retval);
    }
    srcLayer_spec = dstBuffer_spec;
    dest_buffer_stack.pop_back();
  }

  if (needs_rotation) {
    int retval = DoRotation(srcLayer_spec, dest_buffer_stack.back(), rotation,
                            needs_vflip);
    needs_vflip = false;
    if (retval) {
      ALOGE("Got error code %d from DoTransform function", retval);
    }
    srcLayer_spec = dest_buffer_stack.back();
    dest_buffer_stack.pop_back();
  }

  if (needs_attenuation) {
    int retval = DoAttenuation(srcLayer_spec, dest_buffer_stack.back(),
                               needs_vflip);
    needs_vflip = false;
    if (retval) {
      ALOGE("Got error code %d from DoBlending function", retval);
    }
    srcLayer_spec = dest_buffer_stack.back();
    dest_buffer_stack.pop_back();
  }

  if (needs_copy) {
    int retval = DoCopy(srcLayer_spec, dest_buffer_stack.back(), needs_vflip);
    needs_vflip = false;
    if (retval) {
      ALOGE("Got error code %d from DoBlending function", retval);
    }
    srcLayer_spec = dest_buffer_stack.back();
    dest_buffer_stack.pop_back();
  }

  // Blending (if needed) should always be the last operation, so that it reads
  // and writes in the destination layer and not some temporary buffer.
  if (needs_blending) {
    int retval = DoBlending(srcLayer_spec, dest_buffer_stack.back(),
                            needs_vflip);
    needs_vflip = false;
    if (retval) {
      ALOGE("Got error code %d from DoBlending function", retval);
    }
    // Don't need to assign destination to source in the last one
    dest_buffer_stack.pop_back();
  }

	return HWC2::Error::None;
}

uint8_t* GuestComposer::getRotatingScratchBuffer(std::size_t neededSize, std::uint32_t order) {
	static constexpr const int kNumScratchBufferPieces = 2;

  std::size_t totalNeededSize = neededSize * kNumScratchBufferPieces;
  if (mScratchBuffer.size() < totalNeededSize) {
    mScratchBuffer.resize(totalNeededSize);
  }

  std::size_t bufferIndex = order % kNumScratchBufferPieces;
  std::size_t bufferOffset = bufferIndex * neededSize;
  return &mScratchBuffer[bufferOffset];
}

uint8_t* GuestComposer::getSpecialScratchBuffer(size_t neededSize) {
	if (mSpecialScratchBuffer.size() < neededSize) {
    mSpecialScratchBuffer.resize(neededSize);
  }

  return &mSpecialScratchBuffer[0];
}

}  // namespace android