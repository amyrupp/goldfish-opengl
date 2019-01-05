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
#include "QemuPipeStream.h"

#include "android/base/ring_buffer.h"
#include "goldfish_dma.h"

struct SharedMemoryCommandInfo {
    goldfish_dma_context* dmaContext;
    goldfish_dma_context* dmaBufferContext;
    ring_buffer* ring;
    void* buffer;
    ring_buffer_view ringBufferView;
    uint64_t addr;
    uint64_t bufferAddr;
};

#include <cutils/log.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include <sys/time.h>

#define PIPE_STREAM_DEBUG 0

#if PIPE_STREAM_DEBUG
#define D(fmt,...) ALOGD("%s:%d " fmt, __func__, __LINE__, ##__VA_ARGS__);
#else
#define D(fmt,...)
#endif

uint64_t curr_time_us() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000000 + tv.tv_usec;
}

QemuPipeStream::QemuPipeStream(size_t bufSize) :
    IOStream(bufSize),
    m_sock((QEMU_PIPE_HANDLE)(-1)),
    m_bufsize(bufSize),
    m_buf(NULL),
    m_toHostRingBuffer(NULL),
    m_toHostRingBufferView(NULL),
    m_fromHostRingBuffer(NULL),
    m_fromHostRingBufferView(NULL),
    m_sharedMemoryCommandContext(NULL),
    m_startSharedMemoryCommands(NULL),
    m_restartingSharedMemoryCommands(false),
    m_firstSharedMemoryStart(true),
    m_sharedMemoryActive(false),
    m_sharedMemoryHangingUp(false)
{
}

QemuPipeStream::QemuPipeStream(QEMU_PIPE_HANDLE sock, size_t bufSize) :
    IOStream(bufSize),
    m_sock(sock),
    m_bufsize(bufSize),
    m_buf(NULL)
{
}

QemuPipeStream::~QemuPipeStream()
{
        // ALOGD("%s: BEGIN QEMU PIPE CLOSE\n", __func__);
    if (valid()) {

        // ALOGD("%s: IS VALID\n", __func__);
        if (m_sharedMemoryActive) {
            m_endSharedMemoryCommands(m_sharedMemoryCommandContext);
            D("waiting for consumer hangup");
            flush();
            ring_buffer_producer_wait_hangup(m_toHostRingBuffer);
            D("consumer hung up");
            m_sharedMemoryHangingUp = true;
            m_sharedMemoryActive = false;
        }

        flush();
        // ALOGD("%s: QEMU PIPE CLOSE\n", __func__);
        qemu_pipe_close(m_sock);
        // ALOGD("%s: QEMU PIPE CLOSE done\n", __func__);
    } else {
        // ALOGD("%s: NOT VALID\n", __func__);

    }
    if (m_buf != NULL) {
        free(m_buf);
    }
}


int QemuPipeStream::connect(void)
{
    m_sock = qemu_pipe_open("opengles");
    if (!valid()) {
        ALOGE("%s: failed to connect to opengles pipe", __FUNCTION__);
        qemu_pipe_print_error(m_sock);
        return -1;
    }
    return 0;
}

void QemuPipeStream::prepareEncode() {
    restartSharedMemoryCommands();
}

void *QemuPipeStream::allocBuffer(size_t minSize)
{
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

    return m_buf;
};

int QemuPipeStream::commitBuffer(size_t size)
{
    return writeFully(m_buf, size);
}

