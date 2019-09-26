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
#include "AddressSpaceStream.h"

#if PLATFORM_SDK_VERSION < 26
#include <cutils/log.h>
#else
#include <log/log.h>
#endif
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

static const size_t kReadSize = 512 * 1024;
static const size_t kWriteOffset = kReadSize;

static const size_t kBufSize = 16384;

AddressSpaceStream::AddressSpaceStream() :
    IOStream(kBufSize),
    m_as_graphics(new GoldfishAddressSpaceGraphics),
    m_bufsize(kBufSize),
    m_buf(0),
    m_read(0),
    m_readLeft(0) {
    if (!m_as_graphics) {
        ALOGE("%s: could not create address space gfx device\n", __func__);
        abort();
    }
    m_as_graphics->connectConsumer();
}

AddressSpaceStream::~AddressSpaceStream() {
    m_as_graphics->destroyConsumer();
    if (m_as_graphics) delete m_as_graphics;
}

void *AddressSpaceStream::allocBuffer(size_t minSize)
{
    // Add dedicated read buffer space at the front of the buffer.
    minSize += kReadSize;

    size_t allocSize = (m_bufsize < minSize ? minSize : m_bufsize);
    if (!m_buf) {
        m_buf = (unsigned char *)malloc(allocSize);
    }
    else if (m_bufsize < allocSize) {
        unsigned char *p = (unsigned char *)realloc(m_buf, allocSize);
        if (p != NULL) {
            m_buf = p;
            m_bufsize = allocSize;
        } else {
            ERR("realloc (%zu) failed\n", allocSize);
            free(m_buf);
            m_buf = NULL;
            m_bufsize = 0;
        }
    }

    return m_buf + kWriteOffset;
};

int AddressSpaceStream::commitBuffer(size_t size)
{
    if (size == 0) return 0;
    return writeFully(m_buf + kWriteOffset, size);
}

int AddressSpaceStream::writeFully(const void *buf, size_t len)
{
    m_as_graphics->transfer(buf, len, 0, 0);
    return 0;
}

const unsigned char *AddressSpaceStream::readFully(void *buf, size_t len)
{
    return commitBufferAndReadFully(0, buf, len);
}

const unsigned char *AddressSpaceStream::commitBufferAndReadFully(size_t writeSize, void *userReadBufPtr, size_t totalReadSize) {

    unsigned char* userReadBuf = static_cast<unsigned char*>(userReadBufPtr);

    if (!valid()) return NULL;

    if (!userReadBuf) {
        if (totalReadSize > 0) {
            ALOGE("AddressSpaceStream::commitBufferAndReadFully failed, userReadBuf=NULL, totalReadSize %zu, lethal"
                    " error, exiting.", totalReadSize);
            abort();
        }
        if (!writeSize) {
            return NULL;
        }
    }

    // Advance buffered read if not yet consumed.
    size_t remaining = totalReadSize;
    size_t bufferedReadSize = m_readLeft < remaining ? m_readLeft : remaining;
    if (bufferedReadSize) {
        memcpy(userReadBuf, m_buf + (m_read - m_readLeft), bufferedReadSize);
        remaining -= bufferedReadSize;
        m_readLeft -= bufferedReadSize;
    }

    // Early out if nothing left to do.
    if (!writeSize && !remaining) {
        return userReadBuf;
    }

    // fprintf(stderr, "%s:%d first transfer. writeSize: %zu. 0x%llx\n", __func__, __LINE__, writeSize,
    //         *(unsigned long long*)(m_buf + kWriteOffset));
    // for (uint32_t i = 0; i < writeSize; ++i) {
    //     fprintf(stderr, "0x%x ", *((char*)(m_buf + kWriteOffset) + i));
    // }
    // fprintf(stderr, "\n");
    m_as_graphics->transfer(
        m_buf + kWriteOffset, writeSize, 0, 0);
    // fprintf(stderr, "%s:%d first transfer done\n", __func__, __LINE__);

    // Now done writing. Early out if no reading left to do.
    if (!remaining) {
        return userReadBuf;
    }

    // Read up to kReadSize bytes if all buffered read has been consumed.
    size_t maxRead = m_readLeft ? 0 : kReadSize;

    ssize_t actual = 0;

    if (maxRead) {
    // fprintf(stderr, "%s:%d first read\n", __func__, __LINE__);
        actual = m_as_graphics->transfer(
            0, 0, m_buf, maxRead);
    // fprintf(stderr, "%s:%d first read done\n", __func__, __LINE__);

        // Updated buffered read size.
        if (actual > 0) {
            m_read = m_readLeft = actual;
        }

        if (actual == 0) {
            ALOGD("%s: end of pipe", __FUNCTION__);
            return NULL;
        }
    }

    // Consume buffered read and read more if necessary.
    while (remaining) {
        bufferedReadSize = m_readLeft < remaining ? m_readLeft : remaining;
        if (bufferedReadSize) {
            memcpy(userReadBuf + (totalReadSize - remaining),
                   m_buf + (m_read - m_readLeft),
                   bufferedReadSize);
            remaining -= bufferedReadSize;
            m_readLeft -= bufferedReadSize;
            continue;
        }

    // fprintf(stderr, "%s:%d 2nd read\n", __func__, __LINE__);
        actual = m_as_graphics->transfer(
            0, 0, m_buf, kReadSize);
    // fprintf(stderr, "%s:%d 2nd read done\n", __func__, __LINE__);

        if (actual == 0) {
            ALOGD("%s: Failed reading from pipe: %d", __FUNCTION__,  errno);
            return NULL;
        }

        if (actual > 0) {
            m_read = m_readLeft = actual;
            continue;
        }
    }

    return userReadBuf;
}

const unsigned char *AddressSpaceStream::read( void *buf, size_t *inout_len)
{
    //DBG(">> AddressSpaceStream::read %d\n", *inout_len);
    if (!valid()) return NULL;
    if (!buf) {
      ERR("AddressSpaceStream::read failed, buf=NULL");
      return NULL;  // do not allow NULL buf in that implementation
    }

    int n = -1;

    {
        char* p = (char *)buf;
        int ret = 0;
        size_t len = *inout_len;
        while(len > 0) {
            int res = m_as_graphics->transfer(0, 0, p, len);
            if (res > 0) {
                p += res;
                ret += res;
                len -= res;
                continue;
            }
            if (res == 0) { /* EOF */
                 break;
            }

            continue;
        }
        n = ret;
    }

    if (n > 0) {
        *inout_len = n;
        return (const unsigned char *)buf;
    }

    return NULL;
}
