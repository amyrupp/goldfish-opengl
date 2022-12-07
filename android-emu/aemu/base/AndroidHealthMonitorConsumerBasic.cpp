// Copyright (C) 2022 Google Inc.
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

#include "aemu/base/AndroidHealthMonitorConsumerBasic.h"

#include <log/log.h>

#include "aemu/base/Process.h"

namespace android {
namespace base {
namespace guest {

void logEventHangMetadata(const EventHangMetadata* metadata) {
    ALOGE("Metadata:");
    ALOGE("\t file: %s", metadata->file);
    ALOGE("\t function: %s", metadata->function);
    ALOGE("\t line: %d", metadata->line);
    ALOGE("\t msg: %s", metadata->msg);
    ALOGE("\t thread: %lld (0x%08llx)", (long long)metadata->threadId,
          (long long)metadata->threadId);
    ALOGE("\t process name: %s", getProcessName().c_str());
    if (metadata->data) {
        ALOGE("\t Additional information:");
        for (auto& [key, value] : *metadata->data) {
            ALOGE("\t \t %s: %s", key.c_str(), value.c_str());
        }
    }
}

// HealthMonitorConsumerBasic
HealthMonitorConsumerBasic::HealthMonitorConsumerBasic()
    : mHangRateLimiter("GraphicsHang", kPerMinuteRateLimit),
      mUnHangRateLimiter("GraphicsUnHang", kPerMinuteRateLimit) {}

void HealthMonitorConsumerBasic::consumeHangEvent(HangEvent hangEvent) {
    if (!mHangRateLimiter.use()) return;
    ALOGE("Logging hang event. Task Id: %llu Number of tasks already hung: %lld",
          (unsigned long long)hangEvent.taskId, (long long)hangEvent.otherHungTasks);
    logEventHangMetadata(hangEvent.metadata);
    android::playevents::logGraphicsHang((int)hangEvent.metadata->hangType,
                                         hangEvent.otherHungTasks);
}

void HealthMonitorConsumerBasic::consumeUnHangEvent(UnHangEvent unHangEvent) {
    if (!mUnHangRateLimiter.use()) return;
    ALOGE("Logging unhang event. Task Id: %llu Hang time: %lld ms",
          (unsigned long long)unHangEvent.taskId, (long long)unHangEvent.hungMs);
    logEventHangMetadata(unHangEvent.metadata);
    android::playevents::logGraphicsUnHang((int)unHangEvent.metadata->hangType, unHangEvent.hungMs);
}

}  // namespace guest
}  // namespace base
}  // namespace android
