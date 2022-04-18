LOCAL_PATH := $(call my-dir)

$(call emugl-begin-shared-library, libPlatform)

LOCAL_SRC_FILES := \
    VirtGpuBlob.cpp \
    VirtGpuBlobMapping.cpp \
    VirtGpuDevice.cpp \

LOCAL_CFLAGS += -Wno-unused-variable -Wno-unused-parameter -fno-emulated-tls
LOCAL_CFLAGS += -DVIRTIO_GPU

$(call emugl-export,C_INCLUDES,$(LOCAL_PATH)/../include)
$(call emugl-export,SHARED_LIBRARIES,libcutils libutils liblog)

LOCAL_C_INCLUDES += external/libdrm
LOCAL_SHARED_LIBRARIES += libdrm

$(call emugl-end-module)
