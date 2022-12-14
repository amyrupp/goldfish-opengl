#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <CommandBufferStagingStream.h>
#include <string.h>

#include <condition_variable>
#include <mutex>
#include <string_view>
#include <thread>

using ::testing::ElementsAre;
using ::testing::Eq;
using ::testing::IsNull;
using ::testing::NotNull;

static constexpr size_t kTestBufferSize = 1048576;

// tests allocBuffer can successfully allocate a buffer of given size
TEST(CommandBufferStagingStreamTest, AllocateBufferTestUnderMinSize) {
    CommandBufferStagingStream stream;
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());
}

// test reallocate buffer remembers previously committed buffers
TEST(CommandBufferStagingStreamTest, ReallocateBuffer) {
    CommandBufferStagingStream stream;
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // write some data
    const std::string_view commandData{"some command"};
    const size_t dataSize = commandData.size();
    memcpy(buffer, commandData.data(), dataSize);

    // commit data
    stream.commitBuffer(dataSize);

    // this will result in a reallocation
    buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // get stream data
    uint8_t* outBuf = nullptr;
    size_t outSize = 0;
    stream.getWritten(&outBuf, &outSize);

    std::string_view actualData{reinterpret_cast<char*>(outBuf), outSize};
    EXPECT_THAT(actualData, Eq(commandData));
}

// tests commitBuffer tracks the portion of the buffer to be committed
TEST(CommandBufferStagingStreamTest, CommitBuffer) {
    CommandBufferStagingStream stream;
    // allocate buffer
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string_view commandData{"some command"};
    const size_t dataSize = commandData.size();
    memcpy(buffer, commandData.data(), dataSize);

    // commit
    stream.commitBuffer(dataSize);

    // writeBuffer should have the committed portion in CommandBufferStagingStream
    uint8_t* outBuf = nullptr;
    size_t outSize = 0;
    stream.getWritten(&outBuf, &outSize);

    std::string_view actualData{reinterpret_cast<char*>(outBuf), outSize};
    EXPECT_THAT(actualData, Eq(commandData));
}

// tests reset api
TEST(CommandBufferStagingStreamTest, Reset) {
    CommandBufferStagingStream stream;
    // allocate buffer
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string_view commandData{"some command"};
    const size_t dataSize = commandData.size();
    memcpy(buffer, commandData.data(), dataSize);

    // commit
    stream.commitBuffer(dataSize);

    // reset
    stream.reset();

    size_t outSize;
    unsigned char* outBuf;
    // write buffer
    stream.getWritten(&outBuf, &outSize);

    // outSize should be 0 after reset
    EXPECT_EQ(outSize, 0) << "no data should be available for a write after a reset";
}

// tests that multiple alloc calls do not result in reallocations
TEST(CommandBufferStagingStreamTest, MultipleAllocationCalls) {
    CommandBufferStagingStream stream;
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // another call to allocBuffer should not result in reallocations
    uint8_t* anotherBuffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(anotherBuffer, Eq(buffer));
}

// tests that data written prior to reallocation is still intact
TEST(CommandBufferStagingStreamTest, ReallocationBoundary) {
    CommandBufferStagingStream stream;
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // split data into two batches
    const std::string firstBatchData(kTestBufferSize, 'a');

    // copy first batch of data into stream
    memcpy(buffer, firstBatchData.data(), kTestBufferSize);

    // commit first batch of data
    stream.commitBuffer(firstBatchData.size());

    // size of first batch of data brings stream buffer to capacity; this will result in a
    // reallocation
    buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // data written before reallocation should be intact
    unsigned char* outBuf = nullptr;
    size_t outSize = 0;
    stream.getWritten(&outBuf, &outSize);

    const std::string_view expectedData{firstBatchData};
    std::string_view actualData{reinterpret_cast<char*>(outBuf), outSize};
    EXPECT_THAT(actualData, Eq(expectedData));
}

