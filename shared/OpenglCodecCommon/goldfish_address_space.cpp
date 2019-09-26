// Copyright (C) 2019 The Android Open Source Project
// Copyright (C) 2019 Google Inc.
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

#if defined(HOST_BUILD)
#include "goldfish_address_space_host.impl"
#elif defined(__Fuchsia__)
#include "goldfish_address_space_fuchsia.impl"
#else
#include "goldfish_address_space_android.impl"
#endif

void GoldfishAddressSpaceBlock::replace(GoldfishAddressSpaceBlock *other)
{
    destroy();

    if (other) {
        *this = *other;
        *other = GoldfishAddressSpaceBlock();
    }
}

GoldfishAddressSpaceGraphics::GoldfishAddressSpaceGraphics() :
    m_offset(0),
    m_size(0),
    m_valid(false),
    m_shared_buffer(0) {

    if (!m_provider.is_opened()) {
        ALOGE("%s: could not open device\n", __func__);
        return;
    }

    ALOGD("%s: Initialization\n", __func__);

    ping((uint64_t)kDeviceId);

    m_offset = ping((uint64_t)Command::AllocOrGetOffset);
    m_size = ping((uint64_t)Command::GetSize);

    fprintf(stderr, "%s: alloc size: %llu\n", __func__, (unsigned long long)m_size);

    if (!m_block.claimShared(&m_provider, m_offset, m_size)) {
        ALOGE("%s: Failed to claim shared region!\n", __func__);
        return;
    }

#ifdef HOST_BUILD
    void *hostPtr = HostAddressSpaceDevice::get()->getHostAddr(m_block.physAddr());
    m_block.mmap(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hostPtr)));
    m_shared_buffer = reinterpret_cast<char*>(hostPtr);
#elif defined(__ANDROID__)
    void *hostPtr = m_block.mmap(0);
    m_shared_buffer = reinterpret_cast<char*>(hostPtr);
#else
#endif

    if (!m_shared_buffer) {
        ALOGE("%s: failed to map shared buffer\n", __func__);
        abort();
    }

    m_to_host.ring = reinterpret_cast<ring_buffer*>(m_shared_buffer + kToHostRingInfoOffset);
    m_from_host.ring = reinterpret_cast<ring_buffer*>(m_shared_buffer + kFromHostRingInfoOffset);
    m_to_host_data.ring = reinterpret_cast<ring_buffer*>(m_shared_buffer + kToHostTransferRingInfoOffset);

    m_writeBufferSize = m_to_host.ring->config[0];
    m_writeStepSize = m_to_host.ring->config[1];
    m_dataRingSize = m_to_host.ring->config[2];
    m_writeBufferOffset =
        kToHostTransferRingBufferOffset + m_dataRingSize;

    ring_buffer_init_view_only(
        &m_to_host.view,
        reinterpret_cast<uint8_t*>(m_shared_buffer + kToHostRingBufferOffset),
        kRingSize);

    ring_buffer_init_view_only(
        &m_from_host.view,
        reinterpret_cast<uint8_t*>(m_shared_buffer + kFromHostRingBufferOffset),
        kRingSize);

    ring_buffer_init_view_only(
        &m_to_host_data.view,
        reinterpret_cast<uint8_t*>(m_shared_buffer + kToHostTransferRingBufferOffset),
        m_dataRingSize);

    m_ring_version =
        (m_to_host.ring->host_version > m_to_host.ring->guest_version) ?
            m_to_host.ring->guest_version : m_to_host.ring->host_version;

    ping((uint64_t)Command::GuestInitializedRings);

    m_valid = true;

    memset(&m_bench, 0, sizeof(m_bench));
    m_bench.interval = 1;

    m_from_host.ring->state = 0;
    mMode = Mode::PtrsWithData;
}

GoldfishAddressSpaceGraphics::~GoldfishAddressSpaceGraphics() {
    // ALOGD("%s: total send spins: %zu sent: %zu seqno wait: %zu\n", __func__,
            // m_totalSpins, m_totalSend, m_seqnoWaitSpins);
}

void GoldfishAddressSpaceGraphics::connectConsumer() {
    switch (mMode) {
        case Mode::Default:
            ping(Command::SetAndCreateOpenglConsumer);
            break;
        case Mode::PtrsWithData:
            ping(Command::SetAndCreateOpenglConsumer2);
            break;
    }
}

