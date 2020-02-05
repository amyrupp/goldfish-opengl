// Copyright (C) 2018 The Android Open Source Project
// Copyright (C) 2018 Google Inc.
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

#include <vulkan/vulkan.h>

#ifndef HOST_BUILD
#include "drm.h"
#endif

#define VIRTUAL_HOST_VISIBLE_HEAP_SIZE 512ULL * (1048576ULL)

struct EmulatorFeatureInfo;

#define DRM_VIRTGPU_RESOURCE_CREATE_V2 0x0a

struct drm_virtgpu_resource_create_v2 {
#define VIRTGPU_RESOURCE_TYPE_MASK       0x0000f
#define VIRTGPU_RESOURCE_TYPE_DEFAULT_V1 0x00001
#define VIRTGPU_RESOURCE_TYPE_DEFAULT_V2 0x00002
#define VIRTGPU_RESOURCE_TYPE_HOST       0x00003
#define VIRTGPU_RESOURCE_TYPE_GUEST      0x00004
/*
 * Error cases:
 * HOST_VISIBLE_BIT without VIRTGPU_RESOURCE_TYPE_HOST
 */
#define VIRTGPU_RESOURCE_HOST_MASK            0x000f0
#define VIRTGPU_RESOURCE_HOST_VISIBLE_BIT     0x00010

#define VIRTGPU_RESOURCE_GUEST_MASK                  0x00f00
#define VIRTGPU_RESOURCE_GUEST_SHARED_BIT            0x00100
#define VIRTGPU_RESOURCE_GUEST_EMULATED_COHERENT_BIT 0x00200

#define VIRTGPU_RESOURCE_CACHE_MASK      0x0f000
#define VIRTGPU_RESOURCE_CACHE_CACHED    0x01000
#define VIRTGPU_RESOURCE_CACHE_UNCACHED  0x02000
#define VIRTGPU_RESOURCE_CACHE_WC        0x03000
/*
 * VIRTGPU_RESOURCE_EXPORTABLE_BIT - host resource *can* be exported as an fd.
 */
#define VIRTGPU_RESOURCE_EXPORT_MASK    0xf0000
#define VIRTGPU_RESOURCE_EXPORTABLE_BIT 0x10000
	uint32_t flags;
	uint32_t args_size;
	uint64_t size;
	uint32_t bo_handle;
	uint32_t res_handle;
	uint64_t args;
};

#define DRM_IOCTL_VIRTGPU_RESOURCE_CREATE_V2				\
	DRM_IOWR(DRM_COMMAND_BASE + DRM_VIRTGPU_RESOURCE_CREATE_V2,	\
		struct drm_virtgpu_resource_create_v2)

namespace android {
namespace base {
namespace guest {

class SubAllocator;

} // namespace guest
} // namespace base
} // namespace android

namespace goldfish_vk {

class VkEncoder;

struct HostVisibleMemoryVirtualizationInfo {
    bool initialized = false;
    bool memoryPropertiesSupported;
    bool directMemSupported;
    bool virtualizationSupported;
    bool virtioGpuNextSupported;

    VkPhysicalDevice physicalDevice;

    VkPhysicalDeviceMemoryProperties hostMemoryProperties;
    VkPhysicalDeviceMemoryProperties guestMemoryProperties;

    uint32_t memoryTypeIndexMappingToHost[VK_MAX_MEMORY_TYPES];
    uint32_t memoryHeapIndexMappingToHost[VK_MAX_MEMORY_TYPES];

    uint32_t memoryTypeIndexMappingFromHost[VK_MAX_MEMORY_TYPES];
    uint32_t memoryHeapIndexMappingFromHost[VK_MAX_MEMORY_TYPES];

    bool memoryTypeBitsShouldAdvertiseBoth[VK_MAX_MEMORY_TYPES];
};

bool canFitVirtualHostVisibleMemoryInfo(
    const VkPhysicalDeviceMemoryProperties* memoryProperties);

void initHostVisibleMemoryVirtualizationInfo(
    VkPhysicalDevice physicalDevice,
    const VkPhysicalDeviceMemoryProperties* memoryProperties,
    const EmulatorFeatureInfo* featureInfo,
    HostVisibleMemoryVirtualizationInfo* info_out);

bool isHostVisibleMemoryTypeIndexForGuest(
    const HostVisibleMemoryVirtualizationInfo* info,
    uint32_t index);

bool isDeviceLocalMemoryTypeIndexForGuest(
    const HostVisibleMemoryVirtualizationInfo* info,
    uint32_t index);

bool isNoFlagsMemoryTypeIndexForGuest(
    const HostVisibleMemoryVirtualizationInfo* info,
    uint32_t index);

struct HostMemAlloc {
    bool initialized = false;
    VkResult initResult = VK_SUCCESS;
    VkDevice device = nullptr;
    uint32_t memoryTypeIndex = 0;
    VkDeviceSize nonCoherentAtomSize = 0;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize allocSize = 0;
    VkDeviceSize mappedSize = 0;
    uint8_t* mappedPtr = nullptr;
    android::base::guest::SubAllocator* subAlloc = nullptr;
};

VkResult finishHostMemAllocInit(
    VkEncoder* enc,
    VkDevice device,
    uint32_t memoryTypeIndex,
    VkDeviceSize nonCoherentAtomSize,
    VkDeviceSize allocSize,
    VkDeviceSize mappedSize,
    uint8_t* mappedPtr,
    HostMemAlloc* out);

void destroyHostMemAlloc(
    VkEncoder* enc,
    VkDevice device,
    HostMemAlloc* toDestroy);

struct SubAlloc {
    uint8_t* mappedPtr = nullptr;
    VkDeviceSize subAllocSize = 0;
    VkDeviceSize subMappedSize = 0;

    VkDeviceMemory baseMemory = VK_NULL_HANDLE;
    VkDeviceSize baseOffset = 0;
    android::base::guest::SubAllocator* subAlloc = nullptr;
    VkDeviceMemory subMemory = VK_NULL_HANDLE;
};

void subAllocHostMemory(
    HostMemAlloc* alloc,
    const VkMemoryAllocateInfo* pAllocateInfo,
    SubAlloc* out);

void subFreeHostMemory(SubAlloc* toFree);

bool canSubAlloc(android::base::guest::SubAllocator* subAlloc, VkDeviceSize size);
} // namespace goldfish_vk
