/*
* Copyright 2011 The Android Open Source Project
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

#ifndef __GRALLOC_CB_30_H__
#define __GRALLOC_CB_30_H__

#include <hardware/hardware.h>
#include <hardware/gralloc.h>
#include <cutils/native_handle.h>

#include "gralloc_cb_common.h"
#include "qemu_pipe.h"

struct cb_handle_30_t : public native_handle_t {
    static constexpr uint32_t MAGIC = 0x51525354;

    cb_handle_30_t(
        int32_t p_address_space_fd,
        QEMU_PIPE_HANDLE p_refcount_pipe_fd,
        uint32_t p_usage,
        uint32_t p_width,
        uint32_t p_height,
        uint32_t p_frameworkFormat,
        uint32_t p_format,
        uint32_t p_glFormat,
        uint32_t p_glType,
        EmulatorFrameworkFormat p_emuFrameworkFormat)
            : addressSpaceFd(p_address_space_fd),
              refcountPipeFd(p_refcount_pipe_fd),
              magic(MAGIC),
              usage(p_usage),
              width(p_width),
              height(p_height),
              frameworkFormat(p_frameworkFormat),
              format(p_format),
              glFormat(p_glFormat),
              glType(p_glType),
              emuFrameworkFormat(p_emuFrameworkFormat),
              addressSpaceSize(0),
              addressSpaceBaseLo(0),
              addressSpaceBaseHi(0),
              lockedLeft(0),
              lockedTop(0),
              lockedWidth(0),
              hostHandle(-1)
    {
        version = sizeof(native_handle_t);
        numFds = ((addressSpaceFd >= 0) ? 1 : 0) + ((refcountPipeFd >= 0) ? 1 : 0);
        numInts = getNumInts(numFds);
    }

    ~cb_handle_30_t() {
    }

    uint32_t allocationSize() const {
        return 42; /* TODO */
    }

    static cb_handle_30_t* from_native_handle(native_handle_t* n) {
        return static_cast<cb_handle_30_t*>(n);
    }

    static const cb_handle_30_t* from_native_handle(const native_handle_t* n) {
        return static_cast<const cb_handle_30_t*>(n);
    }

    static cb_handle_30_t* from_raw_pointer(void* ptr) {
        return from_native_handle(static_cast<native_handle_t*>(ptr));
    }

    static const cb_handle_30_t* from_raw_pointer(const void* ptr) {
        return from_native_handle(static_cast<const native_handle_t*>(ptr));
    }

    static int getNumInts(int nfds) {
        return (sizeof(cb_handle_30_t) - nfds * sizeof(int32_t)) / sizeof(int32_t);
    }

    // fds
    int32_t addressSpaceFd;
    QEMU_PIPE_HANDLE refcountPipeFd;

    // ints
    uint32_t magic;              // magic number (as type information)
    uint32_t usage;              // usage bits the buffer was created with
    uint32_t width;              // buffer width
    uint32_t height;             // buffer height
    uint32_t frameworkFormat;    // format requested by the Android framework
    uint32_t format;             // real internal pixel format format
    uint32_t glFormat;           // OpenGL format enum used for host h/w color buffer
    uint32_t glType;             // OpenGL type enum used when uploading to host
    uint32_t emuFrameworkFormat; //
    uint32_t addressSpaceSize;   // memory region size
    uint32_t addressSpaceBaseLo; // memory region base
    uint32_t addressSpaceBaseHi; // memory region size
    uint32_t lockedLeft;         // region of buffer locked for s/w write
    uint32_t lockedTop;
    uint32_t lockedWidth;
    uint32_t lockedHeight;
    int32_t  hostHandle;         //
};

#endif //__GRALLOC_CB_30_H__