int QemuPipeStream::writeFully(const void *buf, size_t len)
{
    //DBG(">> QemuPipeStream::writeFully %d\n", len);
    if (!valid()) return -1;
    if (!buf) {
       if (len>0) {
            // If len is non-zero, buf must not be NULL. Otherwise the pipe would be
            // in a corrupted state, which is lethal for the emulator.
           ERR("QemuPipeStream::writeFully failed, buf=NULL, len %zu,"
                   " lethal error, exiting", len);
           abort();
       }
       return 0;
    }

    if (m_restartingSharedMemoryCommands || !m_sharedMemoryActive) {
        D("GUEST pipe writing %zu", len);
        size_t res = len;
        int retval = 0;

        while (res > 0) {
            ssize_t stat = qemu_pipe_write(m_sock, (const char *)(buf) + (len - res), res);
            if (stat > 0) {
                res -= stat;
                continue;
            }
            if (stat == 0) { /* EOF */
                ERR("QemuPipeStream::writeFully failed: premature EOF\n");
                retval = -1;
                break;
            }
            if (qemu_pipe_try_again()) {
                continue;
            }
            retval =  stat;
            ERR("QemuPipeStream::writeFully failed: %s, lethal error, exiting.\n",
                    strerror(errno));
            abort();
        }
        //DBG("<< QemuPipeStream::writeFully %d\n", len );
        return retval;
    } else {
        if (!len) return 0;

        // ALOGD("%s: send via xfer ioctl\n", __func__);
        uint64_t yield_start_us = curr_time_us();

        uint32_t chunkSize = 31 * 4096;
        uint32_t bytesProcessed = 0;
        uint8_t* src = (uint8_t*)buf;

        while (bytesProcessed < len) {
            if (len - bytesProcessed < chunkSize) {
                chunkSize = len - bytesProcessed;
            }

            // Ring buffer, but with no contention
            ring_buffer_write_fully(m_toHostRingBuffer, m_toHostRingBufferView, &chunkSize, sizeof(uint32_t));
            ring_buffer_write_fully(m_toHostRingBuffer, m_toHostRingBufferView, src + bytesProcessed, chunkSize);
            goldfish_dma_ping(m_toHostDmaContext);
            bytesProcessed += chunkSize;
        }

        // goldfish_dma_xfer_write(
        //     m_toHostDmaContext,
        //     m_toHostRingAddr,
        //     m_toHostRingBufferAddr,
        //     32 * 4096,
        //     (const uint8_t*)buf, len);

        // goldfish_dma_ping(m_toHostDmaContext);
        uint64_t ping_end_us = curr_time_us();

        // ring_buffer_write_fully(m_toHostRingBuffer, m_toHostRingBufferView, &len, sizeof(uint32_t));
        // ring_buffer_write_fully(m_toHostRingBuffer, m_toHostRingBufferView, buf, len);
        uint64_t yield_end_us = curr_time_us();
        mSentBytes += (4 + len);
        mPingTime += (ping_end_us - yield_start_us);
        mYieldTime += (yield_end_us - yield_start_us);

        if (yield_end_us - mLastStatsReportTime > 1000000) {
            ALOGD("%s: over last second, time pinging: %f yielding: %f ms and %f mb. est. rate: %f mb/s\n", __func__,
                  mPingTime / 1000.0f,
                  mYieldTime / 1000.0f,
                  mSentBytes / 1048576.0f,
                  (float)mSentBytes / (float)mYieldTime);
            mSentBytes = 0;
            mPingTime = 0;
            mYieldTime = 0;
            mLastStatsReportTime = yield_end_us;
        }
        return 0;
    }
}

QEMU_PIPE_HANDLE QemuPipeStream::getSocket() const {
    return m_sock;
}

const unsigned char *QemuPipeStream::readFully(void *buf, size_t len)
{
    //DBG(">> QemuPipeStream::readFully %d\n", len);
    if (!valid()) return NULL;
    if (!buf) {
        if (len > 0) {
            // If len is non-zero, buf must not be NULL. Otherwise the pipe would be
            // in a corrupted state, which is lethal for the emulator.
            ERR("QemuPipeStream::readFully failed, buf=NULL, len %zu, lethal"
                    " error, exiting.", len);
            abort();
        }
        return NULL;  // do not allow NULL buf in that implementation
    }

    if (m_fromHostRingBuffer && m_sharedMemoryActive) {
        // ALOGD("GUEST read fully %zu bytes with ring write read pos %u %u", len, m_fromHostRingBuffer->write_pos, m_fromHostRingBuffer->read_pos);
        ring_buffer_read_fully(m_fromHostRingBuffer, m_fromHostRingBufferView, buf, len);
        // ALOGD("GUEST read fully done");
    } else {
        D("GUEST read fully %zu byteswith pipe", len);
        size_t res = len;
        while (res > 0) {
            ssize_t stat = qemu_pipe_read(m_sock, (char *)(buf) + len - res, res);
            if (stat == 0) {
                // client shutdown;
                return NULL;
            } else if (stat < 0) {
                if (qemu_pipe_try_again()) {
                    continue;
                } else {
                    ERR("QemuPipeStream::readFully failed (buf %p, len %zu"
                        ", res %zu): %s, lethal error, exiting.", buf, len, res,
                        strerror(errno));
                    abort();
                }
            } else {
                res -= stat;
            }
        }
        //DBG("<< QemuPipeStream::readFully %d\n", len);
    }

    D("GUEST done", __func__);
    return (const unsigned char *)buf;
}

