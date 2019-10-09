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

#if defined(HOST_BUILD)
typedef uint32_t AddressSpaceFd_t;
#elif defined(__Fuchsia__)
// not supported
#else
typedef int32_t AddressSpaceFd_t;
#endif

#include <cassert>

#include <hardware/hardware.h>
#include <hardware/gralloc.h>
#include <cutils/native_handle.h>

#include "gralloc_cb_common.h"
#include "qemu_pipe.h"

struct cb_handle_30_t : public native_handle_t {
    static constexpr uint32_t MAGIC = 0x51525354;

    cb_handle_30_t(
        AddressSpaceFd_t p_addressSpaceFd,
        QEMU_PIPE_HANDLE p_refcountPipeFd,
        int32_t p_pid,
        int32_t p_usage,
        int32_t p_width,
        int32_t p_height,
        int32_t p_format,
        EmulatorFrameworkFormat p_emuFrameworkFormat,
        int32_t p_glFormat,
        int32_t p_glType,
        uint32_t p_mmapedSize,
        uint64_t p_mmapedOffset,
        uint64_t p_mmapedPhysAddr,
        void* p_mmapedPtr,
        uint32_t hostHandle)
            : addressSpaceFd(p_addressSpaceFd),
              refcountPipeFd(p_refcountPipeFd),
              magic(MAGIC),
              pid(p_pid),
              usage(p_usage),
              width(p_width),
              height(p_height),
              format(p_format),
              emuFrameworkFormat(p_emuFrameworkFormat),
              glFormat(p_glFormat),
              glType(p_glType),
              addressSpaceInt(p_addressSpaceFd),
              mmapedSize(p_mmapedSize),
              mmapedOffsetLo(static_cast<uint32_t>(p_mmapedOffset)),
              mmapedOffsetHi(static_cast<uint32_t>(p_mmapedOffset >> 32)),
              mmapedPhysAddrLo(static_cast<uint32_t>(p_mmapedPhysAddr)),
              mmapedPhysAddrHi(static_cast<uint32_t>(p_mmapedPhysAddr >> 32)),
              mmapedPtrLo(0),
              mmapedPtrHi(0),
              lockedLeft(0),
              lockedTop(0),
              lockedWidth(0),
              hostHandle(hostHandle)
    {
        version = sizeof(native_handle_t);
        setNumFds(2);
        setMmapedPtr(p_mmapedPtr);
    }

    uint32_t allocationSize() const {
        return mmapedSize;
    }

    uint64_t getMmapedOffset() const {
        return (uint64_t(mmapedOffsetHi) << 32) | mmapedOffsetLo;
    }

    uint64_t getMmapedPhysAddr() const {
        return (uint64_t(mmapedPhysAddrHi) << 32) | mmapedPhysAddrLo;
    }

    void* getMmapedPtr() const {
        const uint64_t addr = (uint64_t(mmapedPtrHi) << 32) | mmapedPtrLo;
        return reinterpret_cast<void*>(static_cast<uintptr_t>(addr));
    }

    void setMmapedPtr(void* ptr) {
        const uint64_t addr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr));
        mmapedPtrLo = uint32_t(addr);
        mmapedPtrHi = uint32_t(addr >> 32);
        addressSpaceInt = addressSpaceFd;
    }

    bool isValid() const { return magic == MAGIC; }

    void setNumFds(int n) {
        numFds = n;
        numInts = (sizeof(cb_handle_30_t) - sizeof(native_handle_t)
                   - n * sizeof(int32_t)) / sizeof(int32_t);
    }

    static cb_handle_30_t* from_native_handle(native_handle_t* n) {
        cb_handle_30_t* h = static_cast<cb_handle_30_t*>(n);
        return h->isValid() ? h : nullptr;
    }

    static const cb_handle_30_t* from_native_handle(const native_handle_t* n) {
        const cb_handle_30_t* h = static_cast<const cb_handle_30_t*>(n);
        return h->isValid() ? h : nullptr;
    }

    static cb_handle_30_t* from_raw_pointer(void* ptr) {
        return from_native_handle(static_cast<native_handle_t*>(ptr));
    }

    static const cb_handle_30_t* from_raw_pointer(const void* ptr) {
        return from_native_handle(static_cast<const native_handle_t*>(ptr));
    }

    static cb_handle_30_t* from_raw_pointer_unconst(const void* ptr) {
        return const_cast<cb_handle_30_t*>(from_raw_pointer(ptr));
    }

    // fds
    AddressSpaceFd_t addressSpaceFd;
    QEMU_PIPE_HANDLE refcountPipeFd;

    // ints
    uint32_t magic;              // magic number (as type information)
    int32_t  pid;                // the handle belongs to this pid
    int32_t  usage;              // usage bits the buffer was created with
    int32_t  width;              // buffer width
    int32_t  height;             // buffer height
    int32_t  format;             // real internal pixel format format
    int32_t  emuFrameworkFormat; //
    int32_t  glFormat;           // OpenGL format enum used for host h/w color buffer
    int32_t  glType;             // OpenGL type enum used when uploading to host

    // to check if addressSpaceFd was duped and we need to remap
    AddressSpaceFd_t addressSpaceInt;
    uint32_t mmapedSize;         // buffer size and location
    uint32_t mmapedOffsetLo;
    uint32_t mmapedOffsetHi;
    uint32_t mmapedPhysAddrLo;
    uint32_t mmapedPhysAddrHi;
    uint32_t mmapedPtrLo;
    uint32_t mmapedPtrHi;
    int32_t  lockedLeft;         // region of buffer locked for s/w write
    int32_t  lockedTop;
    int32_t  lockedWidth;
    int32_t  lockedHeight;
    int32_t  hostHandle;         // the host reference to this buffer
};

#endif //__GRALLOC_CB_30_H__