// this test is a death test for unsupported apis
TEST(CommandBufferStagingStreamDeathTest, UnsupportedAPIs) {
    CommandBufferStagingStream stream;

    EXPECT_DEATH(
        {
            void* buffer = nullptr;
            size_t size = 0;
            stream.readFully(buffer, size);
        },
        "")
        << "readFully should not be supported";

    EXPECT_DEATH(
        {
            void* buffer = nullptr;
            size_t size = 0;
            stream.read(buffer, &size);
        },
        "")
        << "read should not be supported";

    EXPECT_DEATH(
        {
            void* buffer = nullptr;
            size_t size = 0;
            stream.writeFully(buffer, size);
        },
        "")
        << "writeFully should not be supported";

    EXPECT_DEATH(
        {
            void* buffer = nullptr;
            size_t size = 0;
            size_t len = 0;
            stream.commitBufferAndReadFully(size, buffer, len);
        },
        "")
        << "commitBufferAndReadFully should not be supported";
}

// CommandBufferStagingStreamCustomAllocationTest tests tests behavior of CommandBufferStagingStream
// when initialized with custom allocator/free function.
// These tests test the same outcome as CommandBufferStagingStreamTest tests

// tests allocBuffer can successfully allocate a buffer of given size
TEST(CommandBufferStagingStreamCustomAllocationTest, AllocateBufferTest) {
    // memory source
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    // flags to track if custom allocation/free is called
    bool freeCalled = false;
    bool allocCalled = false;
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        allocCalled = true;
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void* ptr) {
        freeCalled = true;
        EXPECT_THAT(ptr, Eq(static_cast<void*>(memorySrc.data())));
    };

    // scope: CommandBufferStagingStream_Creation
    {
        CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
        uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
        EXPECT_THAT(buffer, NotNull());
        EXPECT_TRUE(allocCalled);
    }

    // free should be called when stream in CommandBufferStagingStream_Creation goes out of scope
    EXPECT_TRUE(freeCalled);
}

// test allocBuffer returns nullptr if custom allocation fails
TEST(CommandBufferStagingStreamCustomAllocationTest, AllocateBufferFailure) {
    // memory source for initial allocation
    std::vector<uint8_t> memorySrc(kTestBufferSize);

    CommandBufferStagingStream::Alloc allocFn = [&](size_t) -> void* {
        // mock alloc function failing to allocate memory
        return nullptr;
    };

    bool freeCalled = false;
    CommandBufferStagingStream::Free freeFn = [&](void*) { freeCalled = true; };

    // scope: CommandBufferStagingStream operations
    {
        CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
        void* buffer = stream.allocBuffer(kTestBufferSize);
        EXPECT_THAT(buffer, IsNull());
    }

    EXPECT_FALSE(freeCalled) << "free should not be called if alloc failed";
}

// test reallocate buffer remembers previously committed buffers
TEST(CommandBufferStagingStreamCustomAllocationTest, ReallocateBuffer) {
    // memory source for initial allocation
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    // memory source after reallocation
    std::vector<uint8_t> reallocatedMemorySrc(kTestBufferSize);

    // track actual pointers for custom free invocations
    std::vector<uint8_t*> actualFreeCallArg;

    // track number of times allocFn is called
    uint allocInvocationCount = 0;
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        void* ptr = nullptr;
        if (allocInvocationCount == 0) {
            // brand new alloc
            memorySrc.resize(size);
            ptr = static_cast<void*>(memorySrc.data());
        } else if (allocInvocationCount == 1) {
            // reallocation call
            reallocatedMemorySrc.resize(size);
            ptr = static_cast<void*>(reallocatedMemorySrc.data());
        }
        allocInvocationCount++;
        return ptr;
    };

    CommandBufferStagingStream::Free freeFn = [&](void* ptr) {
        actualFreeCallArg.emplace_back(static_cast<uint8_t*>(ptr));
    };

    // scope: CommandBufferStagingStream operations
    {
        CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
        uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
        EXPECT_THAT(buffer, NotNull());
        EXPECT_EQ(allocInvocationCount, 1) << "allocBuffer should call alloc fn";

        // write some data
        const std::string_view commandData{"some command"};
        const size_t dataSize = commandData.size();
        memcpy(buffer, commandData.data(), dataSize);

        // commit data
        stream.commitBuffer(dataSize);

        // this will result in a reallocation
        buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
        EXPECT_THAT(buffer, NotNull());
        EXPECT_EQ(allocInvocationCount, 2)
            << "reallocation should result in another call to alloc fn";

        // get stream data
        unsigned char* outBuf = nullptr;
        size_t outSize = 0;
        stream.getWritten(&outBuf, &outSize);

        std::string_view actualData{reinterpret_cast<char*>(outBuf), outSize};
        EXPECT_THAT(actualData, Eq(commandData));
    }

    EXPECT_THAT(actualFreeCallArg, ElementsAre(memorySrc.data(), reallocatedMemorySrc.data()));
}

