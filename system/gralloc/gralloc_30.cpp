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

/*#if PLATFORM_SDK_VERSION < 30
#error This file should not be compiler for PLATFORM_SDK_VERSION below 30.
#endif*/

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

namespace {

hw_device_t make_hw_device(hw_module_t* module, int (*close)(hw_device_t*)) {
    hw_device_t result = {};

    result.tag = HARDWARE_DEVICE_TAG;
    result.version = 0;
    result.module = module;
    result.close = close;

    return result;
}

class goldfish_gralloc30_device_t;
class goldfish_fb30_device_t;

class goldfish_gralloc30_module_t {
public:
    goldfish_gralloc30_module_t(): hostConn(HostConnection::createUnique()) {
        if (!hostConn) { ::abort(); }
    }

    void add_device(goldfish_gralloc30_device_t *) {}
    void remove_device(goldfish_gralloc30_device_t *) {}

    void add_device(goldfish_fb30_device_t *) {}
    void remove_device(goldfish_fb30_device_t *) {}

    HostConnection* getHostConnection() const {
        return hostConn.get();
    }

    int register_buffer(cb_handle_30_t& /*handle*/) {
        return -EINVAL;  /* TODO */
    }

    int unregister_buffer(cb_handle_30_t& /*handle*/) {
        return -EINVAL;  /* TODO */
    }

    int lock(cb_handle_30_t& /*handle*/, int /*usage*/, int /*l*/, int /*t*/, int /*w*/, int /*h*/, void** /*vaddr*/) {
        return -EINVAL;  /* TODO */
    }

    int unlock(cb_handle_30_t& /*handle*/) {
        return -EINVAL;  /* TODO */
    }

    int lock_ycbcr(cb_handle_30_t& /*handle*/, int /*usage*/, int /*l*/, int /*t*/, int /*w*/, int /*h*/, android_ycbcr */*ycbcr*/) {
        return -EINVAL;  /* TODO */
    }

private:
    std::unique_ptr<HostConnection> hostConn;
};

// no ctor/dctor here
struct private_module_t {
    goldfish_gralloc30_module_t* impl() const {
        return goldfish_gralloc30_module;
    }

    static const private_module_t* from_gralloc_module(const gralloc_module_t* p) {
        return reinterpret_cast<const private_module_t*>(p);
    }

    gralloc_module_t base;
    goldfish_gralloc30_module_t *goldfish_gralloc30_module;
};

class goldfish_gralloc30_device_t {
public:
    goldfish_gralloc30_device_t(private_module_t* module)
            : gralloc_module(module->impl()) {
        memset(&device, 0, sizeof(device));
        device.common = make_hw_device(&module->base.common,
                                       &s_goldfish_gralloc30_device_close);
        device.alloc = &s_gralloc_alloc;
        device.free  = &s_gralloc_free;
        device.dump  = &s_gralloc_dump;

        gralloc_module->add_device(this);
    }

    ~goldfish_gralloc30_device_t() { gralloc_module->remove_device(this); }

    hw_device_t* get_hw_device_ptr() {
        return &device.common;
    }

private:
    int gralloc_alloc(int width, int height, int format, int usage,
                      buffer_handle_t* pHandle, int* pStride) {
        /* TODO */
        int frameworkFormat = 0;
        int glFormat = 0;
        int glType = 0;
        EmulatorFrameworkFormat emulatorFrameworkFormat = FRAMEWORK_FORMAT_GL_COMPATIBLE;
        int stride = 0;

        std::unique_ptr<cb_handle_30_t> cb_handle_30 =
            std::make_unique<cb_handle_30_t>(
                usage, width, height,
                frameworkFormat,
                format,
                glFormat, glType,
                emulatorFrameworkFormat);
        *pHandle = cb_handle_30.release();
        *pStride = stride;
        return 0;
    }

    int gralloc_free(std::unique_ptr<const cb_handle_30_t> handle) {
        return -EINVAL;  /* TODO */
    }

    void gralloc_dump(char* /*buff*/, int /*buff_len*/) {}

    alloc_device_t device;
    goldfish_gralloc30_module_t* gralloc_module;

    static int s_goldfish_gralloc30_device_close(hw_device_t* p) {
        delete from_hw_device(p);
        return 0;
    }

    static int s_gralloc_alloc(alloc_device_t* dev,
                         int w, int h, int format, int usage,
                         buffer_handle_t* pHandle, int* pStride) {
        return from_hw_device(&dev->common)->gralloc_alloc(
            w, h, format, usage, pHandle, pStride);
    }

