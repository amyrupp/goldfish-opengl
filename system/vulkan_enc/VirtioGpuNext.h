// Copyright (C) 2020 The Android Open Source Project
// Copyright (C) 2020 Google Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
#pragma once

#ifndef HOST_BUILD
#include "drm.h"
#endif

#define DRM_VIRTGPU_RESOURCE_CREATE_BLOB 0x0a

#define VIRTGPU_PARAM_RESOURCE_BLOB 3 /* DRM_VIRTGPU_RESOURCE_CREATE_BLOB */
#define VIRTGPU_PARAM_HOST_VISIBLE 4

struct drm_virtgpu_resource_create_blob {
#define VIRTGPU_RES_BLOB_GUEST_MASK   0x000f
#define VIRTGPU_RES_BLOB_GUEST_NONE   0x0000
#define VIRTGPU_RES_BLOB_GUEST_SYSTEM 0x0001

#define VIRTGPU_RES_BLOB_HOST_MASK 0x00f0
#define VIRTGPU_RES_BLOB_HOST_NONE 0x0000
#define VIRTGPU_RES_BLOB_HOST      0x0010

#define VIRTGPU_RES_BLOB_USE_MASK         0x0f00
#define VIRTGPU_RES_BLOB_USE_NONE         0x0000
#define VIRTGPU_RES_BLOB_USE_MAPPABLE     0x0100
#define VIRTGPU_RES_BLOB_USE_SHAREABLE    0x0200
#define VIRTGPU_RES_BLOB_USE_CROSS_DEVICE 0x0400
    uint32_t flags;
    uint32_t bo_handle;
    uint32_t res_handle;
    uint32_t cmd_size;
    uint64_t cmd;
    uint64_t size;
    uint64_t memory_id;
};


#define DRM_IOCTL_VIRTGPU_RESOURCE_CREATE_BLOB              \
        DRM_IOWR(DRM_COMMAND_BASE + DRM_VIRTGPU_RESOURCE_CREATE_BLOB,   \
                        struct drm_virtgpu_resource_create_blob)
