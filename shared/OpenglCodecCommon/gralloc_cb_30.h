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

//#include "qemu_pipe.h"

//#define BUFFER_HANDLE_MAGIC ((int)0x51525354)
//#define CB_HANDLE_NUM_INTS(nfds) (int)((sizeof(cb_handle_t) - (nfds)*sizeof(int)) / sizeof(int))

struct cb_handle_t : public native_handle {

    cb_handle_t() {}

    ~cb_handle_t() {}

    static cb_handle_t* from_native_handle(native_handle* n) {
        cb_handle_t* cb = static_cast<cb_handle_t*>(n);
        LOG_ALWAYS_FATAL_IF(cb->magic != BUFFER_HANDLE_MAGIC, "Unexpected magic");
        return cb;
    }

    static const cb_handle_t* from_native_handle(const native_handle* n) {
        const cb_handle_t* cb = static_cast<const cb_handle_t*>(n);
        LOG_ALWAYS_FATAL_IF(cb->magic != BUFFER_HANDLE_MAGIC, "Unexpected magic");
        return cb;
    }

    static cb_handle_t* from_raw_pointer(void* ptr) {
        return from_native_handle(static_cast<native_handle*>(ptr));
    }

    static const cb_handle_t* from_raw_pointer(const void* ptr) {
        return from_native_handle(static_cast<const native_handle*>(ptr));
    }
};


#endif //__GRALLOC_CB_30_H__