    static int s_gralloc_free(alloc_device_t* dev, buffer_handle_t handle) {
        return from_hw_device(&dev->common)->gralloc_free(
            std::unique_ptr<const cb_handle_30_t>(
                cb_handle_30_t::from_raw_pointer(handle)
             )
        );
    }

    static void s_gralloc_dump(struct alloc_device_t* dev, char* buff, int buff_len) {
        return from_hw_device(&dev->common)->gralloc_dump(buff, buff_len);
    }

    static goldfish_gralloc30_device_t* from_hw_device(hw_device_t* p) {
        return reinterpret_cast<goldfish_gralloc30_device_t*>(p);
    }
};

template <class T> T& unconst(const T& x) { return const_cast<T&>(x); }

class goldfish_fb30_device_t {
public:
    goldfish_fb30_device_t(private_module_t* module)
            : device({}), gralloc_module(module->impl()) {
        device.common = make_hw_device(&module->base.common,
                                       &s_goldfish_fb30_device_close);
        device.setSwapInterval     = &s_setSwapInterval;
        device.setUpdateRect       = &s_setUpdateRect;
        device.post                = &s_post;
        device.compositionComplete = &s_compositionComplete;
        device.dump                = &s_dump;
        device.enableScreen        = &s_enableScreen;

        HostConnection* hostConn = gralloc_module->getHostConnection();

        hostConn->lock();
        ExtendedRCEncoderContext *rcEnc = hostConn->rcEncoder();
        unconst(device.flags) = 0;
        unconst(device.width) = rcEnc->rcGetFBParam(rcEnc, FB_WIDTH);
        unconst(device.height) = rcEnc->rcGetFBParam(rcEnc, FB_HEIGHT);;
        unconst(device.stride) = device.width;
        unconst(device.format) = HAL_PIXEL_FORMAT_RGBA_8888;
        unconst(device.xdpi) = rcEnc->rcGetFBParam(rcEnc, FB_XDPI);
        unconst(device.ydpi) = rcEnc->rcGetFBParam(rcEnc, FB_YDPI);
        unconst(device.fps) = rcEnc->rcGetFBParam(rcEnc, FB_FPS);
        unconst(device.minSwapInterval) = rcEnc->rcGetFBParam(rcEnc, FB_MIN_SWAP_INTERVAL);
        unconst(device.maxSwapInterval) = rcEnc->rcGetFBParam(rcEnc, FB_MAX_SWAP_INTERVAL);
        hostConn->unlock();

        gralloc_module->add_device(this);
    }

    ~goldfish_fb30_device_t() { gralloc_module->remove_device(this); }

    hw_device_t* get_hw_device_ptr() {
        return &device.common;
    }

private:
    int setSwapInterval(int /*interval*/) {
        return -EINVAL;  /* TODO */
    }

    int setUpdateRect(int /*left*/, int /*top*/, int /*width*/, int /*height*/) {
        return -EINVAL;  /* TODO */
    }

    int post(buffer_handle_t /*buffer*/) {
        return -EINVAL;  /* TODO */
    }

    int compositionComplete() {
        return -EINVAL;  /* TODO */
    }

    void dump(char */*buff*/, int /*buff_len*/) {
        /* TODO */
    }

    int enableScreen(int /*enable*/) {
        return -EINVAL;  /* TODO */
    }

    framebuffer_device_t device;
    goldfish_gralloc30_module_t* gralloc_module;

    static int s_goldfish_fb30_device_close(struct hw_device_t *p) {
        delete from_hw_device(p);
        return 0;
    }

    static int s_setSwapInterval(struct framebuffer_device_t* dev, int interval) {
        return from_hw_device(&dev->common)->setSwapInterval(interval);
    }

    static int s_setUpdateRect(struct framebuffer_device_t* dev,
            int left, int top, int width, int height) {
        return from_hw_device(&dev->common)->setUpdateRect(left, top, width, height);
    }

    static int s_post(struct framebuffer_device_t* dev, buffer_handle_t buffer) {
        return from_hw_device(&dev->common)->post(buffer);
    }

    static int s_compositionComplete(struct framebuffer_device_t* dev) {
        return from_hw_device(&dev->common)->compositionComplete();
    }

    static void s_dump(struct framebuffer_device_t* dev, char *buff, int buff_len) {
        from_hw_device(&dev->common)->dump(buff, buff_len);
    }

    static int s_enableScreen(struct framebuffer_device_t* dev, int enable) {
        return from_hw_device(&dev->common)->enableScreen(enable);
    }

