// Copyright (C) 2019 The Android Open Source Project
// Copyright (C) 2019 Google Inc.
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
#include "ExternalMemory.h"

#include "ExtensionStructs.h"

namespace goldfish_vk {

const VkExportMemoryAllocateInfo*
getExportAllocateInfo(const VkMemoryAllocateInfo* pAllocateInfo) {
    return static_cast<const VkExportMemoryAllocateInfo*>(
        queryExtensionStruct(
            pAllocateInfo,
            VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO));
}

const VkImportAndroidHardwareBufferInfoANDROID*
getImportAHBInfo(const VkMemoryAllocateInfo* pAllocateInfo) {
    return static_cast<const VkImportAndroidHardwareBufferInfoANDROID*>(
        queryExtensionStruct(
            pAllocateInfo,
            VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID));
}

const VkImportMemoryFdInfoKHR*
getImportFdInfo(const VkMemoryAllocateInfo* pAllocateInfo) {
    return static_cast<const VkImportMemoryFdInfoKHR*>(
        queryExtensionStruct(
            pAllocateInfo,
            VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR));
}

const VkExternalMemoryBufferCreateInfo*
getExternalMemoryBufferCreateInfo(const VkBufferCreateInfo* pCreateInfo) {
    return static_cast<const VkExternalMemoryBufferCreateInfo*>(
        queryExtensionStruct(
            pCreateInfo,
            VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO));
}

const VkExternalMemoryImageCreateInfo*
getExternalMemoryImageCreateInfo(const VkImageCreateInfo* pCreateInfo) {
    return static_cast<const VkExternalMemoryImageCreateInfo*>(
        queryExtensionStruct(
            pCreateInfo,
            VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO));
}

} // namespace goldfish_vk

