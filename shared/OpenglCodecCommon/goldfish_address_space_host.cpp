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

#include <memory>

#if PLATFORM_SDK_VERSION < 26
#include <cutils/log.h>
#else
#include <log/log.h>
#endif

#include "goldfish_address_space.h"
#include "android/base/SubAllocator.h"
#include "android/base/memory/LazyInstance.h"

namespace {
const size_t ADDRESS_SPACE_AREA_SIZE = 16ULL * 1024ULL * 1048576ULL;

uintptr_t ptr_to_uint64(void *p)
{
    return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p));
}

void *uint64_to_ptr(uintptr_t addr)
{
    return reinterpret_cast<void*>(static_cast<uintptr_t>(addr));
}

// AddressSpaceHost is a global class for obtaining physical addresses
// for the host-side build.
class AddressSpaceHost {
public:
    AddressSpaceHost() : mAlloc(0, ADDRESS_SPACE_AREA_SIZE, 4096) { }

    uint64_t alloc(size_t size) {
        return ptr_to_uint64(mAlloc.alloc(size));
    }

    void free(uint64_t addr) {
        mAlloc.free(uint64_to_ptr(addr));
    }

private:
    android::base::SubAllocator mAlloc;
};

uint64_t allocPhys(void *alloc, size_t size)
{
    return static_cast<AddressSpaceHost*>(alloc)->alloc(size);
}

uint64_t freePhys(void *alloc, uint64_t phys)
{
    return static_cast<AddressSpaceHost*>(alloc)->free(size);
}

android::base::LazyInstance<AddressSpaceHost> sAddressSpaceHost = LAZY_INSTANCE_INIT;

}  // namespace

// It may seem like there should be one allocator per provider,
// but to properly reflect the guest behavior where there is only one
// allocator in the system and multiple providers are possible,
// we need to have a separate global object (sAddressSpaceHost).
GoldfishAddressSpaceBlockProvider::GoldfishAddressSpaceBlockProvider()
    : mAlloc(sAddressSpaceHost.ptr()) {}

GoldfishAddressSpaceBlockProvider::~GoldfishAddressSpaceBlockProvider() {}

GoldfishAddressSpaceBlock::GoldfishAddressSpaceBlock()
  : m_size(0)
  , m_guest_ptr(NULL)
  , m_phys_addr(0)
  , m_provider(NULL) {}

GoldfishAddressSpaceBlock::~GoldfishAddressSpaceBlock() { destroy(); }

GoldfishAddressSpaceBlock &GoldfishAddressSpaceBlock::operator=(const GoldfishAddressSpaceBlock &rhs)
{
    m_size = rhs.m_size;
    m_guest_ptr = rhs.m_guest_ptr;
    m_phys_addr = rhs.m_phys_addr;
    m_provider = rhs.m_provider;
    return *this;
}

bool GoldfishAddressSpaceBlock::allocate(GoldfishAddressSpaceBlockProvider *provider, size_t size)
{
    destroy();

    m_phys_addr = allocPhys(provider->mAlloc, size);
    m_size = size;
    m_provider = provider;
    return true;
}

uint64_t GoldfishAddressSpaceBlock::physAddr() const
{
    return m_phys_addr;
}

uint64_t GoldfishAddressSpaceBlock::hostAddr() const
{
    return 42;  // some random number, not used
}

void *GoldfishAddressSpaceBlock::mmap(uint64_t opaque)
{
    m_guest_ptr = reinterpret_cast<void *>(opaque);
    return m_guest_ptr;
}

void *GoldfishAddressSpaceBlock::guestPtr() const
{
    return m_guest_ptr;
}

void GoldfishAddressSpaceBlock::destroy()
{
    if (m_size > 0) {
        if (m_provider) {
            freePhys(m_provider->mAlloc, m_phys_addr);
        }

        m_size = 0;
        m_guest_ptr = NULL;
        m_phys_addr = 0;
        m_provider = NULL;
    }
}

GoldfishAddressSpaceHostMemoryAllocator::GoldfishAddressSpaceHostMemoryAllocator()
{
}

long GoldfishAddressSpaceHostMemoryAllocator::hostMalloc(uint64_t offset, size_t size)
{
    return 0;
}

void GoldfishAddressSpaceHostMemoryAllocator::hostFree(uint64_t offset)
{
}
