#
# Copyright 2015 The Android Open-Source Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

LOCAL_PATH:= $(call my-dir)
EMUGL_COMMON_CFLAGS := $(EMUGL_COMMON_CFLAGS)
include $(CLEAR_VARS)
include $(LOCAL_PATH)/../../common.mk

LOCAL_MODULE := hwcomposer.ranchu
LOCAL_VENDOR_MODULE := true
LOCAL_MODULE_RELATIVE_PATH := hw
LOCAL_MODULE_TAGS := optional

LOCAL_CFLAGS += $(EMUGL_COMMON_CFLAGS) \
    -DLOG_TAG=\"hwc2\" \
    -DPLATFORM_SDK_VERSION=29 \

LOCAL_SHARED_LIBRARIES += \
    liblog \
    libutils \
    libcutils \
    libEGL \
    libutils \
    libhardware \
    libsync \
    libui \
    libOpenglSystemCommon \
    lib_renderControl_enc \

LOCAL_C_INCLUDES += \
    system/core/libsync \
    system/core/libsync/include \
    device/generic/goldfish-opengl/system/include \
    device/generic/goldfish-opengl/system/OpenglSystemCommon \
    device/generic/goldfish-opengl/host/include/libOpenglRender \
    device/generic/goldfish-opengl/shared/OpenglCodecCommon \
    device/generic/goldfish-opengl/system/renderControl_enc \

LOCAL_SRC_FILES := \
    EmuHWC2.cpp \
    MiniFence.cpp \

include $(BUILD_SHARED_LIBRARY)
