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

#ifndef ANDROID_HWC_DRMPRESENTER_H
#define ANDROID_HWC_DRMPRESENTER_H

#include <android-base/unique_fd.h>
#include <cutils/native_handle.h>
#include <utils/Thread.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include <map>
#include <memory>
#include <tuple>
#include <vector>

#include "Common.h"
#include "LruCache.h"
#include "android/base/synchronization/AndroidLock.h"

namespace aidl::android::hardware::graphics::composer3::impl {

class DrmBuffer;
class DrmDisplay;
class DrmPresenter;

// A RAII object that will clear a drm framebuffer upon destruction.
class DrmBuffer {
 public:
  ~DrmBuffer();

  DrmBuffer(const DrmBuffer&) = delete;
  DrmBuffer& operator=(const DrmBuffer&) = delete;

  DrmBuffer(DrmBuffer&&) = delete;
  DrmBuffer& operator=(DrmBuffer&&) = delete;

 private:
  friend class DrmDisplay;
  friend class DrmPresenter;
  DrmBuffer(DrmPresenter& drmPresenter);

  DrmPresenter& mDrmPresenter;

  uint32_t mWidth = 0;
  uint32_t mHeight = 0;
  uint32_t mDrmFormat = 0;
  uint32_t mPlaneFds[4] = {0, 0, 0, 0};
  uint32_t mPlaneHandles[4] = {0, 0, 0, 0};
  uint32_t mPlanePitches[4] = {0, 0, 0, 0};
  uint32_t mPlaneOffsets[4] = {0, 0, 0, 0};
  std::optional<uint32_t> mDrmFramebuffer;
};

class DrmProperty {
  public:
    DrmProperty() {}
    DrmProperty(uint32_t id, uint64_t value, std::string name)
      : mId(id), mValue(value), mName(name) {}

    ~DrmProperty() {}

    uint32_t getId() const { return mId; }

    uint64_t getValue() const { return mValue; }

    const std::string& getName() const { return mName; }

  private:
    uint32_t mId = -1;
    uint64_t mValue = -1;
    std::string mName;
};

template <typename T>
using DrmPropertyMember = DrmProperty T::*;

template <typename T>
using DrmPropertyMemberMap = std::unordered_map<std::string, DrmPropertyMember<T>>;

class DrmCrtc {
  public:
    static std::unique_ptr<DrmCrtc> create(::android::base::borrowed_fd drmFd,
                                           uint32_t crtcId,
                                           uint32_t crtcIndexInResourcesArray);

    ~DrmCrtc() {}

    uint32_t getId() const { return mId; }

    const DrmProperty& getActiveProperty() const { return mActive; }
    const DrmProperty& getModeProperty() const { return mMode; }
    const DrmProperty& getOutFenceProperty() const { return mOutFence; }

  private:
    friend class DrmPlane;

    DrmCrtc(uint32_t id, uint32_t index)
      : mId(id), mIndexInResourcesArray(index) {}

    const uint32_t mId = -1;
    const uint32_t mIndexInResourcesArray = -1;

    DrmProperty mActive;
    DrmProperty mMode;
    DrmProperty mOutFence;

    static const auto& GetPropertiesMap() {
      static const auto* sMap = []() {
        return new DrmPropertyMemberMap<DrmCrtc>{
          {"ACTIVE", &DrmCrtc::mActive },
          {"MODE_ID", &DrmCrtc::mMode },
          {"OUT_FENCE_PTR", &DrmCrtc::mOutFence },
        };
      }();
      return *sMap;
    }
};

class DrmPlane {
  public:
    static std::unique_ptr<DrmPlane> create(::android::base::borrowed_fd drmFd,
                                            uint32_t planeId);
    ~DrmPlane() {};

    uint32_t getId() const { return mId; }

    bool isPrimary() const;
    bool isOverlay() const;

    bool isCompatibleWith(const DrmCrtc& crtc);

    const DrmProperty& getCrtcProperty() const { return mCrtc; }
    const DrmProperty& getInFenceProperty() const { return mInFenceFd; }
    const DrmProperty& getFbProperty() const { return mFb; }
    const DrmProperty& getCrtcXProperty() const { return mCrtcX; }
    const DrmProperty& getCrtcYProperty() const { return mCrtcY; }
    const DrmProperty& getCrtcWProperty() const { return mCrtcW; }
    const DrmProperty& getCrtcHProperty() const { return mCrtcH; }
    const DrmProperty& getSrcXProperty() const { return mSrcX; }
    const DrmProperty& getSrcYProperty() const { return mSrcY; }
    const DrmProperty& getSrcWProperty() const { return mSrcW; }
    const DrmProperty& getSrcHProperty() const { return mSrcH; }

  private:
    DrmPlane(uint32_t id) : mId(id) {};

    const uint32_t mId;

    uint32_t mPossibleCrtcsMask = 0;

