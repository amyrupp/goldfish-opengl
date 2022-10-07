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

#include "DrmPresenter.h"

#include <cros_gralloc_handle.h>
#include <linux/netlink.h>
#include <sys/socket.h>

#include <chrono>
#include <thread>

using ::android::base::guest::AutoReadLock;
using ::android::base::guest::AutoWriteLock;
using ::android::base::guest::ReadWriteLock;

namespace aidl::android::hardware::graphics::composer3::impl {
namespace {

static constexpr const int32_t kUmPerInch = 25400;

uint64_t addressAsUint(int* pointer) {
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pointer));
}

}  // namespace

DrmPresenter::~DrmPresenter() {
  if (mFd > 0) {
    drmDropMaster(mFd.get());
  }
}

HWC3::Error DrmPresenter::init() {
  DEBUG_LOG("%s", __FUNCTION__);

  mFd = ::android::base::unique_fd(open("/dev/dri/card0", O_RDWR | O_CLOEXEC));
  if (mFd < 0) {
    ALOGE("%s: failed to open drm device: %s", __FUNCTION__, strerror(errno));
    return HWC3::Error::NoResources;
  }

  int ret = drmSetClientCap(mFd.get(), DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
  if (ret) {
    ALOGE("%s: failed to set cap universal plane %s\n", __FUNCTION__,
          strerror(errno));
    return HWC3::Error::NoResources;
  }

  ret = drmSetClientCap(mFd.get(), DRM_CLIENT_CAP_ATOMIC, 1);
  if (ret) {
    ALOGE("%s: failed to set cap atomic %s\n", __FUNCTION__, strerror(errno));
    return HWC3::Error::NoResources;
  }

  drmSetMaster(mFd.get());

  if (!drmIsMaster(mFd.get())) {
    ALOGE("%s: failed to get master drm device", __FUNCTION__);
    return HWC3::Error::NoResources;
  }

  {
    AutoWriteLock lock(mStateMutex);
    bool success = loadDrmDisplays();
    if (success) {
      DEBUG_LOG("%s: Successfully initialized DRM backend", __FUNCTION__);
    } else {
      ALOGE("%s: Failed to initialize DRM backend", __FUNCTION__);
      return HWC3::Error::NoResources;
    }
  }

  mDrmEventListener = ::android::sp<DrmEventListener>::make(*this);
  if (mDrmEventListener->init()) {
    DEBUG_LOG("%s: Successfully initialized DRM event listener", __FUNCTION__);
  } else {
    ALOGE("%s: Failed to initialize DRM event listener", __FUNCTION__);
  }
  mDrmEventListener->run("", ANDROID_PRIORITY_URGENT_DISPLAY);

  return HWC3::Error::None;
}

HWC3::Error DrmPresenter::getDisplayConfigs(std::vector<DisplayConfig>* configs) const {
  AutoReadLock lock(mStateMutex);

  configs->clear();

  for (uint32_t i = 0; i < mDisplays.size(); i++) {
    const auto& display = mDisplays[i];

    configs->emplace_back(DisplayConfig{
        .id = i,
        .width = display->getWidth(),
        .height = display->getHeight(),
        .dpiX = 160, //static_cast<uint32_t>(connector.dpiX),
        .dpiY = 160, //static_cast<uint32_t>(connector.dpiY),
        .refreshRateHz = display->getRefreshRateUint(),
    });
  }

  return HWC3::Error::None;
}

HWC3::Error DrmPresenter::registerOnHotplugCallback(const HotplugCallback& cb) {
  mHotplugCallback = cb;
  return HWC3::Error::None;
}

HWC3::Error DrmPresenter::unregisterOnHotplugCallback() {
  mHotplugCallback.reset();
  return HWC3::Error::None;
}

template <typename T>
bool LoadDrmObjectProperties(::android::base::borrowed_fd drmFd,
                             uint32_t objectId,
                             uint32_t objectType,
                             const DrmPropertyMemberMap<T>& objectPropertyMap,
                             T* object) {
  auto drmObjectProperties = drmModeObjectGetProperties(drmFd.get(), objectId, objectType);
  if (!drmObjectProperties) {
    ALOGE("%s: Failed to get object properties for obj:%d",
          __FUNCTION__, objectId);
    return false;
  }

  for (uint32_t i = 0; i < drmObjectProperties->count_props; ++i) {
    const uint32_t propertyId = drmObjectProperties->props[i];

    auto drmObjectProperty = drmModeGetProperty(drmFd.get(), propertyId);
    if (!drmObjectProperty) {
      continue;
    }

    const std::string propertyName = drmObjectProperty->name;
    const uint64_t propertyValue = drmObjectProperties->prop_values[i];

    auto it = objectPropertyMap.find(propertyName);
    if (it != objectPropertyMap.end()) {
      DEBUG_LOG("%s: object:%" PRIu32 " property:%" PRIu32 " (%s) val:%" PRIu64,
                __FUNCTION__, objectId, propertyId, propertyName.c_str(), propertyValue);

      auto objectPointerToMember = it->second;
      object->*objectPointerToMember = DrmProperty(propertyId, propertyValue, propertyName);
    }

    drmModeFreeProperty(drmObjectProperty);

  }

  drmModeFreeObjectProperties(drmObjectProperties);
  return true;
}

std::unique_ptr<DrmPlane> DrmPlane::create(::android::base::borrowed_fd drmFd,
                                           uint32_t planeId) {
  std::unique_ptr<DrmPlane> plane(new DrmPlane(planeId));

  DEBUG_LOG("%s: Loading properties for DRM plane:%" PRIu32, __FUNCTION__, planeId);
  if (!LoadDrmObjectProperties(drmFd, planeId, DRM_MODE_OBJECT_PLANE, GetPropertiesMap(), plane.get())) {
    ALOGE("%s: Failed to load plane properties.", __FUNCTION__);
    return nullptr;
  }

  drmModePlanePtr drmPlane = drmModeGetPlane(drmFd.get(), planeId);
  plane->mPossibleCrtcsMask = drmPlane->possible_crtcs;
  drmModeFreePlane(drmPlane);

  return plane;
}

bool DrmPlane::isPrimary() const {
  return mType.getValue() == DRM_PLANE_TYPE_PRIMARY;
}

bool DrmPlane::isOverlay() const {
  return mType.getValue() == DRM_PLANE_TYPE_OVERLAY;
}

bool DrmPlane::isCompatibleWith(const DrmCrtc& crtc) {
  return ((0x1 << crtc.mIndexInResourcesArray) & mPossibleCrtcsMask);
}

std::unique_ptr<DrmCrtc> DrmCrtc::create(::android::base::borrowed_fd drmFd,
                                         uint32_t crtcId,
                                         uint32_t crtcIndexInResourcesArray) {
  std::unique_ptr<DrmCrtc> crtc(new DrmCrtc(crtcId, crtcIndexInResourcesArray));

  DEBUG_LOG("%s: Loading properties for crtc:%" PRIu32, __FUNCTION__, crtcId);
  if (!LoadDrmObjectProperties(drmFd, crtcId, DRM_MODE_OBJECT_CRTC, GetPropertiesMap(), crtc.get())) {
    ALOGE("%s: Failed to load crtc properties.", __FUNCTION__);
    return nullptr;
  }

  return crtc;
}

std::unique_ptr<DrmMode> DrmMode::create(::android::base::borrowed_fd drmFd,
                                         const drmModeModeInfo& info) {
  uint32_t blobId = 0;

  int ret = drmModeCreatePropertyBlob(drmFd.get(), &info, sizeof(info), &blobId);
  if (ret != 0) {
    ALOGE("%s: Failed to create mode blob: %s.", __FUNCTION__, strerror(errno));
    return nullptr;
  }

  return std::unique_ptr<DrmMode>(new DrmMode(info, blobId));
}

DrmMode::~DrmMode() {
  // TODO: don't leak the blob.
}

std::unique_ptr<DrmConnector> DrmConnector::create(::android::base::borrowed_fd drmFd,
                                                   uint32_t connectorId) {
  std::unique_ptr<DrmConnector> connector(new DrmConnector(connectorId));

  if (!LoadDrmObjectProperties(drmFd, connectorId, DRM_MODE_OBJECT_CONNECTOR, GetPropertiesMap(), connector.get())) {
    ALOGE("%s: Failed to load connector properties.", __FUNCTION__);
    return nullptr;
  }

  if (!connector->update(drmFd)) {
    return nullptr;
  }

  return connector;
}

bool DrmConnector::update(::android::base::borrowed_fd drmFd) {
  DEBUG_LOG("%s: Loading properties for connector:%" PRIu32, __FUNCTION__, mId);

  drmModeConnector* drmConnector = drmModeGetConnector(drmFd.get(), mId);
  if (!drmConnector) {
    ALOGE("%s: Failed to load connector.", __FUNCTION__);
    return false;
  }

  mStatus = drmConnector->connection;

  mModes.clear();
  for (uint32_t i = 0; i < drmConnector->count_modes; i++) {
    auto mode = DrmMode::create(drmFd, drmConnector->modes[i]);
    if (!mode) {
      ALOGE("%s: Failed to create mode for connector.", __FUNCTION__);
      return false;
    }

    mModes.push_back(std::move(mode));
  }

  mWidthMillimeters = drmConnector->mmWidth;
  mHeightMillimeters = drmConnector->mmHeight;

  drmModeFreeConnector(drmConnector);

  return true;
}

uint32_t DrmConnector::getWidth() const {
  if (mModes.empty()) {
    return 0;
  }
  return mModes[0]->hdisplay;
}

uint32_t DrmConnector::getHeight() const {
  if (mModes.empty()) {
    return 0;
  }
  return mModes[0]->vdisplay;
}

int32_t DrmConnector::getDpiX() const {
  if (mModes.empty()) {
    return -1;
  }

  const auto& mode = mModes[0];
  if (mWidthMillimeters) {
    return (mode->hdisplay * kUmPerInch) / mWidthMillimeters;
  }

  return -1;
}

int32_t DrmConnector::getDpiY() const {
  if (mModes.empty()) {
    return -1;
  }

  const auto& mode = mModes[0];
  if (mHeightMillimeters) {
    return (mode->hdisplay * kUmPerInch) / mHeightMillimeters;
  }

  return -1;
}

float DrmConnector::getRefreshRate() const {
  if (!mModes.empty()) {
    const auto& mode = mModes[0];
    return 1000.0f * mode->clock / ((float)mode->vtotal * (float)mode->htotal);
  }

  return -1.0f;
}

bool DrmPresenter::loadDrmDisplays() {
  DEBUG_LOG("%s", __FUNCTION__);

  std::vector<std::unique_ptr<DrmCrtc>> crtcs;
  std::vector<std::unique_ptr<DrmConnector>> connectors;
  std::vector<std::unique_ptr<DrmPlane>> planes;

  drmModePlaneResPtr drmPlaneResources = drmModeGetPlaneResources(mFd.get());
  for (uint32_t i = 0; i < drmPlaneResources->count_planes; ++i) {
    const uint32_t planeId = drmPlaneResources->planes[i];

    auto crtc = DrmPlane::create(mFd, planeId);
    if (!crtc) {
      ALOGE("%s: Failed to create DRM CRTC.", __FUNCTION__);
      return false;
    }

    planes.emplace_back(std::move(crtc));
  }
  drmModeFreePlaneResources(drmPlaneResources);

  drmModeRes* drmResources = drmModeGetResources(mFd.get());
  for (uint32_t crtcIndex = 0; crtcIndex < drmResources->count_crtcs; crtcIndex++) {
    const uint32_t crtcId = drmResources->crtcs[crtcIndex];

    auto crtc = DrmCrtc::create(mFd, crtcId, crtcIndex);
    if (!crtc) {
      ALOGE("%s: Failed to create DRM CRTC.", __FUNCTION__);
      return false;
    }

    crtcs.emplace_back(std::move(crtc));
  }

  for (uint32_t i = 0; i < drmResources->count_connectors; ++i) {
    const uint32_t connectorId = drmResources->connectors[i];

    auto connector = DrmConnector::create(mFd, connectorId);
    if (!connector) {
      ALOGE("%s: Failed to create DRM CRTC.", __FUNCTION__);
      return false;
    }

    connectors.emplace_back(std::move(connector));
  }

  drmModeFreeResources(drmResources);

  if (crtcs.size() != connectors.size()) {
    ALOGE("%s: Failed assumption mCrtcs.size():%zu equals mConnectors.size():%zu",
          __FUNCTION__, crtcs.size(), connectors.size());
    return false;
  }

  for (uint32_t i = 0; i < crtcs.size(); i++) {
    std::unique_ptr<DrmCrtc> crtc = std::move(crtcs[i]);
    std::unique_ptr<DrmConnector> connector = std::move(connectors[i]);

    auto planeIt = std::find_if(planes.begin(),
                                planes.end(),
                                [&](const std::unique_ptr<DrmPlane>& plane) {
                                  if (!plane->isOverlay() && !plane->isPrimary()) {
                                    return false;
                                  }
                                  return plane->isCompatibleWith(*crtc);
                                });
    if (planeIt == planes.end()) {
      ALOGE("%s: Failed to find plane for display:%" PRIu32, __FUNCTION__, i);
      return false;
    }

    std::unique_ptr<DrmPlane> plane = std::move(*planeIt);
    planes.erase(planeIt);

    auto display = DrmDisplay::create(i,
                                      mFd,
                                      std::move(crtc),
                                      std::move(connector),
                                      std::move(plane));
    if (!display) {
      return false;
    }
    mDisplays.push_back(std::move(display));
  }

  return true;
}

std::tuple<HWC3::Error, std::shared_ptr<DrmBuffer>> DrmPresenter::create(
    const native_handle_t* handle) {
  cros_gralloc_handle* crosHandle = (cros_gralloc_handle*)handle;
  if (crosHandle == nullptr) {
    ALOGE("%s: invalid cros_gralloc_handle", __FUNCTION__);
    return std::make_tuple(HWC3::Error::NoResources, nullptr);
  }

  DrmPrimeBufferHandle primeHandle = 0;
  int ret = drmPrimeFDToHandle(mFd.get(), crosHandle->fds[0], &primeHandle);
  if (ret) {
    ALOGE("%s: drmPrimeFDToHandle failed: %s (errno %d)", __FUNCTION__,
          strerror(errno), errno);
    return std::make_tuple(HWC3::Error::NoResources, nullptr);
  }

  auto buffer = std::shared_ptr<DrmBuffer>(new DrmBuffer(*this));
  buffer->mWidth = crosHandle->width;
  buffer->mHeight = crosHandle->height;
  buffer->mDrmFormat = crosHandle->format;
  buffer->mPlaneFds[0] = crosHandle->fds[0];
  buffer->mPlaneHandles[0] = primeHandle;
  buffer->mPlanePitches[0] = crosHandle->strides[0];
  buffer->mPlaneOffsets[0] = crosHandle->offsets[0];

  uint32_t framebuffer = 0;
  ret = drmModeAddFB2(mFd.get(),
                      buffer->mWidth,
                      buffer->mHeight,
                      buffer->mDrmFormat,
                      buffer->mPlaneHandles,
                      buffer->mPlanePitches,
                      buffer->mPlaneOffsets,
                      &framebuffer,
                      0);
  if (ret) {
    ALOGE("%s: drmModeAddFB2 failed: %s (errno %d)", __FUNCTION__,
          strerror(errno), errno);
    return std::make_tuple(HWC3::Error::NoResources, nullptr);
  }
  DEBUG_LOG("%s: created framebuffer:%" PRIu32, __FUNCTION__, framebuffer);
  buffer->mDrmFramebuffer = framebuffer;

  return std::make_tuple(HWC3::Error::None,
                         std::shared_ptr<DrmBuffer>(buffer));
}

HWC3::Error DrmPresenter::destroyDrmFramebuffer(DrmBuffer* buffer) {
  if (buffer->mDrmFramebuffer) {
    uint32_t framebuffer = *buffer->mDrmFramebuffer;
    if (drmModeRmFB(mFd.get(), framebuffer)) {
      ALOGE("%s: drmModeRmFB failed: %s (errno %d)", __FUNCTION__,
            strerror(errno), errno);
      return HWC3::Error::NoResources;
    }
    DEBUG_LOG("%s: destroyed framebuffer:%" PRIu32, __FUNCTION__, framebuffer);
    buffer->mDrmFramebuffer.reset();
  }
  if (buffer->mPlaneHandles[0]) {
    struct drm_gem_close gem_close = {};
    gem_close.handle = buffer->mPlaneHandles[0];
    if (drmIoctl(mFd.get(), DRM_IOCTL_GEM_CLOSE, &gem_close)) {
      ALOGE("%s: DRM_IOCTL_GEM_CLOSE failed: %s (errno %d)", __FUNCTION__,
            strerror(errno), errno);
      return HWC3::Error::NoResources;
    }
  }

  return HWC3::Error::None;
}

bool DrmDisplay::onConnect(::android::base::borrowed_fd drmFd) {
  DEBUG_LOG("%s: display:%" PRIu32, __FUNCTION__, mId);

  auto request = DrmAtomicRequest::create();
  if (!request) {
    ALOGE("%s: display:%" PRIu32 " failed to create atomic request.", __FUNCTION__, mId);
    return false;
  }

  bool okay = true;
  okay &= request->Set(mConnector->getId(),
                       mConnector->getCrtcProperty(),
                       mCrtc->getId());
  okay &= request->Set(mCrtc->getId(),
                       mCrtc->getActiveProperty(),
                       1);
  okay &= request->Set(mCrtc->getId(),
                       mCrtc->getModeProperty(),
                       mConnector->getDefaultMode()->getBlobId());

  okay &= request->Commit(drmFd);
  if (!okay) {
    ALOGE("%s: display:%" PRIu32 " failed to set mode.", __FUNCTION__, mId);
    return false;
  }

  return true;
}

bool DrmDisplay::onDisconnect(::android::base::borrowed_fd drmFd) {
  DEBUG_LOG("%s: display:%" PRIu32, __FUNCTION__, mId);

  auto request = DrmAtomicRequest::create();
  if (!request) {
    ALOGE("%s: display:%" PRIu32 " failed to create atomic request.", __FUNCTION__, mId);
    return false;
  }

  bool okay = true;
  okay &= request->Set(mPlane->getId(),
                       mPlane->getCrtcProperty(),
                       0);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getFbProperty(),
                       0);

  okay &= request->Commit(drmFd);
  if (!okay) {
    ALOGE("%s: display:%" PRIu32 " failed to set mode", __FUNCTION__, mId);
  }

  mPreviousBuffer.reset();

  return okay;
}