    static goldfish_fb30_device_t* from_hw_device(hw_device_t* p) {
        return reinterpret_cast<goldfish_fb30_device_t*>(p);
    }
};

int gralloc_register_buffer(const gralloc_module_t* module, buffer_handle_t handle) {
    cb_handle_30_t* cb_handle = cb_handle_30_t::from_raw_pointer_unconst(handle);
    if (cb_handle) {
        return private_module_t::from_gralloc_module(module)->impl()->register_buffer(*cb_handle);
    } else {
        return -EINVAL;
    }
}

int gralloc_unregister_buffer(const gralloc_module_t* module, buffer_handle_t handle) {
    cb_handle_30_t* cb_handle = cb_handle_30_t::from_raw_pointer_unconst(handle);
    if (cb_handle) {
        return private_module_t::from_gralloc_module(module)->impl()->unregister_buffer(*cb_handle);
    } else {
        return -EINVAL;
    }
}

int gralloc_lock(const gralloc_module_t* module,
                 buffer_handle_t handle, int usage,
                 int l, int t, int w, int h,
                 void** vaddr) {
    cb_handle_30_t* cb_handle = cb_handle_30_t::from_raw_pointer_unconst(handle);
    if (cb_handle) {
        return private_module_t::from_gralloc_module(module)->impl()->lock(
            *cb_handle, usage, l, t, w, h, vaddr);
    } else {
        return -EINVAL;
    }
}

int gralloc_unlock(const gralloc_module_t* module, buffer_handle_t handle) {
    cb_handle_30_t* cb_handle = cb_handle_30_t::from_raw_pointer_unconst(handle);
    if (cb_handle) {
        return private_module_t::from_gralloc_module(module)->impl()->unlock(*cb_handle);
    } else {
        return -EINVAL;
    }
}

int gralloc_lock_ycbcr(const gralloc_module_t* module,
                       buffer_handle_t handle, int usage,
                       int l, int t, int w, int h,
                       android_ycbcr *ycbcr) {
    cb_handle_30_t* cb_handle = cb_handle_30_t::from_raw_pointer_unconst(handle);
    if (cb_handle) {
        return private_module_t::from_gralloc_module(module)->impl()->lock_ycbcr(
            *cb_handle, usage, l, t, w, h, ycbcr);
    } else {
        return -EINVAL;
    }
}

int gralloc_device_open_gpu0(const hw_module_t* const_module, hw_device_t** device) {
    hw_module_t* module = const_cast<hw_module_t*>(const_module);
    private_module_t* private_module = reinterpret_cast<private_module_t*>(module);

    std::unique_ptr<goldfish_gralloc30_device_t> gralloc_device =
        std::make_unique<goldfish_gralloc30_device_t>(private_module);
    if (!gralloc_device) {
        return -ENOMEM;
    }

    *device = gralloc_device->get_hw_device_ptr();
    gralloc_device.release();
    return 0;
}

int gralloc_device_open_fb0(const hw_module_t* const_module, hw_device_t** device) {
    hw_module_t* module = const_cast<hw_module_t*>(const_module);
    private_module_t* private_module = reinterpret_cast<private_module_t*>(module);

    std::unique_ptr<goldfish_fb30_device_t> fb_device =
        std::make_unique<goldfish_fb30_device_t>(private_module);
    if (!fb_device) {
        return -ENOMEM;
    }

    *device = fb_device->get_hw_device_ptr();
    fb_device.release();
    return 0;
}

int gralloc_device_open(const hw_module_t* module, const char* name, hw_device_t** device) {
    if (strcmp(name, GRALLOC_HARDWARE_GPU0)) {
        return gralloc_device_open_gpu0(module, device);
    }

    if (strcmp(name, GRALLOC_HARDWARE_FB0)) {
        return gralloc_device_open_fb0(module, device);
    }

    return -EINVAL;
}

struct hw_module_methods_t gralloc_module_methods = {
    .open = &gralloc_device_open,
};

goldfish_gralloc30_module_t goldfish_gralloc30_module_instance;
}  // namespace

extern "C" __attribute__((visibility("default")))
struct private_module_t HAL_MODULE_INFO_SYM = {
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
        registerBuffer:     &gralloc_register_buffer,
        unregisterBuffer:   &gralloc_unregister_buffer,
        lock:               &gralloc_lock,
        unlock:             &gralloc_unlock,
        perform:            nullptr,  /* reserved for future use */
        lock_ycbcr:         &gralloc_lock_ycbcr,
        lockAsync:          nullptr, /* GRALLOC_MODULE_API_VERSION_0_3 */
        unlockAsync:        nullptr, /* GRALLOC_MODULE_API_VERSION_0_3 */
        lockAsync_ycbcr:    nullptr, /* GRALLOC_MODULE_API_VERSION_0_3 */
        getTransportSize:   nullptr,
        validateBufferSize: nullptr,
    },
    goldfish_gralloc30_module: &goldfish_gralloc30_module_instance
};
