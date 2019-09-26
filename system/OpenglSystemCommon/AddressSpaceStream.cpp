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

AddressSpaceStream::AddressSpaceStream() {
    IOStream(writeStepSize),
    m_writePos(0),

    m_buf(0),
    m_bufsize(writeStepSize),

    m_tmpBuf(0),
    m_tmpBufSize(0),
    m_tmpBufXferSize(0),
    m_usingTmpBuf(0),

    m_readBuf(0),
    m_read(0),
    m_readLeft(0) {
}

AddressSpaceStream::~AddressSpaceStream() {
    if (m_readBuf) free(m_readBuf);
    if (m_tmpBuf) free(m_tmpBuf);
}

size_t AddressSpaceStream::idealAllocSize(size_t len) {
    if (len > 8192) return len;
    return 8192;
}

void *AddressSpaceStream::allocBuffer(size_t minSize) {
    if (!m_buf) {
        m_buf = m_as_graphics->writeBufferPtr();
        m_bufsize = m_as_graphics->writeStepSize();
        m_readBuf = (unsigned char*)malloc(kReadSize);
    }

    size_t allocSize = (m_bufsize < minSize ? minSize : m_bufsize);
    if (m_bufsize < allocSize) {
        ALOGD("%s: oops. wanted %zu have %zu\n", __func__,
                allocSize, m_bufsize);
        // abort();
        if (!m_tmpBuf) {
            m_tmpBufSize = allocSize * 2;
            m_tmpBuf = (unsigned char*)malloc(m_tmpBufSize);
        }

        if (m_tmpBufSize < allocSize) {
            m_tmpBufSize = allocSize * 2;
            m_tmpBuf = (unsigned char*)realloc(m_tmpBuf, m_tmpBufSize);
        }

        if (!m_usingTmpBuf) {
            flush();
        }

        m_usingTmpBuf = true;
        m_tmpBufXferSize = allocSize;
        m_as_graphics->onStreamAlloc();
        return m_tmpBuf;
    } else {
        if (m_usingTmpBuf) {
            writeFully(m_tmpBuf, m_tmpBufXferSize);
            m_usingTmpBuf = false;
            m_tmpBufXferSize = 0;
        }
        m_as_graphics->onStreamAlloc();
        return m_buf + m_writePos;
    }
};

int AddressSpaceStream::commitBuffer(size_t size)
{
    if (size == 0) return 0;

    if (m_usingTmpBuf) {
        writeFully(m_tmpBuf, m_tmpBufXferSize);
        m_tmpBufXferSize = 0;
        m_usingTmpBuf = false;
        return 0;
    } else {
        commitBufferAndReadFully(size, 0, 0);
        return 0;
    }
}

// TODO: DMA
int AddressSpaceStream::writeFully(const void *buf, size_t len)
{
    m_as_graphics->writeFully(buf, len);
    return 0;
}

const unsigned char *AddressSpaceStream::readFully(void *buf, size_t len)
{
    return commitBufferAndReadFully(0, buf, len);
}

const unsigned char *AddressSpaceStream::commitBufferAndReadFully(size_t writeSize, void *userReadBufPtr, size_t totalReadSize) {
    if (m_usingTmpBuf) {
        writeFully(m_tmpBuf, writeSize);
        m_usingTmpBuf = false;
        m_tmpBufXferSize = 0;
        const unsigned char* res = commitBufferAndReadFully_ptrsSizes(0, userReadBufPtr, totalReadSize);
        return res;
    } else {
        const unsigned char* res = commitBufferAndReadFully_ptrsSizes(writeSize, userReadBufPtr, totalReadSize);
        if (!totalReadSize) {
            switchWritePos();
        } 
        return res;
    }
}

void AddressSpaceStream::switchWritePos() {
    m_writePos += m_as_graphics->writeStepSize();
    if (m_writePos == m_as_graphics->writeBufferSize()) {
        m_writePos = 0;
    }
}

const unsigned char *AddressSpaceStream::commitBufferAndReadFully_ptrsSizes(size_t writeSize, void *userReadBufPtr, size_t totalReadSize) {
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
        memcpy(userReadBuf, m_readBuf + (m_read - m_readLeft), bufferedReadSize);
        remaining -= bufferedReadSize;
        m_readLeft -= bufferedReadSize;
    }

    // Early out if nothing left to do.
    if (!writeSize && !remaining) {
        return userReadBuf;
    }

    m_as_graphics->transfer2(
        m_writePos /* m_buf */, writeSize, 0, 0);

    // Now done writing. Early out if no reading left to do.
    if (!remaining) {
        return userReadBuf;
    }

    // Read up to kReadSize bytes if all buffered read has been consumed.
    size_t maxRead = m_readLeft ? 0 : kReadSize;

    ssize_t actual = 0;

    if (maxRead) {
    // fprintf(stderr, "%s:%d first read\n", __func__, __LINE__);
        actual = m_as_graphics->transfer2(
            0, 0, m_readBuf, maxRead);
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
                   m_readBuf + (m_read - m_readLeft),
                   bufferedReadSize);
            remaining -= bufferedReadSize;
            m_readLeft -= bufferedReadSize;
            continue;
        }

        actual = m_as_graphics->transfer2(
            0, 0, m_readBuf, kReadSize);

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
    ALOGE("%s: Not uspported\n", __func__);
    abort();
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