DrmHotplugChange DrmDisplay::checkAndHandleHotplug(::android::base::borrowed_fd drmFd) {
  DEBUG_LOG("%s: display:%" PRIu32, __FUNCTION__, mId);

  const bool oldConnected = mConnector->isConnected();
  mConnector->update(drmFd);
  const bool newConnected = mConnector->isConnected();

  if (oldConnected == newConnected) {
    return DrmHotplugChange::kNoChange;
  }

  if (newConnected) {
    ALOGI("%s: display:%" PRIu32 " was connected.", __FUNCTION__, mId);
    if (!onConnect(drmFd)) {
      ALOGE("%s: display:%" PRIu32 " failed to connect.", __FUNCTION__, mId);
    }
    return DrmHotplugChange::kConnected;
  } else {
    ALOGI("%s: display:%" PRIu32 " was disconnected.", __FUNCTION__, mId);
    if (!onDisconnect(drmFd)) {
      ALOGE("%s: display:%" PRIu32 " failed to disconnect.", __FUNCTION__, mId);
    }
    return DrmHotplugChange::kDisconnected;
  }
}

bool DrmPresenter::handleHotplug() {
  AutoWriteLock lock(mStateMutex);

  for (auto& display : mDisplays) {
    auto change = display->checkAndHandleHotplug(mFd);
    if (change == DrmHotplugChange::kNoChange) {
      continue;
    }

    if (mHotplugCallback) {
      const bool connected = (change == DrmHotplugChange::kConnected);
      (*mHotplugCallback)(connected,                      //
                          display->getId(),               //
                          display->getWidth(),            //
                          display->getHeight(),           //
                          display->getDpiX(),             //
                          display->getDpiY(),             //
                          display->getRefreshRateUint());
    }

  }

  return true;
}

