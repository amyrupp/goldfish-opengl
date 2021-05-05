// Copyright 2021 The Android Open Source Project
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

// Copyright 2018 The Fuchsia Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#pragma once

// Thread-safety annotations.
// Currently these are only supported on Clang.
#if defined(__clang__) && defined(_LIBCPP_ENABLE_THREAD_SAFETY_ANNOTATIONS) && \
    __has_attribute(acquire_capability)
#define ANDROID_BASE_FIT_THREAD_ANNOTATION(x) __attribute__((x))
#else
#define ANDROID_BASE_FIT_THREAD_ANNOTATION(x)
#endif
#define ANDROID_BASE_FIT_CAPABILITY(x) ANDROID_BASE_FIT_THREAD_ANNOTATION(__capability__(x))
#define ANDROID_BASE_FIT_GUARDED(x) ANDROID_BASE_FIT_THREAD_ANNOTATION(__guarded_by__(x))
#define ANDROID_BASE_FIT_ACQUIRE(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__acquire_capability__(__VA_ARGS__))
#define ANDROID_BASE_FIT_TRY_ACQUIRE(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__try_acquire_capability__(__VA_ARGS__))
#define ANDROID_BASE_FIT_ACQUIRED_BEFORE(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__acquired_before__(__VA_ARGS__))
#define ANDROID_BASE_FIT_ACQUIRED_AFTER(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__acquired_after__(__VA_ARGS__))
#define ANDROID_BASE_FIT_RELEASE(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__release_capability__(__VA_ARGS__))
#define ANDROID_BASE_FIT_REQUIRES(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__requires_capability__(__VA_ARGS__))
#define ANDROID_BASE_FIT_EXCLUDES(...) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__locks_excluded__(__VA_ARGS__))
#define ANDROID_BASE_FIT_RETURN_CAPABILITY(x) \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__lock_returned__(x))
#define ANDROID_BASE_FIT_SCOPED_CAPABILITY ANDROID_BASE_FIT_THREAD_ANNOTATION(__scoped_lockable__)
#define ANDROID_BASE_FIT_NO_THREAD_SAFETY_ANALYSIS \
    ANDROID_BASE_FIT_THREAD_ANNOTATION(__no_thread_safety_analysis__)
