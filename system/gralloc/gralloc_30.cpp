/*
* Copyright (C) 2011 The Android Open Source Project
*
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
* You may obtain a copy of the License at
*
* http://www.apache.org/licenses/LICENSE-2.0
*
* Unless required by applicable law or agreed to in writing, software
* distributed under the License is distributed on an "AS IS" BASIS,
* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
* See the License for the specific language governing permissions and
* limitations under the License.
*/

#if PLATFORM_SDK_VERSION < 30
#error This file should not be compiler for PLATFORM_SDK_VERSION below 30.
#endif

#include <string.h>
#include <pthread.h>
#include <limits.h>
#include <unistd.h>
#include <errno.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <log/log.h>
#include <cutils/properties.h>

#include "../../shared/OpenglCodecCommon/gralloc_cb_30.h"
#include "goldfish_address_space.h"
#include "FormatConversions.h"
#include "HostConnection.h"
#include "ProcessPipe.h"
#include "ThreadInfo.h"
#include "glUtils.h"
#include "qemu_pipe.h"

#include <set>
#include <map>
#include <vector>
#include <string>
#include <sstream>

struct goldfish_gralloc_module_t {
    gralloc_module_t base;
};

static void gralloc_dump(struct alloc_device_t* /*dev*/, char* /*buff*/, int /*buff_len*/) {}

static int gralloc_alloc(alloc_device_t* dev,
                         int w, int h, int format, int usage,
                         buffer_handle_t* pHandle, int* pStride)
{
    return -EINVAL;
}

static int gralloc_free(alloc_device_t* dev,
                        buffer_handle_t handle)
{
    return -EINVAL;
}

static int gralloc_device_close(struct hw_device_t *dev)
{
    return -EINVAL;
}

static int fb_compositionComplete(struct framebuffer_device_t* dev)
{
    return -EINVAL;
}

static int fb_post(struct framebuffer_device_t* dev, buffer_handle_t buffer)
{
    return -EINVAL;
}

static int fb_setSwapInterval(struct framebuffer_device_t* dev, int interval)
{
    return -EINVAL;
}

static int fb_close(struct hw_device_t *dev)
{
    return -EINVAL;
}

static int gralloc_register_buffer(gralloc_module_t const* module,
                                   buffer_handle_t handle)
{
    return -EINVAL;
}

static int gralloc_unregister_buffer(gralloc_module_t const* module,
                                     buffer_handle_t handle)
{
    return -EINVAL;
}

static int gralloc_lock(gralloc_module_t const* module,
                        buffer_handle_t handle, int usage,
                        int l, int t, int w, int h,
                        void** vaddr)
{
    return -EINVAL;
}

static int gralloc_unlock(gralloc_module_t const* module,
                          buffer_handle_t handle)
{
    return -EINVAL;
}

static int gralloc_lock_ycbcr(gralloc_module_t const* module,
                              buffer_handle_t handle, int usage,
                              int l, int t, int w, int h,
                              android_ycbcr *ycbcr)
{
    return -EINVAL;
}

static int gralloc_device_open(const hw_module_t* module,
                               const char* name,
                               hw_device_t** device)
{
    return -EINVAL;
}

static struct hw_module_methods_t gralloc_module_methods = {
    .open = gralloc_device_open,
};

struct goldfish_gralloc_module_t HAL_MODULE_INFO_SYM = {
    base: {
        common: {
            tag: HARDWARE_MODULE_TAG,
            module_api_version: GRALLOC_MODULE_API_VERSION_0_2,
            hal_api_version: 0,
            id: GRALLOC_HARDWARE_MODULE_ID,
            name: "Graphics Memory Allocator Module",
            author: "The Android Open Source Project",
            methods: &gralloc_module_methods,
            dso: nullptr,
            reserved: {0, }
        },
        registerBuffer: gralloc_register_buffer,
        unregisterBuffer: gralloc_unregister_buffer,
        lock: gralloc_lock,
        unlock: gralloc_unlock,
        perform: nullptr,
        validateBufferSize: nullptr,
        getTransportSize: nullptr,
        lock_ycbcr: gralloc_lock_ycbcr,
    }
};