std::unique_ptr<DrmAtomicRequest> DrmAtomicRequest::create() {
  drmModeAtomicReqPtr request = drmModeAtomicAlloc();
  if (!request) {
    return nullptr;
  }

  return std::unique_ptr<DrmAtomicRequest>(new DrmAtomicRequest(request));
}

DrmAtomicRequest::~DrmAtomicRequest() {
  if (mRequest) {
    drmModeAtomicFree(mRequest);
  }
}

bool DrmAtomicRequest::Set(uint32_t objectId, const DrmProperty& prop, uint64_t value) {
  int ret = drmModeAtomicAddProperty(mRequest, objectId, prop.getId(), value);
  if (ret < 0) {
    ALOGE("%s: failed to set atomic request property %s to %" PRIu64 ": %s",
          __FUNCTION__, prop.getName().c_str(), value, strerror(errno));
    return false;
  }
  return true;
}

bool DrmAtomicRequest::Commit(::android::base::borrowed_fd drmFd) {
  constexpr const uint32_t kCommitFlags = DRM_MODE_ATOMIC_ALLOW_MODESET;

  int ret = drmModeAtomicCommit(drmFd.get(), mRequest, kCommitFlags, 0);
  if (ret) {
    ALOGE("%s:%d: atomic commit failed: %s\n", __FUNCTION__, __LINE__,
          strerror(errno));
    return false;
  }

  return true;
}