void GoldfishAddressSpaceGraphics::destroyConsumer() {
    m_from_host.ring->state = 0;
    ping(Command::DestroyConsumer);
}

static uint64_t currus() {
    return 0;
    // struct timeval tv;
    // gettimeofday(&tv, 0);
    // return (uint64_t)(tv.tv_sec * 1000000ULL + tv.tv_usec);
}

ssize_t GoldfishAddressSpaceGraphics::writeFully(
    const void* writeBuffer, size_t writeSize) {
    uint64_t start, end;
    start = currus();
    switch (mMode) {
        case Mode::Default:
            return transfer(writeBuffer, writeSize, 0, 0);
            break;
        case Mode::PtrsWithData:
            while (ring_buffer_available_read(m_to_host.ring, &m_to_host.view)) {
                sched_yield();
            }
            while (ring_buffer_available_read(m_to_host_data.ring, &m_to_host_data.view)) {
                sched_yield();
            }
            m_to_host_data.ring->state = writeSize;
            ringWriteHostDataFullyWithHangup(writeBuffer, writeSize);
            while (ring_buffer_available_read(m_to_host_data.ring, &m_to_host_data.view)) {
                sched_yield();
            }
            end = currus();
            m_dataSendUs += end - start;
            m_timeSendingUs += end - start;
            return writeSize;
    }
}

ssize_t GoldfishAddressSpaceGraphics::transfer(
    const void* writeBuffer, size_t writeSize,
    void* readBuffer, size_t readSize) {

    if (writeSize) {
        ringWriteFullyWithHangup(writeBuffer, writeSize);
    }

    if (!readSize) return 0;

    size_t actuallyRead = 0;

    while (actuallyRead == 0) {
        uint32_t readAvail =
            ring_buffer_available_read(
                m_from_host.ring, &m_from_host.view);

        if (!readAvail) {
            ring_buffer_yield();
            continue;
        }

        uint32_t toRead = readAvail > readSize ? readSize : readAvail;

        long stepsRead = ring_buffer_view_read(
            m_from_host.ring, &m_from_host.view,
            readBuffer, toRead, 1);

        actuallyRead += stepsRead * toRead;
    }

    return (ssize_t)actuallyRead;
}

ssize_t GoldfishAddressSpaceGraphics::transfer2(
    uint32_t writeBufferOffset, size_t writeSize,
    void* readBuffer, size_t readSize) {

    uint32_t maxOutstanding = m_writeBufferSize / m_writeStepSize;

    m_from_host.ring->state = 1;

    auto startUs = currus();

    if (writeSize) {
        while (ring_buffer_available_read(m_to_host.ring, &m_to_host.view) >= maxOutstanding) {
            sched_yield();
        }

        auto end = currus();
        m_timeYieldBeforeTransferUs += end - startUs;

        unsigned char* start = writeBufferPtr() + writeBufferOffset;

        uint64_t sizePart = ((uint64_t)(writeSize) << 32);
        uint64_t offPart = ((uint64_t)(writeBufferOffset));
        uint64_t data = sizePart | offPart;

        ringWriteFullyWithHangup(&data, 8);
        auto sEnd = currus();
        m_timePtrSendUs += sEnd - startUs;

        m_totalSend += writeSize;

        if (m_totalSend > 1048576 * 100) {
            float mb = (float)(m_totalSend) / (float)1048576.0f;
                ALOGD("%s: sent %f mb with %zu notifs. %f mb/notif. send time %f ms %f ms backpressure %f ms ptrsend %f ms send2 %f ms datasend\n", __func__,
                        mb, m_notifs, m_notifs ? (float)mb / (float)m_notifs : 0,
                        (float)m_timeSendingUs / 1000.0f,
                        (float)m_timeYieldBeforeTransferUs / 1000.0f,
                        (float)m_timePtrSendUs / 1000.0f,
                        (float)m_timeSendingUs2 / 1000.0f,
                        (float)m_dataSendUs / 1000.0f);
            m_totalSend = 0;
            m_notifs = 0;
            m_timeSendingUs = 0;
            m_timeYieldBeforeTransferUs = 0;
            m_timePtrSendUs = 0;
            m_timeSendingUs2 = 0;
            m_dataSendUs = 0;
        }
        // }
        // fprintf(stderr, "%s: %p to deliver %zu (done)\n", __func__, start, writeSize);
    }

    if (!readSize) {
        m_from_host.ring->state = 0;
        auto end = currus();
        m_timeSendingUs += end - startUs;
        return 0;
    }

    size_t actuallyRead = 0;

    while (actuallyRead == 0) {
        uint32_t readAvail =
            ring_buffer_available_read(
                m_from_host.ring, &m_from_host.view);

        if (!readAvail) {
            ring_buffer_yield();
            continue;
        }

        uint32_t toRead = readAvail > readSize ? readSize : readAvail;

        long stepsRead = ring_buffer_view_read(
            m_from_host.ring, &m_from_host.view,
            readBuffer, toRead, 1);

        actuallyRead += stepsRead * toRead;
    }

    m_from_host.ring->state = 0;

    auto end = currus();
    m_timeSendingUs2 += end - startUs;
    return (ssize_t)actuallyRead;
}