    DrmProperty mCrtc;
    DrmProperty mInFenceFd;
    DrmProperty mFb;
    DrmProperty mCrtcX;
    DrmProperty mCrtcY;
    DrmProperty mCrtcW;
    DrmProperty mCrtcH;
    DrmProperty mSrcX;
    DrmProperty mSrcY;
    DrmProperty mSrcW;
    DrmProperty mSrcH;
    DrmProperty mType;

    static const auto& GetPropertiesMap() {
      static const auto* sMap = []() {
        return new DrmPropertyMemberMap<DrmPlane>{
          {"CRTC_ID", &DrmPlane::mCrtc },
          {"CRTC_X", &DrmPlane::mCrtcX },
          {"CRTC_Y", &DrmPlane::mCrtcY },
          {"CRTC_W", &DrmPlane::mCrtcW },
          {"CRTC_H", &DrmPlane::mCrtcH },
          {"FB_ID", &DrmPlane::mFb },
          {"IN_FENCE_FD", &DrmPlane::mInFenceFd },
          {"SRC_X", &DrmPlane::mSrcX },
          {"SRC_Y", &DrmPlane::mSrcY },
          {"SRC_W", &DrmPlane::mSrcW },
          {"SRC_H", &DrmPlane::mSrcH },
          {"type", &DrmPlane::mType },
        };
      }();
      return *sMap;
    }
};

class DrmMode {
  public:
    static std::unique_ptr<DrmMode> create(::android::base::borrowed_fd drmFd,
                                           const drmModeModeInfo& info);

    ~DrmMode();

    const uint32_t clock;
    const uint16_t hdisplay;
    const uint16_t hsync_start;
    const uint16_t hsync_end;
    const uint16_t htotal;
    const uint16_t hskew;
    const uint16_t vdisplay;
    const uint16_t vsync_start;
    const uint16_t vsync_end;
    const uint16_t vtotal;
    const uint16_t vscan;
    const uint32_t vrefresh;
    const uint32_t flags;
    const uint32_t type;
    const std::string name;

    uint32_t getBlobId() const { return mBlobId; }

  private:
    DrmMode(const drmModeModeInfo& info, uint32_t blobId)
      : clock(info.clock),
        hdisplay(info.hdisplay),
        hsync_start(info.hsync_start),
        hsync_end(info.hsync_end),
        htotal(info.htotal),
        hskew(info.hskew),
        vdisplay(info.vdisplay),
        vsync_start(info.vsync_start),
        vsync_end(info.vsync_end),
        vtotal(info.vtotal),
        vscan(info.vscan),
        vrefresh(info.vrefresh),
        flags(info.flags),
        type(info.type),
        name(info.name),
        mBlobId(blobId) {}

    const uint32_t mBlobId;
};

enum class DrmHotplugChange {
  kNoChange,
  kConnected,
  kDisconnected,
};

// A "cable" to the display (HDMI, DisplayPort, etc).
class DrmConnector {
  public:
    static std::unique_ptr<DrmConnector> create(::android::base::borrowed_fd drmFd,
                                                uint32_t connectorId);
    ~DrmConnector() {};

    uint32_t getId() const { return mId; }
    uint32_t getWidth() const;
    uint32_t getHeight() const;
    int32_t getDpiX() const;
    int32_t getDpiY() const;
    float getRefreshRate() const;
    uint32_t getRefreshRateUint() const {
      return (uint32_t)(getRefreshRate() + 0.5f);
    }

    bool isConnected() const { return mStatus == DRM_MODE_CONNECTED; }

    const DrmProperty& getCrtcProperty() const { return mCrtc; }
    const DrmProperty& getEdidProperty() const { return mEdid; }
    const DrmMode* getDefaultMode() const { return mModes[0].get(); }

    bool update(::android::base::borrowed_fd drmFd);

  private:
    DrmConnector(uint32_t id) : mId(id) {}

    const uint32_t mId;

    drmModeConnection mStatus = DRM_MODE_UNKNOWNCONNECTION;
    uint32_t mWidthMillimeters = -1;
    uint32_t mHeightMillimeters = -1;
    std::vector<std::unique_ptr<DrmMode>> mModes;

    DrmProperty mCrtc;
    DrmProperty mEdid;

    static const auto& GetPropertiesMap() {
      static const auto* sMap = []() {
        return new DrmPropertyMemberMap<DrmConnector>{
          {"CRTC_ID", &DrmConnector::mCrtc },
          {"EDID", &DrmConnector::mEdid },
        };
      }();
      return *sMap;
    }
};

class DrmDisplay {
  public:
    static std::unique_ptr<DrmDisplay> create(uint32_t id,
                                              ::android::base::borrowed_fd drmFd,
                                              std::unique_ptr<DrmCrtc> crtc,
                                              std::unique_ptr<DrmConnector> connector,
                                              std::unique_ptr<DrmPlane> plane);

    uint32_t getId() const { return mId; }
    uint32_t getWidth() const { return mConnector->getWidth(); }
    uint32_t getHeight() const { return mConnector->getHeight(); }
    uint32_t getDpiX() const { return mConnector->getDpiX(); }
    uint32_t getDpiY() const { return mConnector->getDpiY(); }
    uint32_t getRefreshRateUint() const { return mConnector->getRefreshRateUint(); }