std::unique_ptr<DrmDisplay> DrmDisplay::create(uint32_t id,
                                               ::android::base::borrowed_fd drmFd,
                                               std::unique_ptr<DrmCrtc> crtc,
                                               std::unique_ptr<DrmConnector> connector,
                                               std::unique_ptr<DrmPlane> plane) {
  if (!crtc) {
    ALOGE("%s: invalid crtc.", __FUNCTION__);
    return nullptr;
  }
  if (!connector) {
    ALOGE("%s: invalid connector.", __FUNCTION__);
    return nullptr;
  }
  if (!plane) {
    ALOGE("%s: invalid plane.", __FUNCTION__);
    return nullptr;
  }

  if (connector->isConnected()) {
    auto request = DrmAtomicRequest::create();
    if (!request) {
      ALOGE("%s: failed to create atomic request.", __FUNCTION__);
      return nullptr;
    }

    bool okay = true;
    okay &= request->Set(connector->getId(),
                         connector->getCrtcProperty(),
                         crtc->getId());
    okay &= request->Set(crtc->getId(),
                         crtc->getActiveProperty(),
                         1);
    okay &= request->Set(crtc->getId(),
                         crtc->getModeProperty(),
                         connector->getDefaultMode()->getBlobId());
    okay &= request->Commit(drmFd);
    if (!okay) {
      ALOGE("%s: failed to set display mode.", __FUNCTION__);
      return nullptr;
    }
  }

  return std::unique_ptr<DrmDisplay>(
    new DrmDisplay(id,
                   std::move(crtc),
                   std::move(connector),
                   std::move(plane)));
}

