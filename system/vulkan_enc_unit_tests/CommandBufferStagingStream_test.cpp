#include <gtest/gtest.h>

#include <CommandBufferStagingStream.h>
#include <string.h>

static constexpr size_t kTestBufferSize = 1048576;

// Copies data to buffer provided
// \param buffer is the buffer to copy data to
// \param data is the data to copy
// \return size of data written
size_t WriteCommand(unsigned char* buffer, const std::string data) {
    memcpy(buffer, data.c_str(), data.size());
    return data.size();
}

// tests allocBuffer can successfully allocate a buffer of given size
TEST(CommandBufferStagingStreamTest, AllocateBufferTestUnderMinSize) {
    CommandBufferStagingStream stream;
    unsigned char* buffer = static_cast<unsigned char*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_NE(buffer, nullptr) << "allocBuffer should not return nullptr";
}

// test reallocate buffer remembers previously committed buffers
TEST(CommandBufferStagingStreamTest, ReallocateBufferTest) {
    CommandBufferStagingStream stream;
    unsigned char* buffer = static_cast<unsigned char*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_NE(buffer, nullptr) << "allocBuffer should not return nullptr";

    // write some data & commit
    const std::string commandData = "some command";
    const size_t dataSize = WriteCommand(buffer, "some command");
    stream.commitBuffer(dataSize);

    // this will result in a reallocation
    buffer = static_cast<unsigned char*>(stream.allocBuffer(kTestBufferSize));
    EXPECT_NE(buffer, nullptr) << "allocBuffer should not return nullptr";

    size_t outSize;
    unsigned char* outBuf;
    // write to output buffer
    stream.getWritten(&outBuf, &outSize);

    EXPECT_NE(outBuf, nullptr) << "out buffer should not be null";
    const std::string outData = reinterpret_cast<char*>(outBuf);
    EXPECT_EQ(outData, commandData) << "committed data should be in write buffer";
    EXPECT_EQ(outSize, dataSize);
}

// tests commitBuffer tracks the portion of the buffer to be committed
TEST(CommandBufferStagingStreamTest, CommitBufferTest) {
    CommandBufferStagingStream stream;
    // allocate buffer
    unsigned char* buffer = static_cast<unsigned char*>(stream.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string commandData = "command buffer";
    const size_t dataSize = WriteCommand(buffer, commandData);

    // commit
    stream.commitBuffer(dataSize);

    size_t outSize;
    unsigned char* outBuf;
    // write to output buffer
    stream.getWritten(&outBuf, &outSize);

    // writeBuffer should have the committed portion in CommandBufferStagingStream
    EXPECT_NE(outBuf, nullptr) << "out buffer should not be null";
    const std::string outData = reinterpret_cast<char*>(outBuf);
    EXPECT_EQ(outData, commandData) << "committed data should be in write buffer";
    EXPECT_EQ(outSize, dataSize);
}

TEST(CommandBufferStagingStreamTest, ResetTest) {
    CommandBufferStagingStream stream;
    // allocate buffer
    unsigned char* buffer = static_cast<unsigned char*>(stream.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string commandData = "command buffer";
    const size_t commandSize = WriteCommand(buffer, commandData);

    // commit
    stream.commitBuffer(commandSize);

    // reset
    stream.reset();

    size_t outSize;
    unsigned char* outBuf;
    // write buffer
    stream.getWritten(&outBuf, &outSize);

    // outSize should be 0 after reset
    EXPECT_EQ(outSize, 0) << "no data should be available for a write after a reset";
}

TEST(CommandBufferStagingStreamDeathTest, UnsupportedAPIs) {
    CommandBufferStagingStream stream;

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            stream.readFully(buffer, size);
        },
        "")
        << "readFully should not be supported";

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            stream.read(buffer, &size);
        },
        "")
        << "read should not be supported";

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            stream.writeFully(buffer, size);
        },
        "")
        << "writeFully should not be supported";

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            size_t len;
            stream.commitBufferAndReadFully(size, buffer, len);
        },
        "")
        << "commitBufferAndReadFully should not be supported";
}