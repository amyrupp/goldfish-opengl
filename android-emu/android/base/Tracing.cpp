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
#include "android/base/Tracing.h"

#if defined(__ANDROID__) || defined(HOST_BUILD)

#include <cutils/properties.h>
#include <cutils/trace.h>
#include <log/log.h>
#include <stdlib.h>
#include <string.h>

#define VK_TRACE_TAG ATRACE_TAG_GRAPHICS

namespace android {
namespace base {

void ScopedTrace::beginTraceImpl(const char* name) {
    atrace_begin(VK_TRACE_TAG, name);
}

void ScopedTrace::endTraceImpl(const char*) {
    atrace_end(VK_TRACE_TAG);
}

static int sShouldTrace = -1;

void ScopedPropertyGuardedTrace::beginTraceImpl(const char* name) {
    if (sShouldTrace == -1) {
        char* transportValue = (char*)malloc(PROPERTY_VALUE_MAX);
        property_get("ro.boot.hardware.gfxstreamtrace", transportValue, "");
        bool isValid = transportValue[0] != '\0';
        if (isValid && !strcmp("1", transportValue)) {
            ALOGD("%s: gfxstreamtrace enabled\n", __func__);
            sShouldTrace = 1;
        }
        ALOGD("%s: gfxstreamtrace enabled (debug)\n", __func__);
        sShouldTrace = 1;
    }

    if (sShouldTrace == 1) {
        ALOGD("%s\n", name);
        // atrace_begin(VK_TRACE_TAG, name);
    }
}

void ScopedPropertyGuardedTrace::endTraceImpl(const char* name) {
    if (sShouldTrace == 1) {
        // atrace_end(VK_TRACE_TAG);
    }
}

} // namespace base
} // namespace android

#elif __Fuchsia__

#ifndef FUCHSIA_NO_TRACE
#include <trace/event.h>
#endif

#define VK_TRACE_TAG "gfx"

namespace android {
namespace base {

void ScopedTrace::beginTraceImpl(const char* name) {
#ifndef FUCHSIA_NO_TRACE
    TRACE_DURATION_BEGIN(VK_TRACE_TAG, name);
#endif
}

void ScopedTrace::endTraceImpl(const char* name) {
#ifndef FUCHSIA_NO_TRACE
    TRACE_DURATION_END(VK_TRACE_TAG, name);
#endif
}

// TODO
void ScopedPropertyGuardedTrace::beginTraceImpl(const char* name) {
    (void)name;
}

void ScopedPropertyGuardedTrace::endTraceImpl(const char* name) {
    (void)name;
}

} // namespace base
} // namespace android

#endif

