// Copyright (C) 2021 The Android Open Source Project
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
#include "android/utils/compiler.h"
#include "android/utils/log_severity.h"

ANDROID_BEGIN_HEADER

// #ifndef ANDROID_UTILS_LOG_SEVERITY_H
// #define ANDROID_UTILS_LOG_SEVERITY_H

// Defines the avaiable log severities.

typedef enum LogSeverity {
    LOG_DEBUG = -2,
    LOG_VERBOSE = -1,
    LOG_INFO = 0,
    LOG_WARNING = 1,
    LOG_ERROR = 2,
    LOG_FATAL = 3,
    LOG_NUM_SEVERITIES,

// DFATAL will be ERROR in release builds, and FATAL in debug ones.
#ifdef NDEBUG
    LOG_DFATAL = LOG_ERROR,
#else
    LOG_DFATAL = LOG_FATAL,
#endif
} LogSeverity;

extern LogSeverity android_log_severity;
// #endif

ANDROID_END_HEADER
