LOCAL_PATH := $(call my-dir)
# begin module macro should add EMUGL_COMMON_INCLUDES to LOCAL_C_INCLUDES. EMUGL_COMMON_INCLUDES has path for IOStream.h
$(call emugl-begin-module,CommandBufferStagingStreamMacroTest, NATIVE_TEST)
$(call emugl-import,libvulkan_enc)

LOCAL_SRC_FILES += \
    CommandBufferStagingStreamTests.cpp \

$(call emugl-end-module)

# error
# atest CommandBufferStagingStreamMacroTest
# The oauth2client.contrib.multistore_file module has been deprecated and will be removed in the next release of oauth2client. Please migrate to multiprocess_file_storage.

# Reading config: /usr/local/google/home/shalinisen/.atest/config

# ==================
# Notice:
#    We collect usage statistics in accordance with our Content Licenses (https://source.android.com/setup/start/licenses), Contributor License Agreement (https://cla.developers.google.com/), Privacy Policy (https://policies.google.com/privacy) and Terms of Service (https://policies.google.com/terms).
# ==================


# Finding Tests...
# No test found for: CommandBufferStagingStreamMacroTest

# Searching for similar module names using fuzzy search...
# No matching result for CommandBufferStagingStreamMacroTest.