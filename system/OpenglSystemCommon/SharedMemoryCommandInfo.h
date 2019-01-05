#pragma once

#include "goldfish_dma.h"

struct SharedMemoryCommandInfo {
    goldfish_dma_context* dmaContext;
    goldfish_dma_context* dmaBufferContext;
    uint64_t addr;
    ring_buffer* ring;
    void* buffer;
    uint64_t bufferAddr;
    ring_buffer_view ringBufferView;
};
