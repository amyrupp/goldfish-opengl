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
#include "goldfish_dma.h"

#include "android/base/ring_buffer.h"
#include "android/emulation/GoldfishDma.h"

#include <cutils/ashmem.h>

#include <errno.h>
#include <sys/mman.h>
#include <stdlib.h>
#include <string.h>

int goldfish_dma_lock(struct goldfish_dma_context* cxt) {
    return 0;
}

int goldfish_dma_unlock(struct goldfish_dma_context* cxt) {
    return 0;
}

int goldfish_dma_create_region(uint32_t sz, struct goldfish_dma_context* res) {
    res->fd = ashmem_create_region("goldfish-dma", sz);

    if (res->fd < 0) { return -errno; }

    res->size = sz;
    res->mapped_addr = 0;
    return 0;
}

void* goldfish_dma_map(struct goldfish_dma_context* cxt) {
    if (cxt->fd < 0) { return nullptr; }

    void* res =
        mmap(0, cxt->size, PROT_READ | PROT_WRITE, MAP_SHARED,
             cxt->fd, 0);

    cxt->mapped_addr =
        reinterpret_cast<uint64_t>(res);

    android_goldfish_dma_ops.add_buffer(
        nullptr, cxt->mapped_addr, cxt->size);

    return res;
}

int goldfish_dma_unmap(struct goldfish_dma_context* cxt) {
    if (cxt->mapped_addr) {
        munmap((void *)cxt->mapped_addr, cxt->size);
    }

    android_goldfish_dma_ops.remove_buffer(cxt->mapped_addr);

    cxt->mapped_addr = 0;
    cxt->size = 0;

    return 0;
}

void goldfish_dma_write(struct goldfish_dma_context* cxt,
                        const void* to_write,
                        uint32_t sz) {
    memcpy(
        reinterpret_cast<void*>(cxt->mapped_addr),
        to_write,
        sz);
}

void goldfish_dma_free(goldfish_dma_context* cxt) {
    (void)cxt;
}

uint64_t goldfish_dma_guest_paddr(const struct goldfish_dma_context* cxt) {
    return reinterpret_cast<uint64_t>(cxt->mapped_addr);
}

void goldfish_dma_ping(const struct goldfish_dma_context* cxt) {
    android_goldfish_dma_ops.ping(cxt->mapped_addr);
}

void goldfish_dma_xfer_write(
    const struct goldfish_dma_context* cxt,
    uint64_t ring_phys_addr,
    uint64_t ring_buffer_phys_addr,
    uint64_t ring_buffer_size,
    const uint8_t* data,
    uint32_t size) {


    ring_buffer *r = reinterpret_cast<ring_buffer *>(ring_phys_addr);
    uint8_t* buf = reinterpret_cast<uint8_t*>(ring_buffer_phys_addr);
    ring_buffer_view v;
    ring_buffer_init_view_only(&v, buf, ring_buffer_size);

    uint32_t chunkSize = 31 * 4096;
    uint32_t bytesProcessed = 0;
    uint8_t* src = (uint8_t*)data;

    while (bytesProcessed < size) {
        if (size - bytesProcessed < chunkSize) {
            chunkSize = size - bytesProcessed;
        }

        ring_buffer_write_fully(r, &v, &chunkSize, sizeof(uint32_t));
        ring_buffer_write_fully(r, &v, src + bytesProcessed, chunkSize);
        goldfish_dma_ping(cxt);
        bytesProcessed += chunkSize;
    }

}

void goldfish_dma_xfer_read(
    const struct goldfish_dma_context* cxt,
    uint64_t ring_phys_addr,
    uint64_t ring_buffer_phys_addr,
    uint64_t ring_buffer_size,
    uint8_t* data,
    uint32_t size) {

    ring_buffer *r = reinterpret_cast<ring_buffer *>(ring_phys_addr);
    uint8_t* buf = reinterpret_cast<uint8_t*>(ring_buffer_phys_addr);
    ring_buffer_view v;
    ring_buffer_init_view_only(&v, buf, ring_buffer_size);
    ring_buffer_read_fully(r, &v, data, size);
}