const unsigned char *QemuPipeStream::read( void *buf, size_t *inout_len)
{
    //DBG(">> QemuPipeStream::read %d\n", *inout_len);
    if (!valid()) return NULL;
    if (!buf) {
      ERR("QemuPipeStream::read failed, buf=NULL");
      return NULL;  // do not allow NULL buf in that implementation
    }

    int n = recv(buf, *inout_len);

    if (n > 0) {
        *inout_len = n;
        return (const unsigned char *)buf;
    }

    //DBG("<< QemuPipeStream::read %d\n", *inout_len);
    return NULL;
}

int QemuPipeStream::recv(void *buf, size_t len)
{
    if (!valid()) return int(ERR_INVALID_SOCKET);

    if (m_fromHostRingBuffer && m_sharedMemoryActive) {
        // ALOGD("GUEST read %zu bytes with ring", len);
        ring_buffer_read_fully(m_fromHostRingBuffer, m_fromHostRingBufferView, buf, len);
        // ALOGD("GUEST read done");
        return len;
    } else {
        D("GUEST read %zu byteswith pipe", len);
        char* p = (char *)buf;
        int ret = 0;
        while(len > 0) {
            int res = qemu_pipe_read(m_sock, p, len);
            if (res > 0) {
                p += res;
                ret += res;
                len -= res;
                continue;
            }
            if (res == 0) { /* EOF */
                 break;
            }
            if (qemu_pipe_try_again())
                continue;

            /* A real error */
            if (ret == 0)
                ret = -1;
            break;
        }
        return ret;
    }
    D("GUEST done");
}

void QemuPipeStream::registerSharedMemoryCommandInfo(
        goldfish_dma_context* dma,
        ring_buffer* toHost, ring_buffer_view* toHostView,
        ring_buffer* fromHost, ring_buffer_view* fromHostView,
        uint64_t ringAddr, uint64_t ringBufferAddr,
        void* opaque,
        start_or_end_shared_memory_commands_func_t startSharedMemoryCommands,
        start_or_end_shared_memory_commands_func_t endSharedMemoryCommands) {
    D("begin");
    m_toHostDmaContext = dma;

    m_toHostRingBuffer = toHost;
    m_toHostRingBufferView = toHostView;
    m_fromHostRingBuffer = fromHost;
    m_fromHostRingBufferView = fromHostView;

    m_toHostRingAddr = ringAddr;
    m_toHostRingBufferAddr = ringBufferAddr;

    m_sharedMemoryCommandContext = opaque;
    m_startSharedMemoryCommands = startSharedMemoryCommands;
    m_endSharedMemoryCommands = endSharedMemoryCommands;
}

void QemuPipeStream::restartSharedMemoryCommands() {
    if (m_sharedMemoryHangingUp) {
        D("do not restart, hanging up");
        return;
    }

    if (m_restartingSharedMemoryCommands ||
        !m_toHostRingBuffer) {
        D("do not restart. skip reason: restarting already %d no host ring %d",
          m_restartingSharedMemoryCommands, !m_toHostRingBuffer);
        return;
    }

    m_restartingSharedMemoryCommands = true;

    if (m_firstSharedMemoryStart) {
        D("first time start");
        m_firstSharedMemoryStart = false;
        m_toHostRingBuffer->state = RING_BUFFER_SYNC_CONSUMER_HUNG_UP;
        m_startSharedMemoryCommands(m_sharedMemoryCommandContext);
    }

    D("GUEST acquired ring send state");

    m_restartingSharedMemoryCommands = false;
    m_sharedMemoryActive = true;
}
