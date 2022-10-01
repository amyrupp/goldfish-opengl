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

#include "PlatformThreadInfo.h"

#include <pthread.h>

pid_t gettid() {
    static thread_local pid_t id = 0;
    if (!id) {
        static std::atomic<pid_t> next_thread_id{1};
        id = next_thread_id++;
    }
    return id;
}

int32_t getCurrentThreadId() {
    static thread_local pid_t id = 0;
    if (!id) {
        static std::atomic<pid_t> next_thread_id{1};
        id = next_thread_id++;
    }
    return id;
}
