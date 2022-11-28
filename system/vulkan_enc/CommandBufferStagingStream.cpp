/*
* Copyright (C) 2021 The Android Open Source Project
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
#include "CommandBufferStagingStream.h"

#if PLATFORM_SDK_VERSION < 26
#include <cutils/log.h>
#else
#include <log/log.h>
#endif
#include <cutils/properties.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <vector>

static const size_t kReadSize = 512 * 1024;
static const size_t kWriteOffset = kReadSize;
// metadata used to synchronize read/writes to aux memory between host and guest
static const int kAuxMemoryMetadataSize = 8;

CommandBufferStagingStream::CommandBufferStagingStream(Alloc&& alloc, Free&& freeFn) :
    IOStream(1048576), m_alloc(alloc), m_free(freeFn), m_useCustomAlloc(false), m_buf(nullptr), m_size(1048576), m_writePos(0) { 
        if (!alloc || !freeFn) {
            // no custom allocators provided; use malloc/free/realloc
            m_alloc = [](size_t size) {
                return malloc(size);
            };

            m_free = [](void* ptr) {
                free(ptr);
            };

            m_realloc = [](void* ptr, size_t size) {
                 return realloc(ptr, size);
            };
        } else {
            m_useCustomAlloc = true;
            m_realloc = [&](void*ptr, size_t size) {
                size_t toCopySize = m_writePos  + kAuxMemoryMetadataSize;

                unsigned char* copySrc = (unsigned char *)ptr - kAuxMemoryMetadataSize;

                std::vector<unsigned char> tmp(toCopySize);
                memcpy(tmp.data(), copySrc, toCopySize);
                m_free(copySrc);

                void* newBuf = m_alloc(size + kAuxMemoryMetadataSize);
                memcpy(newBuf, tmp.data(), toCopySize);
                return newBuf;
            };
        }
}

CommandBufferStagingStream::~CommandBufferStagingStream() { flush(); if (m_buf) free(m_buf); }

size_t CommandBufferStagingStream::idealAllocSize(size_t len) {
    if (len > 1048576) return len;
    return 1048576;
}

void *CommandBufferStagingStream::allocBuffer(size_t minSize) {
    size_t allocSize =
        (1048576 < minSize ? minSize : 1048576);

    const size_t metadataSize =
        (m_useCustomAlloc ? kAuxMemoryMetadataSize : 0);

    //TODO: add sync here
    // read metadata to see if it is set to 0
    // host will set it to 0

    // Initial case: blank
    if (!m_buf) {
        const size_t finalAllocSize = allocSize + metadataSize;
        m_buf = (unsigned char *)m_alloc(finalAllocSize);
        m_buf += metadataSize;
        m_size = allocSize;
        // set metadata to 0
        memset(m_buf - metadataSize, 0x0, sizeof(uint32_t));
    }

    // Calculate remaining
    size_t remaining = m_size - m_writePos;

    if (remaining < allocSize) {
        size_t newAllocSize = m_size * 2 + allocSize;
        m_buf = (unsigned char *)m_realloc(m_buf, newAllocSize);
        m_buf += metadataSize;
        m_size = newAllocSize;
        return (void*)(m_buf + m_writePos);

    }

    return (void*)(m_buf + m_writePos);
}

int CommandBufferStagingStream::commitBuffer(size_t size)
{
    m_writePos += size;
    return 0;
}

const unsigned char *CommandBufferStagingStream::readFully(void*, size_t) {
    // Not supported
    ALOGE("CommandBufferStagingStream::%s: Fatal: not supported\n", __func__);
    abort();
    return nullptr;
}

const unsigned char *CommandBufferStagingStream::read(void*, size_t*) {
    // Not supported
    ALOGE("CommandBufferStagingStream::%s: Fatal: not supported\n", __func__);
    abort();
    return nullptr;
}

int CommandBufferStagingStream::writeFully(const void*, size_t)
{
    // Not supported
    ALOGE("CommandBufferStagingStream::%s: Fatal: not supported\n", __func__);
    abort();
    return 0;
}

const unsigned char *CommandBufferStagingStream::commitBufferAndReadFully(
    size_t, void *, size_t) {

    // Not supported
    ALOGE("CommandBufferStagingStream::%s: Fatal: not supported\n", __func__);
    abort();
    return nullptr;
}

void CommandBufferStagingStream::getWritten(unsigned char** bufOut, size_t* sizeOut) {
    *bufOut = m_buf;
    *sizeOut = m_writePos;
}

void CommandBufferStagingStream::reset() {
    m_writePos = 0;
    IOStream::rewind();
}