std::tuple<HWC3::Error, ::android::base::unique_fd> DrmDisplay::flush(
      ::android::base::borrowed_fd drmFd,
      ::android::base::borrowed_fd inSyncFd,
      const std::shared_ptr<DrmBuffer>& buffer) {
  std::unique_ptr<DrmAtomicRequest> request = DrmAtomicRequest::create();
  if (!request) {
    ALOGE("%s: failed to create atomic request.", __FUNCTION__);
    return std::make_tuple(HWC3::Error::NoResources, ::android::base::unique_fd());
  }

  int flushFenceFd = -1;

  bool okay = true;
  okay &= request->Set(mCrtc->getId(),
                       mCrtc->getOutFenceProperty(),
                       addressAsUint(&flushFenceFd));
  okay &= request->Set(mPlane->getId(),
                       mPlane->getCrtcProperty(),
                       mCrtc->getId());
  okay &= request->Set(mPlane->getId(),
                       mPlane->getInFenceProperty(),
                       inSyncFd.get());
  okay &= request->Set(mPlane->getId(),
                       mPlane->getFbProperty(),
                       *buffer->mDrmFramebuffer);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getCrtcXProperty(),
                       0);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getCrtcYProperty(),
                       0);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getCrtcWProperty(),
                       buffer->mWidth);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getCrtcHProperty(),
                       buffer->mHeight);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getSrcXProperty(),
                       0);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getSrcYProperty(),
                       0);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getSrcWProperty(),
                       buffer->mWidth << 16);
  okay &= request->Set(mPlane->getId(),
                       mPlane->getSrcHProperty(),
                       buffer->mHeight << 16);

  okay &= request->Commit(drmFd);
  if (!okay) {
    ALOGE("%s: failed to flush to display.", __FUNCTION__);
    return std::make_tuple(HWC3::Error::NoResources, ::android::base::unique_fd());
  }

  mPreviousBuffer = buffer;

  DEBUG_LOG("%s: submitted atomic update, flush fence:%d\n", __FUNCTION__, flushFenceFd);
  return std::make_tuple(HWC3::Error::None, ::android::base::unique_fd(flushFenceFd));
}