static void as_bench_begin(const char* tag, struct GoldfishAddressSpaceGraphics::Benchmark* b) {
    struct timeval tv;
    gettimeofday(&tv, 0);
    b->start = (uint64_t)(tv.tv_usec + tv.tv_sec * 1000000ULL);
}

static void as_bench_end(const char* tag, struct GoldfishAddressSpaceGraphics::Benchmark* b) {
    struct timeval tv;
    gettimeofday(&tv, 0);
    b->end = (uint64_t)(tv.tv_usec + tv.tv_sec * 1000000ULL);
    b->duration += (b->end - b->start);
    ++b->count;
    if (b->count == b->interval) {
        ALOGD("%s: avg: %f us\n", tag, (float)b->duration / (float)b->interval);
        b->duration = 0;
        b->count = 0;
    }
}

void GoldfishAddressSpaceGraphics::echo() {
    char echoBuffer[1024];
    char echoReadbackBuffer[1024];
    memset(echoBuffer, 0xaa, 1024);
    memset(echoReadbackBuffer, 0xbb, 1024);

    as_bench_begin("guestecho", &m_bench);

    ring_buffer_write_fully(
        m_to_host.ring,
        &m_to_host.view,
        echoBuffer, 1024);

    ping(Command::Echo);

    ring_buffer_read_fully(
        m_from_host.ring,
        &m_from_host.view,
        echoReadbackBuffer, 1024);

    as_bench_end("guestecho", &m_bench);
}

enum HostRingState {
    NeedNotify = 0,
    CanConsume = 1,
};

