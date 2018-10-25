// Copyright (C) 2018 The Android Open Source Project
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
#include "VulkanStream.h"

#include "android/base/Pool.h"

#include "qemu_pipe.h"

namespace goldfish_vk {

class VulkanStream::Impl {
public:
    Impl() = default;

    int connect() {
        return 0;
    }

    bool valid() {
        return false;
    }

    void alloc(void **ptrAddr, size_t bytes) {
    }

    void loadStringInPlace(char **forOutput) {}

    void loadStringArrayInPlace(char*** forOutput) { }
};

VulkanStream::VulkanStream() : mImpl(new VulkanStream::Impl()) {}

int VulkanStream::connect() {
    return mImpl->connect();
}

bool VulkanStream::valid() {
    return mImpl->valid();
}

void VulkanStream::alloc(void** ptrAddr, size_t bytes) {
    mImpl->alloc(ptrAddr, bytes);
}

void VulkanStream::loadStringInPlace(char** forOutput) {
    mImpl->loadStringInPlace(forOutput);
}

void VulkanStream::loadStringArrayInPlace(char*** forOutput) {
    mImpl->loadStringArrayInPlace(forOutput);
}

} // namespace goldfish_vk