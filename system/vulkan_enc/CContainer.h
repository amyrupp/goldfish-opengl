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

#include <inttypes.h>

// C interface to represent a set of objects. Starting address is aligned to 64
// bytes for good cache performance when iterating. Fast insertion/removal.

extern "C" {

// Allocates / frees the container. Allocation is for a certain
// starting size, and if there is an existing container but
// wantedCount is more than the number of alloced, it resizes.
void ccontainer_ensure_space(
    void** container, uint32_t* allocedPtr,
    uint32_t wantedCount, uint32_t eltSize);
void ccontainer_free(void** container);

// Removes element at |toRemove|.
// Swaps with last.
void ccontainer_remove(
    void** container, uint32_t* countPtr,
    uint32_t toRemove, uint32_t eltSize);

// Adds element.
// Increments value pointed at by countPtr
// by one.
// Automatically ensures there is space.
void ccontainer_add(
    void** container, uint32_t* allocedPtr, uint32_t* countPtr,
    uint32_t eltSize, const void* toAdd);

} // extern "C"