std::tuple<HWC3::Error, ::android::base::unique_fd>
DrmPresenter::flushToDisplay(int displayId,
                             const std::shared_ptr<DrmBuffer>& buffer,
                             ::android::base::borrowed_fd inSyncFd) {
  ATRACE_CALL();

  if (!buffer->mDrmFramebuffer) {
    ALOGE("%s: failed, no framebuffer created.", __FUNCTION__);
    return std::make_tuple(HWC3::Error::NoResources,
                           ::android::base::unique_fd());
  }

  AutoReadLock lock(mStateMutex);
  return mDisplays[displayId]->flush(mFd, inSyncFd, buffer);
}

std::optional<std::vector<uint8_t>> DrmDisplay::getEdid(::android::base::borrowed_fd drmFd) const {
  DEBUG_LOG("%s: display:%" PRIu32, __FUNCTION__, mId);

  if (!mConnector) {
    ALOGE("%s: display:%" PRIu32 " is missing connector.", __FUNCTION__, mId);
    return std::nullopt;
  }

  const DrmProperty& edidProp = mConnector->getEdidProperty();
  if (edidProp.getId() == -1) {
    ALOGW("%s: display:%" PRIu32 " does not have EDID.", __FUNCTION__, mId);
    return std::nullopt;
  }

  const uint64_t edidBlobId = edidProp.getValue();

  auto blob = drmModeGetPropertyBlob(drmFd.get(), edidBlobId);
  if (!blob) {
    ALOGE("%s: display:%" PRIu32 " failed to read EDID blob (%" PRIu64 "): %s",
          __FUNCTION__, mId, edidBlobId, strerror(errno));
    return std::nullopt;
  }

  std::vector<uint8_t> edid;
  uint8_t* start = static_cast<uint8_t*>(blob->data);
  edid.insert(edid.begin(), start, start + blob->length);

  drmModeFreePropertyBlob(blob);

  return edid;
}