// tests commitBuffer tracks the portion of the buffer to be committed
TEST(CommandBufferStagingStreamCustomAllocationTest, CommitBuffer) {
    // memory source
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void* ptr) {
        EXPECT_THAT(ptr, Eq(static_cast<void*>(memorySrc.data())));
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // write some arbitrary data
    const std::string_view commandData{"some command"};
    const size_t dataSize = commandData.size();
    memcpy(buffer, commandData.data(), dataSize);

    // commit
    stream.commitBuffer(dataSize);

    // writeBuffer should have the committed portion in CommandBufferStagingStream
    uint8_t* outBuf = nullptr;
    size_t outSize = 0;
    stream.getWritten(&outBuf, &outSize);

    std::string_view actualData{reinterpret_cast<char*>(outBuf), outSize};
    EXPECT_THAT(actualData, Eq(commandData));
}

// tests reset api
TEST(CommandBufferStagingStreamCustomAllocationTest, Reset) {
    // memory source
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void* ptr) {
        EXPECT_THAT(ptr, Eq(static_cast<void*>(memorySrc.data())));
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string_view commandData{"some command"};
    const size_t dataSize = commandData.size();
    memcpy(buffer, commandData.data(), dataSize);

    // commit
    stream.commitBuffer(dataSize);

    // reset
    stream.reset();

    size_t outSize;
    unsigned char* outBuf;
    // write buffer
    stream.getWritten(&outBuf, &outSize);

    // outSize should be 0 after reset
    EXPECT_EQ(outSize, 0) << "no data should be available for a write after a reset";
}

// tests that multiple alloc calls do not result in reallocations
TEST(CommandBufferStagingStreamCustomAllocationTest, MultipleAllocationCalls) {
    // memory source
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void* ptr) {
        EXPECT_THAT(ptr, Eq(static_cast<void*>(memorySrc.data())));
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // another call to allocBuffer should not result in reallocations
    uint8_t* anotherBuffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(anotherBuffer, Eq(buffer));
}

// tests that data written prior to reallocation is still intact
TEST(CommandBufferStagingStreamCustomAllocationTest, ReallocationBoundary) {
    // memory source
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void* ptr) {
        EXPECT_THAT(ptr, Eq(static_cast<void*>(memorySrc.data())));
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // split data into two batches
    const std::string firstBatchData(kTestBufferSize, 'a');

    // copy first batch of data into stream
    memcpy(buffer, firstBatchData.data(), kTestBufferSize);

    // commit first batch of data
    stream.commitBuffer(firstBatchData.size());

    // size of first batch of data brings stream buffer to capacity; this will result in a
    // reallocation
    buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());

    // data written before reallocation should be intact
    unsigned char* outBuf = nullptr;
    size_t outSize = 0;
    stream.getWritten(&outBuf, &outSize);

    const std::string_view expectedData{firstBatchData};
    std::string_view actualData{reinterpret_cast<char*>(outBuf), outSize};
    EXPECT_THAT(actualData, Eq(expectedData));
}

