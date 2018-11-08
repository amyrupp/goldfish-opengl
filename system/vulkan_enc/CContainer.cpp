// Copyright (C) 2018 The Android Open Source Project
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
#pragma once

#include "CContainer.h"

#include "android/base/AlignedBuf.h"

using android::aligned_buf_alloc;
using android::aligned_buf_free;

static constexpr size_t kAlignment = 256;

extern "C" {

void ccontainer_ensure_space(
    void** container, uint32_t* allocedPtr,
    uint32_t wantedCount, uint32_t eltSize) {

   if (!(*container) || wantedCount < *allocedPtr) {
       *allocedPtr = wantedCount << 1;
       if (*container) {
           aligned_buf_free(*container);
       }
       *container = aligned_buf_alloc(kAlignment, eltSize * (*allocedPtr));
   } 
}

void ccontainer_free(void** container) {
    aligned_buf_free(*container);
    *container = NULL;
}

// Removes element at |toRemove|.
// Swaps with last.
void ccontainer_remove(
    void** container, uint32_t* countPtr,
    uint32_t toRemove, uint32_t eltSize) {

    uint32_t last = *countPtr - 1;
    
    if (last == toRemove) {
        // removing the last element, just
        // decrement the count.
    } else {
        uint8_t* buf = (uint8_t*)(*container);

        uint8_t* lastPtr = buf + (uintptr_t)(last * eltSize);
        uint8_t* removePtr = buf + (uintptr_t)(toRemove * eltSize);

        memcpy(removePtr, lastPtr, eltSize);
    }
    --(*countPtr);
}

// Adds element.
// Increments value pointed at by countPtr
// by one.
// Automatically ensures there is space.
void ccontainer_add(
    void** container, uint32_t* allocedPtr, uint32_t* countPtr,
    uint32_t eltSize, const void* toAdd) {
    
    ccontainer_ensure_space(container, allocedPtr, (*countPtr) + 1, eltSize);

    uint8_t* buf = (uint8_t*)(*container);
    uint8_t* toAddDst = buf + (uintptr_t)(*countPtr) * eltSize;
    memcpy(toAddDst, toAdd, eltSize);

    ++(*countPtr);
}

} // extern "C"
