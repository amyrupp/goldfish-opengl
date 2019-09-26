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

#include "android/base/threads/AndroidFunctorThread.h"
#include "android/base/synchronization/AndroidMessageChannel.h"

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

using android::base::guest::FunctorThread;
using android::base::guest::MessageChannel;

class DriverThread {
public:
    DriverThread(GoldfishAddressSpaceGraphics* asg) :
        m_asg(asg),
        mThread([this] { threadFunc(); }) { mThread.start(); }

    ~DriverThread() {
        stop();
        mThread.wait();
    }

    void commitBufferAndReadFully(
        unsigned char* driverWriteBuf,
        size_t writeSize,
        unsigned char* driverReadBuf,
        unsigned char* userReadBuf,
        size_t totalReadSize,
        size_t* readInOut,
        size_t* readLeftInOut) {

        Message msg = {
            Command::CommitBufferAndReadFully,
            driverWriteBuf, writeSize,
            driverReadBuf, userReadBuf, totalReadSize,
            totalReadSize ? *readInOut : 0,
            totalReadSize ? *readLeftInOut : 0,
        };

        mMessages.send(msg);
        mReturnMessages.receive(&msg);

        if (!totalReadSize) return;

        mReturnMessages.receive(&msg);
        *readInOut = msg.read;
        *readLeftInOut = msg.readLeft;
    }
private:
    enum Command {
        Stop = 0,
        CommitBufferAndReadFully = 1,
    };

    struct Message {
        Command cmd;
        unsigned char* writeBuf;
        size_t writeSize;
        unsigned char* driverReadBuf;
        unsigned char* userReadBuf;
        size_t readSize;
        size_t read;
        size_t readLeft;
    };

    void threadFunc() {
        Message msg;
        while (!mExiting) {
            mMessages.receive(&msg);
            mReturnMessages.send(msg);

            switch (msg.cmd) {
                case Command::Stop:
                    mExiting = true;
                    return;
                case Command::CommitBufferAndReadFully:
                    commitBufferAndReadFullyImpl(
                        msg.writeBuf, msg.writeSize,
                        msg.driverReadBuf, msg.userReadBuf, msg.readSize,
                        &msg.read, &msg.readLeft);
                    if (msg.readSize) mReturnMessages.send(msg);
                    break;
            }
        }
    }

    void stop() {
        Message msg = { Command::Stop };
        mMessages.send(msg);
        mReturnMessages.receive(&msg);
    }

    void commitBufferAndReadFullyImpl(
        unsigned char* driverWriteBuf,
        size_t writeSize,
        unsigned char* driverReadBuf,
        unsigned char* userReadBuf,
        size_t totalReadSize,
        size_t* readInOut,
        size_t* readLeftInOut) {

        size_t readSoFar = *readInOut;
        size_t readLeftSoFar = *readLeftInOut;
    
        if (!userReadBuf) {
            if (totalReadSize > 0) {
                ALOGE("AddressSpaceStream::commitBufferAndReadFully failed, userReadBuf=NULL, totalReadSize %zu, lethal"
                        " error, exiting.", totalReadSize);
                abort();
            }
            if (!writeSize) {
                return;
            }
        }
    
        // Advance buffered read if not yet consumed.
        size_t remaining = totalReadSize;
        size_t bufferedReadSize = readLeftSoFar < remaining ? readLeftSoFar : remaining;

        if (bufferedReadSize) {
            memcpy(userReadBuf, driverReadBuf + (readSoFar - readLeftSoFar), bufferedReadSize);
            remaining -= bufferedReadSize;
            readLeftSoFar -= bufferedReadSize;
        }
    
        // Early out if nothing left to do.
        if (!writeSize && !remaining) {
            *readInOut = readSoFar;
            *readLeftInOut = readLeftSoFar;
            return;
        }
    
        // fprintf(stderr, "%s:%d first transfer. writeSize: %zu. 0x%llx\n", __func__, __LINE__, writeSize,
        //         *(unsigned long long*)(m_buf + kWriteOffset));
        // for (uint32_t i = 0; i < writeSize; ++i) {
        //     fprintf(stderr, "0x%x ", *((char*)(m_buf + kWriteOffset) + i));
        // }
        // fprintf(stderr, "\n");
        m_asg->transfer(
            driverWriteBuf, writeSize, 0, 0);
        // fprintf(stderr, "%s:%d first transfer done\n", __func__, __LINE__);
    
        // Now done writing. Early out if no reading left to do.
        if (!remaining) {
            *readInOut = readSoFar;
            *readLeftInOut = readLeftSoFar;
            return;
        }
    
        // Read up to kReadSize bytes if all buffered read has been consumed.
        size_t maxRead = readLeftSoFar ? 0 : kReadSize;
    
        ssize_t actual = 0;
    
        if (maxRead) {
        // fprintf(stderr, "%s:%d first read\n", __func__, __LINE__);
            actual = m_asg->transfer(
                0, 0, driverReadBuf, maxRead);
        // fprintf(stderr, "%s:%d first read done\n", __func__, __LINE__);
    
            // Updated buffered read size.
            if (actual > 0) {
                readSoFar = readLeftSoFar = actual;
            }
    
            if (actual == 0) {
                ALOGD("%s: end of pipe", __FUNCTION__);
                return;
            }
        }
    
        // Consume buffered read and read more if necessary.
        while (remaining) {
            bufferedReadSize = readLeftSoFar < remaining ? readLeftSoFar : remaining;
            if (bufferedReadSize) {
                memcpy(userReadBuf + (totalReadSize - remaining),
                       driverReadBuf + (readSoFar - readLeftSoFar),
                       bufferedReadSize);
                remaining -= bufferedReadSize;
                readLeftSoFar -= bufferedReadSize;
                continue;
            }
    
        // fprintf(stderr, "%s:%d 2nd read\n", __func__, __LINE__);
            actual = m_asg->transfer(
                0, 0, driverReadBuf, kReadSize);
        // fprintf(stderr, "%s:%d 2nd read done\n", __func__, __LINE__);
    
            if (actual == 0) {
                ALOGD("%s: Failed reading from pipe: %d", __FUNCTION__,  errno);
                return;
            }
    
            if (actual > 0) {
                readSoFar = readLeftSoFar = actual;
                continue;
            }
        }
    
        *readInOut = readSoFar;
        *readLeftInOut = readLeftSoFar;
        return;
    }


