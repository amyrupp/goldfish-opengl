#include <gtest/gtest.h>

#include <CommandBufferStagingStream.h>
#include <string.h>

static constexpr size_t kTestBufferSize = 1048576;

// \class Test Fixture for CommandBufferStagingStream
class CommandBufferStagingStreamTest : public ::testing::Test {
   protected:
    CommandBufferStagingStreamTest() {}

    ~CommandBufferStagingStreamTest() override {
        // reset for each test
        outSize_ = 0;
        outBuf_ = nullptr;
    }

    // Copies data to buffer provided
    // \param buffer is the buffer to copy data to
    // \param data is the data to copy
    // \return size of data written
    size_t WriteCommand(unsigned char* buffer, const std::string data) {
        memcpy(buffer, data.c_str(), data.size());
        return data.size();
    }

    // Evaluates equality for given buffer and given data
    // \param outBuf is the buffer to test
    // \param outSize is the size to test
    // \param data is the data to test against
    void TestGetWrittenBuffer(const std::string& data) {
        // helper to add test name to the message
        auto getFailureMessage = [](const std::string& message) -> std::string {
            std::stringstream ss;
            ss << ::testing::UnitTest::GetInstance()->current_test_info()->name();
            ss << " : ";
            ss << message;

            return ss.str();
        };

        EXPECT_NE(outBuf_, nullptr) << getFailureMessage("out buffer should not be null");
        const std::string outData = reinterpret_cast<char*>(outBuf_);
        EXPECT_EQ(outData, data) << getFailureMessage("commited data should be in write buffer");
        EXPECT_EQ(outSize_, data.size())
            << getFailureMessage("out buffer size should be updated to correct size");
    }

    CommandBufferStagingStream stream_;  // stream to test
    size_t outSize_;                     // size used for stream_->getWritten
    unsigned char* outBuf_;              // buffer used for stream_->getWritten
};

using CommandBufferStagingStreamDeathTest = CommandBufferStagingStreamTest;

// tests allocBuffer can successfully allocate a buffer of given size
TEST_F(CommandBufferStagingStreamTest, AllocateBufferTestUnderMinSize) {
    unsigned char* buffer = static_cast<unsigned char*>(stream_.allocBuffer(kTestBufferSize));
    EXPECT_NE(buffer, nullptr) << "allocBuffer should not return nullptr";
}

// test reallocate buffer remembers previously commited buffers
TEST_F(CommandBufferStagingStreamTest, ReallocateBufferTest) {
    unsigned char* buffer = static_cast<unsigned char*>(stream_.allocBuffer(kTestBufferSize));
    EXPECT_NE(buffer, nullptr) << "allocBuffer should not return nullptr";

    // write some data & commit
    const std::string commandData = "some command";
    const size_t dataSize = WriteCommand(buffer, "some command");
    stream_.commitBuffer(dataSize);

    // this will result in a reallocation
    buffer = static_cast<unsigned char*>(stream_.allocBuffer(kTestBufferSize));
    EXPECT_NE(buffer, nullptr) << "allocBuffer should not return nullptr";

    // write to output buffer
    stream_.getWritten(&outBuf_, &outSize_);

    TestGetWrittenBuffer(commandData);
}

// tests commitBuffer tracks the portion of the buffer to be committed
TEST_F(CommandBufferStagingStreamTest, CommitBufferTest) {
    // allocate buffer
    unsigned char* buffer = static_cast<unsigned char*>(stream_.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string commandData = "command buffer";
    const size_t commandSize = WriteCommand(buffer, commandData);

    // commit
    stream_.commitBuffer(commandSize);

    // write to output buffer
    stream_.getWritten(&outBuf_, &outSize_);

    // writeBuffer should have the committed portion in CommandBufferStagingStream
    TestGetWrittenBuffer(commandData);
}

TEST_F(CommandBufferStagingStreamTest, ResetTest) {
    // allocate buffer
    unsigned char* buffer = static_cast<unsigned char*>(stream_.allocBuffer(kTestBufferSize));

    // write some arbitrary data
    const std::string commandData = "command buffer";
    const size_t commandSize = WriteCommand(buffer, commandData);

    // commit
    stream_.commitBuffer(commandSize);

    // reset
    stream_.reset();

    // write buffer
    stream_.getWritten(&outBuf_, &outSize_);

    // outSize should be 0 after reset
    EXPECT_EQ(outSize_, 0) << "no data should be available for a write after a reset";
}

TEST_F(CommandBufferStagingStreamDeathTest, UnsupportedAPIs) {
    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            stream_.readFully(buffer, size);
        },
        "")
        << "readFully should not be supported";

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            stream_.read(buffer, &size);
        },
        "")
        << "read should not be supported";

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            stream_.writeFully(buffer, size);
        },
        "")
        << "writeFully should not be supported";

    ASSERT_DEATH(
        {
            void* buffer;
            size_t size;
            size_t len;
            stream_.commitBufferAndReadFully(size, buffer, len);
        },
        "")
        << "commitBufferAndReadFully should not be supported";
}