    std::optional<std::vector<uint8_t>> getEdid(::android::base::borrowed_fd drmFd) const;

    std::tuple<HWC3::Error, ::android::base::unique_fd> flush(
      ::android::base::borrowed_fd drmFd,
      ::android::base::borrowed_fd inWaitSyncFd,
      const std::shared_ptr<DrmBuffer>& buffer);

    DrmHotplugChange checkAndHandleHotplug(::android::base::borrowed_fd drmFd);

  private:
    DrmDisplay(uint32_t id,
               std::unique_ptr<DrmCrtc> crtc,
               std::unique_ptr<DrmConnector> connector,
               std::unique_ptr<DrmPlane> plane)
      : mId(id),
        mCrtc(std::move(crtc)),
        mConnector(std::move(connector)),
        mPlane(std::move(plane)) {}

    bool onConnect(::android::base::borrowed_fd drmFd);
    bool onDisconnect(::android::base::borrowed_fd drmFd);

    const uint32_t mId;
    std::unique_ptr<DrmCrtc> mCrtc;
    std::unique_ptr<DrmConnector> mConnector;
    std::unique_ptr<DrmPlane> mPlane;

    // The last presented buffer / DRM framebuffer is cached until
    // the next present to avoid toggling the display on and off.
    std::shared_ptr<DrmBuffer> mPreviousBuffer;
};

class DrmAtomicRequest {
  public:
    static std::unique_ptr<DrmAtomicRequest> create();

    ~DrmAtomicRequest();

    bool Set(uint32_t objectId, const DrmProperty& prop, uint64_t value);

    bool Commit(::android::base::borrowed_fd drmFd);

  private:
    DrmAtomicRequest(drmModeAtomicReqPtr request)
      : mRequest(request) {}

    drmModeAtomicReqPtr mRequest;
};

class DrmPresenter {
 public:
  DrmPresenter() = default;
  ~DrmPresenter();

  DrmPresenter(const DrmPresenter&) = delete;
  DrmPresenter& operator=(const DrmPresenter&) = delete;

  DrmPresenter(DrmPresenter&&) = delete;
  DrmPresenter& operator=(DrmPresenter&&) = delete;

  HWC3::Error init();

  struct DisplayConfig {
    uint32_t id;
    uint32_t width;
    uint32_t height;
    uint32_t dpiX;
    uint32_t dpiY;
    uint32_t refreshRateHz;
  };

  HWC3::Error getDisplayConfigs(std::vector<DisplayConfig>* configs) const;

  using HotplugCallback = std::function<void(bool /*connected*/,   //
                                             uint32_t /*id*/,      //
                                             uint32_t /*width*/,   //
                                             uint32_t /*height*/,  //
                                             uint32_t /*dpiX*/,    //
                                             uint32_t /*dpiY*/,    //
                                             uint32_t /*refreshRate*/)>;

  HWC3::Error registerOnHotplugCallback(const HotplugCallback& cb);
  HWC3::Error unregisterOnHotplugCallback();

  uint32_t refreshRate() const { return mDisplays[0]->getRefreshRateUint(); }

  std::tuple<HWC3::Error, std::shared_ptr<DrmBuffer>> create(
      const native_handle_t* handle);

  std::tuple<HWC3::Error, ::android::base::unique_fd> flushToDisplay(
      int display, const std::shared_ptr<DrmBuffer>& buffer,
      ::android::base::borrowed_fd inWaitSyncFd);

  std::optional<std::vector<uint8_t>> getEdid(uint32_t id);

 private:
  // TODO: make this cache per display when enabling hotplug support.
  using DrmPrimeBufferHandle = uint32_t;
  using DrmBufferCache = LruCache<DrmPrimeBufferHandle, std::shared_ptr<DrmBuffer>>;
  std::unique_ptr<DrmBufferCache> mBufferCache;

  // Grant visibility to destroyDrmFramebuffer to DrmBuffer.
  friend class DrmBuffer;
  HWC3::Error destroyDrmFramebuffer(DrmBuffer* buffer);

  // Grant visibility for handleHotplug to DrmEventListener.
  bool handleHotplug();

  bool loadDrmDisplays();

  // Drm device.
  ::android::base::unique_fd mFd;

  std::vector<std::unique_ptr<DrmDisplay>> mDisplays;

  std::optional<HotplugCallback> mHotplugCallback;

  // Protects access to the below drm structs.
  mutable ::android::base::guest::ReadWriteLock mStateMutex;

  class DrmEventListener : public ::android::Thread {
   public:
    DrmEventListener(DrmPresenter& presenter);
    virtual ~DrmEventListener();

    bool init();

   private:
    bool threadLoop() final;
    void eventThreadLoop();

    DrmPresenter& mPresenter;
    ::android::base::unique_fd mEventFd;
    int mMaxFd;
    fd_set mMonitoredFds;
  };
  ::android::sp<DrmEventListener> mDrmEventListener;
};

}  // namespace aidl::android::hardware::graphics::composer3::impl

#endif
