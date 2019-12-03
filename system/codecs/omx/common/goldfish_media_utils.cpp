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

#include "goldfish_media_utils.h"

#include "goldfish_address_space.h"

#include <linux/ioctl.h>
#include <sys/ioctl.h>
#include <log/log.h>
#include <memory>

struct goldfish_address_space_ping {
    __u64 offset;
    __u64 size;
    __u64 metadata;
    __u64 wait_offset;
    __u32 wait_flags; __u32 direction; };

#define GOLDFISH_ADDRESS_SPACE_IOCTL_MAGIC 'G'
#define GOLDFISH_ADDRESS_SPACE_IOCTL_OP(OP, T) _IOWR(GOLDFISH_ADDRESS_SPACE_IOCTL_MAGIC, OP, T)
#define GOLDFISH_ADDRESS_SPACE_IOCTL_DEALLOCATE_BLOCK GOLDFISH_ADDRESS_SPACE_IOCTL_OP(11, __u64)
#define GOLDFISH_ADDRESS_SPACE_IOCTL_PING GOLDFISH_ADDRESS_SPACE_IOCTL_OP(12, struct goldfish_address_space_ping)

namespace {

std::unique_ptr<GoldfishMediaTransport> sTransport;

enum AddressSpaceDeviceType {
    // Covers renderControl, opengles, and vulkan
    Graphics = 0,
    // (audio/video codec devices)
    Media = 1,
    Sensors = 2,
    Power = 3,
    // TODO: All other services currently using goldfish pipe
    GenericPipe = 4,
    Max = 5,
};

class GoldfishMediaTransportImpl : public GoldfishMediaTransport {
public:
    GoldfishMediaTransportImpl();

    virtual void writeParam(__u64 val, unsigned int num) override;
    virtual bool sendOperation(MediaCodecType type, MediaOperation op) override;
    virtual uint8_t* getInputAddr() const override;
    virtual uint8_t* getOutputAddr() const override;
    virtual uint8_t* getReturnAddr() const override;
    virtual __u64 offsetOf(uint64_t addr) const override;

private:
    GoldfishAddressSpaceBlockProvider mBlockProvider;
    GoldfishAddressSpaceBlock mBlock;
    void* mStartPtr = nullptr;

    // MediaCodecType will be or'd together with the metadata, so the highest 8-bits
    // will have the type.
    static __u64 makeMetadata(MediaCodecType type,
                              MediaOperation op);

    // Chunk size for parameters/return data
    static constexpr size_t kParamSizeBytes = 4096; // 4K
    // Chunk size for input
    static constexpr size_t kInputSizeBytes = 4096 * 4096; // 16M
    // Chunk size for output
    static constexpr size_t kOutputSizeBytes = 4096 * 4096; // 16M
    // Maximum number of parameters that can be passed
    static constexpr size_t kMaxParams = 32;
    // Offset from the memory region for return data (8 is size of
    // a parameter in bytes)
    static constexpr size_t kReturnOffset = 8 * kMaxParams;
};
}  // namespace

GoldfishMediaTransportImpl::GoldfishMediaTransportImpl() {
    // Allocate host memory; the contiguous memory region will be laid out as
    // follows:
    // ========================================================
    // | kParamSizeBytes | kInputSizeBytes | kOutputSizeBytes |
    // ========================================================
    if (mBlock.allocate(&mBlockProvider, kParamSizeBytes + kInputSizeBytes + kOutputSizeBytes)) {
        ALOGE("successfully allocated 10 pages in goldfish_address_block");
        mStartPtr = mBlock.mmap(0);
        ALOGE("guest address is %p", mStartPtr);

        goldfish_address_space_ping pingInfo;
        pingInfo.metadata = AddressSpaceDeviceType::Media;
        pingInfo.offset = mBlock.offSet();
        if (::ioctl(mBlockProvider.m_fd, GOLDFISH_ADDRESS_SPACE_IOCTL_PING, &pingInfo)) {
            ALOGE("Failed to ping host to allocate memory");
            abort();
            return;
        } else {
            ALOGE("successfully pinged host to allocate memory");
        }
    } else {
        ALOGE("failed to allocate 10 pages in goldfish_address_block");
        abort();
    }
}

// static
GoldfishMediaTransport* GoldfishMediaTransport::getInstance() {
    if (sTransport == nullptr) {
        sTransport.reset(new GoldfishMediaTransportImpl());
    }
    return sTransport.get();
}

// static
__u64 GoldfishMediaTransportImpl::makeMetadata(MediaCodecType type,
                                               MediaOperation op) {
    // Shift |type| into the highest 8-bits, leaving the lower bits for other
    // metadata.
    return ((__u64)type << (64 - 8)) | static_cast<uint8_t>(op);
}

uint8_t* GoldfishMediaTransportImpl::getInputAddr() const {
    return (uint8_t*)mStartPtr + kParamSizeBytes;
}

uint8_t* GoldfishMediaTransportImpl::getOutputAddr() const {
    return getInputAddr() + kInputSizeBytes;
}

uint8_t* GoldfishMediaTransportImpl::getReturnAddr() const {
    return (uint8_t*)mStartPtr + kReturnOffset;
}

__u64 GoldfishMediaTransportImpl::offsetOf(uint64_t addr) const {
    return addr - (uint64_t)mStartPtr;
}

void GoldfishMediaTransportImpl::writeParam(__u64 val, unsigned int num) {
    uint8_t* p = (uint8_t*)mStartPtr;
    uint64_t* pint = (uint64_t*)(p + 8 * num);
    *pint = val;
}

bool GoldfishMediaTransportImpl::sendOperation(MediaCodecType type,
                                               MediaOperation op) {
    goldfish_address_space_ping pingInfo;
    pingInfo.metadata = makeMetadata(type, op);
    pingInfo.offset = mBlock.offSet();
    if (::ioctl(mBlockProvider.m_fd, GOLDFISH_ADDRESS_SPACE_IOCTL_PING, &pingInfo)) {
        ALOGE("failed to ping host");
        abort();
        return false;
    } else {
        ALOGE("successfully pinged host for operation type=%d, op=%d", (int)type, (int)op);
    }

    return true;
}