void GoldfishAddressSpaceGraphics::echoAsync() {
    m_bench.interval = 100;

    as_bench_begin("guestechoasync", &m_bench);

    ring_buffer_write_fully(
        m_to_host.ring,
        &m_to_host.view,
        m_echo_buffer, 1024);

    if ((HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
        ALOGD("%s: host hung up, send EchoAsync ping\n", __func__);
        ping(Command::EchoAsync);
    }

    ring_buffer_read_fully(
        m_from_host.ring,
        &m_from_host.view,
        m_echo_readback_buffer, 1024);

    as_bench_end("guestechoasync", &m_bench);
}

void GoldfishAddressSpaceGraphics::echoAsyncStop() {
    ping((uint64_t)Command::EchoAsyncStop);
}

void GoldfishAddressSpaceGraphics::echoAsyncWithHangup(int numTrials) {
    ping((uint64_t)Command::EchoAsyncStart);

    m_bench.interval = 1;

    as_bench_begin("guestechoasync", &m_bench);

    for (int i = 0; i < numTrials; ++i) {
        ringWriteFullyWithHangup(m_echo_buffer, 1024);
        ring_buffer_read_fully(
            m_from_host.ring,
            &m_from_host.view,
            m_echo_readback_buffer, 1024);
    }

    as_bench_end("guestechoasync", &m_bench);
}

unsigned char* GoldfishAddressSpaceGraphics::writeBufferPtr() {
    return (unsigned char*)(m_shared_buffer) + m_writeBufferOffset;
}

void GoldfishAddressSpaceGraphics::onStreamAlloc() {
    if ((HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
        ping(Command::NotifyAvailable);
        ++m_notifs;
    }
}

uint64_t GoldfishAddressSpaceGraphics::ping(uint64_t metadata) {
#ifdef HOST_BUILD
    AddressSpaceDevicePingInfo request;
    ::memset(&request, 0, sizeof(request));
    request.metadata = metadata;
    HostAddressSpaceDevice::get()->ping(m_provider.m_handle, &request);
    return request.metadata;
#elif defined(__ANDROID__)
    struct goldfish_address_space_ping request;
    ::memset(&request, 0, sizeof(request));
    request.metadata = metadata;
    ioctl_ping(m_provider.m_fd, &request);
    return request.metadata;
#else
    ALOGE("%s: undefined platform!\n", __func__);
    abort();
#endif
}

void GoldfishAddressSpaceGraphics::ringWriteFullyWithHangup(
    const void* writeBuffer, size_t writeSize) {

    const size_t halfRingSize = (size_t)(kRingSize >> 1);

    size_t transferChunkSize =
        writeSize > halfRingSize ? halfRingSize : writeSize;
    size_t sent = 0;
    uint8_t* writeBufferBytes = (uint8_t*)writeBuffer;

    size_t backpressureSpins = 0;

    size_t pingsThisTime = 0;

    while (sent < writeSize) {

        if (writeSize - sent < transferChunkSize) {
            transferChunkSize = writeSize - sent;
        }

        long sentChunks = ring_buffer_view_write(
            m_to_host.ring,
            &m_to_host.view,
            writeBufferBytes + sent, transferChunkSize, 1);

        // Ping if unsuccessful send and host has not woken up.
        // if ((sent == 0 || sentChunks == 0) &&
        //     (HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
        //     ping(Command::NotifyAvailable);
        //     ++m_notifs;
        //     // sched_yield();
        //     // ++pingsThisTime;
        // }
        if ((HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
            ping(Command::NotifyAvailable);
            ++m_notifs;
        }

        if (sentChunks == 0) {
            sched_yield();
            // ++backpressureSpins;
            // if (backpressureSpins > 10) {
                // sched_yield();
            // }
            // if (backpressureSpins > 20) {
                // usleep(1);
                // backpressureSpins = 0;
            // }
            // if (backpressureSpins > 50) {
            //     usleep(1);
            //     backpressureSpins = 0;
            //     // fprintf(stderr, "%s: pressure. spins: %zu\n", __func__, backpressureSpins);
            // }
        } else {
            backpressureSpins = 0;
        }

        sent += sentChunks * transferChunkSize;
    }

    backpressureSpins = 0;
    // Expect the host to finish off all this traffic here.
    uint32_t currAvailRead = ring_buffer_available_read(m_to_host.ring, &m_to_host.view);
    while (currAvailRead) {
        sched_yield();
        uint32_t nextAvailRead = ring_buffer_available_read(m_to_host.ring, &m_to_host.view);
        if (nextAvailRead != currAvailRead) {
            break;
        }
        if ((HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
            ping(Command::NotifyAvailable);
            break;
        }
    }
}

void GoldfishAddressSpaceGraphics::ringWriteHostDataFullyWithHangup(
    const void* writeBuffer, size_t writeSize) {

    const size_t halfRingSize = (size_t)(m_dataRingSize >> 2);

    size_t transferChunkSize =
        writeSize > halfRingSize ? halfRingSize : writeSize;
    size_t sent = 0;
    uint8_t* writeBufferBytes = (uint8_t*)writeBuffer;

    size_t backpressureSpins = 0;

    size_t pingsThisTime = 0;

    while (sent < writeSize) {

        if (writeSize - sent < transferChunkSize) {
            transferChunkSize = writeSize - sent;
        }

        long sentChunks = ring_buffer_view_write(
            m_to_host_data.ring,
            &m_to_host_data.view,
            writeBufferBytes + sent, transferChunkSize, 1);

        if ((sent == 0 || sentChunks == 0) &&
            (HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
            ping(Command::NotifyAvailable);
            ++m_notifs;
        }

        if (sentChunks == 0) {
            sched_yield();
        } else {
            backpressureSpins = 0;
        }

        sent += sentChunks * transferChunkSize;
    }

    m_totalSend += writeSize;

    backpressureSpins = 0;
    uint32_t currAvailRead = ring_buffer_available_read(m_to_host_data.ring, &m_to_host_data.view);
    while (currAvailRead) {
        sched_yield();
        uint32_t nextAvailRead = ring_buffer_available_read(m_to_host_data.ring, &m_to_host_data.view);
        if (nextAvailRead != currAvailRead) {
            break;
        }
        if ((HostRingState)(m_to_host.ring->state) != (HostRingState::CanConsume)) {
            ping(Command::NotifyAvailable);
            ++m_notifs;
            break;
        }
    }
}
