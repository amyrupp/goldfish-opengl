LOCAL_PATH := $(call my-dir)

### profiler ###########################################
$(call emugl-begin-shared-library,libGoldfishProfiler)

LOCAL_CFLAGS += -DLOG_TAG=\"emuglProfiler\"

LOCAL_SHARED_LIBRARIES := liblog \
        libbase

LOCAL_SRC_FILES := \
        profiler.cpp \
        perfetto.cpp

$(call emugl-export,C_INCLUDES,$(LOCAL_PATH))

$(call emugl-end-module)