std::optional<std::vector<uint8_t>> DrmPresenter::getEdid(uint32_t displayId) {
  AutoReadLock lock(mStateMutex);

  if (displayId >= mDisplays.size()) {
    DEBUG_LOG("%s: invalid display:%" PRIu32, __FUNCTION__, displayId);
    return std::nullopt;
  }

  return mDisplays[displayId]->getEdid(mFd);
}

DrmBuffer::DrmBuffer(DrmPresenter& DrmPresenter)
    : mDrmPresenter(DrmPresenter) {}

DrmBuffer::~DrmBuffer() { mDrmPresenter.destroyDrmFramebuffer(this); }

DrmPresenter::DrmEventListener::DrmEventListener(DrmPresenter& presenter)
    : mPresenter(presenter) {}

DrmPresenter::DrmEventListener::~DrmEventListener() {}

bool DrmPresenter::DrmEventListener::init() {
  mEventFd = ::android::base::unique_fd(
      socket(PF_NETLINK, SOCK_DGRAM, NETLINK_KOBJECT_UEVENT));
  if (!mEventFd.ok()) {
    ALOGE("Failed to open uevent socket: %s", strerror(errno));
    return false;
  }
  struct sockaddr_nl addr;
  memset(&addr, 0, sizeof(addr));
  addr.nl_family = AF_NETLINK;
  addr.nl_pid = 0;
  addr.nl_groups = 0xFFFFFFFF;

  int ret = bind(mEventFd, (struct sockaddr*)&addr, sizeof(addr));
  if (ret) {
    ALOGE("Failed to bind uevent socket: %s", strerror(errno));
    return false;
  }

  FD_ZERO(&mMonitoredFds);
  FD_SET(mPresenter.mFd.get(), &mMonitoredFds);
  FD_SET(mEventFd.get(), &mMonitoredFds);
  mMaxFd = std::max(mPresenter.mFd.get(), mEventFd.get());

  return true;
}