    GoldfishAddressSpaceGraphics* m_asg;
    FunctorThread mThread;
    bool mExiting = false;
    MessageChannel<Message, 1> mMessages;
    MessageChannel<Message, 1> mReturnMessages;
};

AddressSpaceStream::AddressSpaceStream(GoldfishAddressSpaceGraphics* asg) :
    IOStream(asg->writeStepSize()),
    m_as_graphics(asg),
    // m_driverThread(new DriverThread(asg)),
    m_driverThread(0),
    m_bufsize(asg->writeStepSize()),
    m_usingBufferB(false),
    m_buf(0),
    m_bufA(0),
    m_bufB(0),
    m_readBuf(0),
    m_read(0),
    m_readLeft(0),
    m_writePos(0),
    m_tmpBuf(0),
    m_tmpBufSize(0),
    m_tmpBufXferSize(0),
    m_usingTmpBuf(0) {
    if (!m_as_graphics) {
        ALOGE("%s: could not create address space gfx device\n", __func__);
        abort();
    }
    m_as_graphics->connectConsumer();
}

AddressSpaceStream::~AddressSpaceStream() {
    delete m_driverThread;
    m_as_graphics->destroyConsumer();
    if (m_as_graphics) delete m_as_graphics;
    if (m_readBuf) free(m_readBuf);
    if (m_tmpBuf) free(m_tmpBuf);
}

size_t AddressSpaceStream::idealAllocSize(size_t len) {
    if (len > 8192) return len;
    return 8192;
}

void *AddressSpaceStream::allocBuffer(size_t minSize)
{
    if (m_as_graphics->ptrsAndSizesMode()) {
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
    } else {
        size_t allocSize = (m_bufsize < minSize ? minSize : m_bufsize);
        if (!m_buf) {
            m_bufA = (unsigned char*)malloc(allocSize);
            m_bufB = (unsigned char*)malloc(allocSize);
            if (m_usingBufferB) {
                m_buf = m_bufB;
            } else {
                m_bufA = (unsigned char*)malloc(allocSize);
                m_bufB = (unsigned char*)malloc(allocSize);
                m_buf = m_bufA;
            }
        }
        else if (m_bufsize < allocSize) {
            fprintf(stderr, "%s: realloc to %zu********************************************************************************\n", __func__, allocSize);
            m_bufA = (unsigned char *)realloc(m_bufA, allocSize);
            m_bufB = (unsigned char *)realloc(m_bufB, allocSize);
            unsigned char *p;
            if (m_usingBufferB) {
                p = m_bufB;
            } else {
                p = m_bufA;
            }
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
    // fprintf(stderr, "%s: call. %zu********************************************************************************\n", __func__, len);
    m_as_graphics->writeFully(buf, len);
    // assume buffer flushed already
    // void* myBuf = allocBuffer(len);    
    // memcpy(myBuf, buf, len);
    // commitBuffer(len);
    return 0;
}

const unsigned char *AddressSpaceStream::readFully(void *buf, size_t len)
{
    return commitBufferAndReadFully(0, buf, len);
}

const unsigned char *AddressSpaceStream::commitBufferAndReadFully(size_t writeSize, void *userReadBufPtr, size_t totalReadSize) {

    if (m_as_graphics->ptrsAndSizesMode()) {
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
    } else {
        return commitBufferAndReadFully_prev(writeSize, userReadBufPtr, totalReadSize);
    }

    // m_driverThread->commitBufferAndReadFully(
    //     m_buf + kWriteOffset, writeSize, m_buf,
    //     (unsigned char*)userReadBufPtr, totalReadSize, &m_read, &m_readLeft);

    // if (!totalReadSize) {
    //     switchBuffer();
    // }

    // return (unsigned char*)(userReadBufPtr);
}

void AddressSpaceStream::switchWritePos() {
    m_writePos += m_as_graphics->writeStepSize();
    if (m_writePos == m_as_graphics->writeBufferSize()) {
        m_writePos = 0;
    }
}

void AddressSpaceStream::switchBuffer() {
    m_usingBufferB = !m_usingBufferB;

    if (m_usingBufferB) {
        m_buf = m_bufB;
    } else {
        m_buf = m_bufA;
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
const unsigned char *AddressSpaceStream::commitBufferAndReadFully_prev(size_t writeSize, void *userReadBufPtr, size_t totalReadSize) {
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