// this test verifies that CommandBufferStagingStream accounts for metadata in the
// beginning of its stream buffer
TEST(CommandBufferStagingStreamCustomAllocationTest, MetadataCheck) {
    // memory source
    std::vector<uint8_t> memorySrc(kTestBufferSize);
    // CommandBufferStagingStream allocates metadata when using custom allocators
    static const size_t expectedMetadataSize = 8;

    size_t allocSizeArg = 0;
    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        allocSizeArg = size;
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void*) {
        // not needed for this test
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_THAT(buffer, NotNull());
    EXPECT_EQ(allocSizeArg, kTestBufferSize + expectedMetadataSize);
}

TEST(CommandBufferStagingStreamCustomAllocationTest, MarkFlushing) {
    // memory source for  allocation
    std::vector<uint8_t> memorySrc(kTestBufferSize);

    CommandBufferStagingStream::Alloc allocFn = [&](size_t size) -> void* {
        memorySrc.resize(size);
        return static_cast<void*>(memorySrc.data());
    };

    CommandBufferStagingStream::Free freeFn = [&](void*) {
        // not required for this test
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));

    // write some data
    const std::string_view commandData{"some command"};
    const size_t dataSize = commandData.size();
    memcpy(buffer, commandData.data(), dataSize);

    // commit data
    stream.commitBuffer(dataSize);

    // will set metadata of the stream buffer to pending read
    stream.markFlushing();

    uint32_t* readPtr = reinterpret_cast<uint32_t*>(memorySrc.data());
    EXPECT_EQ(*readPtr, 0X01);
}

// this test verifies that realloc waits till consumer of memory has completed read
TEST(CommandBufferStagingStreamCustomAllocationTest, ReallocNotCalledTillBufferIsRead) {
    // memory source for  allocation
    // allocate a big enough buffer to avoid resizes in test
    std::vector<uint8_t> memorySrc(kTestBufferSize * 3);
    auto ptr = memorySrc.data();

    std::condition_variable memoryFlushedCondition;
    std::mutex mutex;

    // track the number of times allocFn is called

    uint allocInvocationCount;

    std::thread consumer([&]() {
        std::unique_lock readLock(mutex);
        memoryFlushedCondition.wait(readLock, [&]() {
            // wait till memorySrc is ready for read
            return *ptr == CommandBufferStagingStream::kSyncDataReadPending;
        });

        readLock.unlock();

        __atomic_store_n(memorySrc.data(), CommandBufferStagingStream::kSyncDataReadComplete,
                         __ATOMIC_RELEASE);
    });

    CommandBufferStagingStream::Alloc allocFn = [&](size_t) -> void* {
        allocInvocationCount++;
        return ptr;
    };

    CommandBufferStagingStream::Free freeFn = [&](void*) {
        // not required for this test
    };

    CommandBufferStagingStream stream(std::move(allocFn), std::move(freeFn));
    // scope for writeLock
    {
        std::lock_guard writeLock(mutex);
        uint8_t* buffer = static_cast<uint8_t*>(stream.allocBuffer(kTestBufferSize));

        EXPECT_EQ(allocInvocationCount, 1);
        // write some data
        const std::string_view commandData{"some command"};
        const size_t dataSize = commandData.size();
        memcpy(buffer, commandData.data(), dataSize);

        // commit data
        stream.commitBuffer(dataSize);

        // will set metadata of the stream buffer to pending read
        stream.markFlushing();

        memoryFlushedCondition.notify_one();
    }

    // realloc will be blocked till buffer read is complete by reader
    (void)stream.allocBuffer(kTestBufferSize);

    // wait for read thread to finish
    consumer.join();

    EXPECT_EQ(allocInvocationCount, 2) << "reallocation should have been called";
}