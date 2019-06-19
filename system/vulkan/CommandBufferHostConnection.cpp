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
#include "CommandBufferHostConnection.h"

#include "HostConnection.h"
#include "VkEncoder.h"

#include "android/base/synchronization/AndroidLock.h"

using android::base::guest::AutoLock;
using android::base::guest::StaticLock;

namespace goldfish_vk {

StaticLock sHostConnectionInitLock;
static CommandBufferHostConnection* sUniqueCmdbufHostConnection = nullptr;

CommandBufferHostConnection::CommandBufferHostConnection() :
    mHostConnection(HostConnection::createUnique()) { }

CommandBufferHostConnection::~CommandBufferHostConnection() {
    HostConnection::teardownUnique(mHostConnection);
}

// static
CommandBufferHostConnection* CommandBufferHostConnection::get() {
    AutoLock lock(sHostConnectionInitLock);
    if (!sUniqueCmdbufHostConnection) {
        sUniqueCmdbufHostConnection = new CommandBufferHostConnection;
    }
    return sUniqueCmdbufHostConnection;
}

void CommandBufferHostConnection::finish() {
    mHostConnection->vkEncoder()->vkFinishRoundTripGOOGLE(0);
}

VkEncoder* CommandBufferHostConnection::vkEncoder() {
    return mHostConnection->vkEncoder();
}

} // namespace goldfish_vk
