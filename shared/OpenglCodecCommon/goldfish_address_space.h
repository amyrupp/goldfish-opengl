/*
 * Copyright (C) 2018 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#ifndef ANDROID_INCLUDE_HARDWARE_GOLDFISH_ADDRESS_SPACE_H
#define ANDROID_INCLUDE_HARDWARE_GOLDFISH_ADDRESS_SPACE_H

#include "android/base/ring_buffer.h"

#include <inttypes.h>
#include <stddef.h>

#ifdef __Fuchsia__
#include <fuchsia/hardware/goldfish/address/space/cpp/fidl.h>
#endif

class GoldfishAddressSpaceBlock;
class GoldfishAddressSpaceHostMemoryAllocator;
class GoldfishAddressSpaceGraphics;

#ifdef HOST_BUILD

namespace android {

class HostAddressSpaceDevice;

} // namespace android

#endif

#if defined(__Fuchsia__)
    typedef void* address_space_handle_t;
#elif defined(HOST_BUILD)
    typedef uint32_t address_space_handle_t;
#else
    typedef int address_space_handle_t;
#endif

class GoldfishAddressSpaceBlockProvider {
public:
    static const uint64_t SUBDEVICE_TYPE_NO_SUBDEVICE_ID = -1;
    static const uint64_t SUBDEVICE_TYPE_HOST_MEMORY_ALLOCATOR_ID = 5;
    GoldfishAddressSpaceBlockProvider(uint64_t subdevice);
    ~GoldfishAddressSpaceBlockProvider();

private:
    GoldfishAddressSpaceBlockProvider(const GoldfishAddressSpaceBlockProvider &rhs);
    GoldfishAddressSpaceBlockProvider &operator=(const GoldfishAddressSpaceBlockProvider &rhs);

    bool is_opened() const;
    void close();
    address_space_handle_t release();
    static void closeHandle(address_space_handle_t handle);

#ifdef __Fuchsia__
    fuchsia::hardware::goldfish::address::space::DeviceSyncPtr m_device;
#else // __Fuchsia__
    address_space_handle_t m_handle;
#endif // !__Fuchsia__

    friend class GoldfishAddressSpaceBlock;
    friend class GoldfishAddressSpaceHostMemoryAllocator;
    friend class GoldfishAddressSpaceGraphics;
};

class GoldfishAddressSpaceBlock {
public:
    GoldfishAddressSpaceBlock();
    ~GoldfishAddressSpaceBlock();

    bool allocate(GoldfishAddressSpaceBlockProvider *provider, size_t size);
    bool claimShared(GoldfishAddressSpaceBlockProvider *provider, uint64_t offset, uint64_t size);
    uint64_t physAddr() const;
    uint64_t hostAddr() const;
    uint64_t offset() const { return m_offset; }
    size_t size() const { return m_size; }
    void *mmap(uint64_t opaque);
    void *guestPtr() const;
    void replace(GoldfishAddressSpaceBlock *other);
    void release();
    static int memoryMap(void *addr, size_t len, address_space_handle_t fd, uint64_t off, void** dst);
    static void memoryUnmap(void *ptr, size_t size);

private:
    void destroy();
    GoldfishAddressSpaceBlock &operator=(const GoldfishAddressSpaceBlock &);

#ifdef __Fuchsia__
    fuchsia::hardware::goldfish::address::space::DeviceSyncPtr* m_device;
    uint32_t  m_vmo;
#else // __Fuchsia__
    address_space_handle_t m_handle;
#endif // !__Fuchsia__

    void     *m_mmaped_ptr;
    uint64_t  m_phys_addr;
    uint64_t  m_host_addr;
    uint64_t  m_offset;
    uint64_t  m_size;
    bool      m_is_shared_mapping;
};

class GoldfishAddressSpaceHostMemoryAllocator {
public:
    GoldfishAddressSpaceHostMemoryAllocator();

    long hostMalloc(GoldfishAddressSpaceBlock *block, size_t size);
    void hostFree(GoldfishAddressSpaceBlock *block);

    bool is_opened() const;
    address_space_handle_t release() { return m_provider.release(); }
    static void closeHandle(address_space_handle_t handle) { GoldfishAddressSpaceBlockProvider::closeHandle(handle); }

private:
    GoldfishAddressSpaceBlockProvider m_provider;
};

class GoldfishAddressSpaceGraphics {
public:
    static const int kDeviceId = 0;
    static const int kDeviceVersion = 1;
    
    static const int kRingInfoSize = 4096;
    static const int kRingSize = 8192;

    static const int kToHostRingInfoOffset = 0;
    static const int kFromHostRingInfoOffset = kRingInfoSize;
    static const int kToHostTransferRingInfoOffset = 2 * kRingInfoSize;

    static const int kToHostRingBufferOffset = kToHostTransferRingInfoOffset + kRingInfoSize;
    static const int kFromHostRingBufferOffset = kToHostRingBufferOffset + kRingSize;
    static const int kToHostTransferRingBufferOffset = kFromHostRingBufferOffset + kRingSize;

    enum Command {
        AllocOrGetOffset = 0,
        GetSize = 1,
        GuestInitializedRings = 2,
        NotifyAvailable = 3,
        Echo = 4,
        EchoAsync = 5,
        EchoAsyncStart = 6,
        EchoAsyncStop = 7,
        EchoAsyncWithHangup = 8,
        CreateConsumer = 9,
        DestroyConsumer = 10,
        SetAndCreateOpenglConsumer = 11,
        CreateConsumer2 = 12,
        SetAndCreateOpenglConsumer2 = 13,
    };

    enum HostRingState {
        NeedNotify = 0,
        CanConsume = 1,
        CanConsumeButWillHangup = 1,
    };

    GoldfishAddressSpaceGraphics();
    ~GoldfishAddressSpaceGraphics();

    void connectConsumer();
    void destroyConsumer();

    bool ptrsAndSizesMode() const {
        return mMode == Mode::PtrsWithData;
    }

    ssize_t writeFully(
        const void* writeBuffer, size_t writeSize);

    ssize_t transfer(
        const void* writeBuffer, size_t writeSize,
        void* readBuffer, size_t readSize);

    ssize_t transfer2(
        uint32_t writeBufferOffset, size_t writeSize,
        void* readBuffer, size_t readSize);

    // For testing/benchmark purposes
    void echo();
    void echoAsync();
    void echoAsyncStop();
    void echoAsyncWithHangup(int trials);

    struct Benchmark {
        uint32_t count;
        uint64_t duration;
        uint64_t start;
        uint64_t end;
        uint32_t interval;
        uint32_t hangups;
    };

    unsigned char* writeBufferPtr();
    size_t writeBufferSize() const {
        return m_writeBufferSize;
    }
    size_t writeStepSize() const {
        return m_writeStepSize;
    }

    void onStreamAlloc();

private:
    enum Mode {
        Default = 0,
        PtrsWithData = 1,
    };

    uint64_t ping(uint64_t);

    void ringWriteFullyWithHangup(
        const void* writeBuffer, size_t writeSize);
    void ringWriteHostDataFullyWithHangup(
        const void* writeBuffer, size_t writeSize);

    struct Ring {
        ring_buffer* ring;
        ring_buffer_view view;
    };

    GoldfishAddressSpaceBlockProvider m_provider;
    GoldfishAddressSpaceBlock m_block;

    uint64_t m_offset;
    uint64_t m_size;
    bool m_valid;
    char* m_shared_buffer;

    Ring m_to_host;
    Ring m_from_host;
    Ring m_to_host_data;
    uint32_t m_ring_version;
    Benchmark m_bench;
    Benchmark m_bench2;
    Benchmark m_bench3;

    char m_echo_buffer[1024];
    char m_echo_readback_buffer[1024];

    uint32_t m_dataRingSize;
    uint32_t m_writeBufferSize;
    uint32_t m_writeBufferOffset;
    uint32_t m_writeStepSize;
    size_t m_totalSend = 0;
    size_t m_notifs = 0;
    uint64_t m_timeSendingUs = 0;
    uint64_t m_timeSendingUs2 = 0;
    uint64_t m_timeYieldBeforeTransferUs = 0;
    uint64_t m_timePtrSendUs = 0;
    uint64_t m_dataSendUs = 0;

    Mode mMode;
};

#endif  // #ifndef ANDROID_INCLUDE_HARDWARE_GOLDFISH_ADDRESS_SPACE_H