bool DrmPresenter::DrmEventListener::threadLoop() {
  int ret;
  do {
    ret = select(mMaxFd + 1, &mMonitoredFds, NULL, NULL, NULL);
  } while (ret == -1 && errno == EINTR);

  if (FD_ISSET(mEventFd.get(), &mMonitoredFds)) {
    eventThreadLoop();
  }
  return true;
}

void DrmPresenter::DrmEventListener::eventThreadLoop() {
  char buffer[1024];
  int ret;

  struct timespec ts;
  uint64_t timestamp = 0;
  ret = clock_gettime(CLOCK_MONOTONIC, &ts);
  if (!ret) {
    timestamp = ts.tv_sec * 1000 * 1000 * 1000 + ts.tv_nsec;
  } else {
    ALOGE("Failed to get monotonic clock on hotplug %d", ret);
  }

  while (true) {
    ret = read(mEventFd.get(), &buffer, sizeof(buffer));
    if (ret == 0) {
      return;
    } else if (ret < 0) {
      ALOGE("Got error reading uevent %d", ret);
      return;
    }

    bool drmEvent = false, hotplugEvent = false;
    for (int i = 0; i < ret;) {
      char* event = buffer + i;
      if (strcmp(event, "DEVTYPE=drm_minor")) {
        drmEvent = true;
      } else if (strcmp(event, "HOTPLUG=1")) {
        hotplugEvent = true;
      }

      i += strlen(event) + 1;
    }

    if (drmEvent && hotplugEvent) {
      ALOGD("DrmEventListener detected hotplug event %" PRIu64, timestamp);
      mPresenter.handleHotplug();
    }
  }
}

}  // namespace aidl::android::hardware::graphics::composer3::impl
