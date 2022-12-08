LOCAL_PATH:= $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := CommandBufferStagingStreamTest
# this import call should add C_INCLUDES exported by libvulcan_enc
$(call emugl-import,libvulkan_enc)
# atest CommandBufferStagingStreamTest error
#In file included from device/generic/goldfish-opengl/system/vulkan_enc_tests/CommandBufferStagingStreamTests.cpp:2:
#device/generic/goldfish-opengl/system/vulkan_enc/CommandBufferStagingStream.h:19:10: fatal error: 'IOStream.h' file not found
#include "IOStream.h"

# do I even need this since I import libvulkan_enc which has CommandBufferStagingStream that I want to test
LOCAL_C_INCLUDES += $(GOLDFISH_OPENGL_PATH)/host/include/libOpenglRender
LOCAL_C_INCLUDES += \
    device/generic/goldfish-opengl/host/include/libOpenglRender \

LOCAL_VENDOR_MODULE := true
LOCAL_MODULE_TAGS := tests

LOCAL_SRC_FILES:= \
    CommandBufferStagingStreamTests.cpp \

include $(BUILD_NATIVE_TEST)
