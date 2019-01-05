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
#ifndef __QEMU_PIPE_STREAM_H
#define __QEMU_PIPE_STREAM_H

/* This file implements an IOStream that uses a QEMU fast-pipe
 * to communicate with the emulator's 'opengles' service. See
 * <hardware/qemu_pipe.h> for more details.
 */
#include <stdlib.h>
#include <inttypes.h>

#include "IOStream.h"

#include "qemu_pipe.h"

struct SharedMemoryCommandInfo;
struct ring_buffer;
struct ring_buffer_view;
struct goldfish_dma_context;

typedef void (*start_or_end_shared_memory_commands_func_t)(void*);

class QemuPipeStream : public IOStream {
public:
    typedef enum { ERR_INVALID_SOCKET = -1000 } QemuPipeStreamError;

    explicit QemuPipeStream(size_t bufsize = 10000);
    ~QemuPipeStream();
    int connect(void);

    virtual void prepareEncode() override;

    virtual void *allocBuffer(size_t minSize);
    virtual int commitBuffer(size_t size);
    virtual const unsigned char *readFully( void *buf, size_t len);
    virtual const unsigned char *read( void *buf, size_t *inout_len);

    bool valid() { return qemu_pipe_valid(m_sock); }
    int recv(void *buf, size_t len);

    virtual int writeFully(const void *buf, size_t len);

    void registerSharedMemoryCommandInfo(
            goldfish_dma_context* dma,
            ring_buffer* toHost, ring_buffer_view* toHostView,
            ring_buffer* fromHost, ring_buffer_view* fromHostView,
            uint64_t ringAddr, uint64_t ringBufferAddr,
            void* opaque,
            start_or_end_shared_memory_commands_func_t startSharedMemoryCommands,
            start_or_end_shared_memory_commands_func_t endSharedMemoryCommands);

    QEMU_PIPE_HANDLE getSocket() const;
private:
    void restartSharedMemoryCommands();

    QEMU_PIPE_HANDLE m_sock;
    size_t m_bufsize;
    unsigned char *m_buf;

    goldfish_dma_context* m_toHostDmaContext;

    ring_buffer* m_toHostRingBuffer;
    ring_buffer_view* m_toHostRingBufferView;
    ring_buffer* m_fromHostRingBuffer;
    ring_buffer_view* m_fromHostRingBufferView;

    uint64_t m_toHostRingAddr;
    uint64_t m_toHostRingBufferAddr;

    void* m_sharedMemoryCommandContext;
    start_or_end_shared_memory_commands_func_t m_startSharedMemoryCommands;
    start_or_end_shared_memory_commands_func_t m_endSharedMemoryCommands;
    bool m_restartingSharedMemoryCommands;
    bool m_firstSharedMemoryStart;
    bool m_sharedMemoryActive;
    bool m_sharedMemoryHangingUp;

    QemuPipeStream(QEMU_PIPE_HANDLE sock, size_t bufSize);

    uint64_t mSentBytes = 0;
    uint64_t mPingTime = 0;
    uint64_t mYieldTime = 0;
    uint64_t mLastStatsReportTime = 0;
};

#endif
