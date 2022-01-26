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

static void* sDefaultAlloc(size_t size) { return malloc(size); }
static void sDefaultFree(void* ptr) { free(ptr); }

static const int kAuxMemoryMetadataSize = 8;

CommandBufferStagingStream::CommandBufferStagingStream() :
    IOStream(1048576), m_size(1048576), m_buf(nullptr), m_writePos(0), m_alloc(sDefaultAlloc), m_free(sDefaultFree) { }

CommandBufferStagingStream::~CommandBufferStagingStream() { flush();
    // if (m_buf) m_free(m_buf);
}

void CommandBufferStagingStream::clearAllocFree() {
    m_alloc = sDefaultAlloc;
    m_free = sDefaultFree;
    m_isUsingCustomAlloc = false;
}

size_t CommandBufferStagingStream::idealAllocSize(size_t len) {
    if (len > 1048576) return len;
    return 1048576;
}

void *CommandBufferStagingStream::allocBuffer(size_t minSize) {
    size_t allocSize =
        (1048576 < minSize ? minSize : 1048576);

    size_t metadataSize =
        (m_isUsingCustomAlloc ? kAuxMemoryMetadataSize : 0);

    size_t hostWaits = 0;
    if (m_isUsingCustomAlloc && m_writePos == 0 && m_buf) {
        uint32_t* metadataStart = (uint32_t*)(m_buf - kAuxMemoryMetadataSize);
        // we just reset the buffer but it's possible the host is still reading.
        while (__atomic_load_n(metadataStart, __ATOMIC_ACQUIRE) != 0x0) {
            ++hostWaits;
            usleep(10);
            if (hostWaits > 1000) {
                ALOGD("%s: warning, stalled on host decoding on this command buffer stream\n",
                      __func__);
            }
        }
    }

    // Initial case: blank
    if (!m_buf) {
        size_t finalAllocSize = allocSize + metadataSize;
        m_buf = (unsigned char *)m_alloc(finalAllocSize) + metadataSize;
        m_size = allocSize;
        memset(m_buf - metadataSize, 0x0, sizeof(uint32_t));
    } else {

        // Calculate remaining
        size_t remaining = m_size - m_writePos;

        if (remaining < allocSize) {
            size_t newAllocSize = m_size * 2 + allocSize;
            // realloc
            {
                size_t toCopy = m_writePos + metadataSize;

                unsigned char* copySrc = m_buf - metadataSize;

                std::vector<unsigned char> tmp(toCopy);
                memcpy(tmp.data(), copySrc, toCopy);
                m_free(copySrc);

                void* newBuf = m_alloc(newAllocSize + metadataSize);
                memcpy(newBuf, tmp.data(), toCopy);
                m_buf = (unsigned char*)newBuf + metadataSize;
            }
            m_size = newAllocSize;
        }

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

void CommandBufferStagingStream::markFlushing() {
    if (!m_isUsingCustomAlloc) return;
    uint32_t* metadataStart = (uint32_t*)(m_buf - kAuxMemoryMetadataSize);
    __atomic_store_n(metadataStart, 0x1, __ATOMIC_RELEASE);
}

