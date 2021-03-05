/*
 * Copyright (C) 2021 The Android Open Source Project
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

#ifndef ANDROID_HWC_COMPOSER_H
#define ANDROID_HWC_COMPOSER_H

#include <unordered_map>
#include <vector>

#include "ComposerCommon.h"
#include "Display.h"
#include "Layer.h"

namespace android {

class Composer {
 public:
  virtual ~Composer() {}

  struct DisplayConfig {
    int width;
    int height;
    int dpiX;
    int dpiY;
    int refreshRateHz;
  };

  virtual HWC2::Error getDisplays(std::vector<DisplayConfig>* outConfigs) = 0;

  virtual HWC2::Error onDisplayInit(Display* /*display*/) { return HWC2::Error::None; }

  virtual HWC2::Error onDisplayDestroyed(Display* /*display*/) { return HWC2::Error::None; }

  virtual HWC2::Error onDisplayClientTargetSet(Display* /*display*/) { return HWC2::Error::None; }

  // Determines if this composer can compose the given layers and requests
  // changes for layers that can't not be composed.
  virtual HWC2::Error validateLayers(
      Display* display,
      const std::vector<Layer*>& layers,
      std::unordered_map<hwc2_layer_t, HWC2::Composition>* outLayerCompositionChanges) = 0;

  // Performs the actual composition of layers and presents the composed result
  // to the display.
  virtual HWC2::Error presentLayers(
      Display* display,
      const std::vector<Layer*>& layers,
      int32_t* outPresentFence) = 0;
};

}  // namespace android

#endif