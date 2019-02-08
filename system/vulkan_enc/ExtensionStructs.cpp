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
#include "ExtensionStructs.h"

namespace goldfish_vk {

const void* queryExtensionStruct(
    const void* structure,
    VkStructureType extensionStructType) {

    const uint8_t* buf = (const uint8_t*)structure;

    while (buf) {
        VkStructureType type =
            *(const VkStructureType*)(buf);

        if (type == extensionStructType) {
            return (const void*)buf;
        }

        const void* pNext = (const void*)(*(uintptr_t*)(buf + sizeof(VkStructureType)));
        buf = (const uint8_t*)pNext;
    }

    return nullptr;
}

} // namespace goldfish_vk
