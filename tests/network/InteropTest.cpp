#include "milk/protocol/Frame.hpp"

#include <gtest/gtest.h>
#include <pb_decode.h>
#include <pb_encode.h>
#include <room.pb.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace milk::protocol
{
namespace
{
using Generated = milk_lan_v2_Frame;
constexpr auto kLargest = std::numeric_limits<std::uint64_t>::max();
constexpr auto kWord = std::numeric_limits<std::uint32_t>::max();

// 各字段取不同值。覆盖 varint 边界和超出 32 位的控制代次、资源版本。
constexpr Fields kAll{2,
                      7,
                      kLargest,
                      127,
                      128,
                      16383,
                      16384,
                      1,
                      5,
                      kWord,
                      333,
                      kLargest - 1,
                      1ULL << 32,
                      3,
                      0x80000000U};

bool writeBytes(pb_ostream_t* stream, const pb_field_t* field, void* const* argument)
{
    const auto data = *static_cast<const std::string_view*>(*argument);
    return pb_encode_tag_for_field(stream, field) &&
           pb_encode_string(stream, reinterpret_cast<const pb_byte_t*>(data.data()), data.size());
}

bool readBytes(pb_istream_t* stream, const pb_field_t*, void** argument)
{
    auto& data = *static_cast<std::string*>(*argument);
    data.resize(stream->bytes_left);
    return pb_read(stream, reinterpret_cast<pb_byte_t*>(data.data()), data.size());
}

std::string generatedFrame(std::string_view payload)
{
    Generated message{};
    message.version = 2;
    message.kind = 7;
    message.session = kLargest;
    message.sequence = 127;
    message.revision = 128;
    message.window = 16383;
    message.checksum = 16384;
    message.seat = 1;
    message.choice = 5;
    message.object = kWord;
    message.target = 333;
    message.control_epoch = kLargest - 1;
    message.resource_revision = 1ULL << 32;
    message.character_slot = 3;
    message.flags = 0x80000000U;
    if (!payload.empty())
    {
        message.payload.funcs.encode = writeBytes;
        message.payload.arg = &payload;
    }
    std::string bytes(payload.size() + 256, '\0');
    auto stream = pb_ostream_from_buffer(reinterpret_cast<pb_byte_t*>(bytes.data()), bytes.size());
    EXPECT_TRUE(pb_encode(&stream, milk_lan_v2_Frame_fields, &message)) << PB_GET_ERROR(&stream);
    bytes.resize(stream.bytes_written);
    return bytes;
}

void verifyGeneratedReader(std::string_view bytes, const Fields& fields, std::string_view expected)
{
    Generated message{};
    std::string data;
    message.payload.funcs.decode = readBytes;
    message.payload.arg = &data;
    auto stream =
        pb_istream_from_buffer(reinterpret_cast<const pb_byte_t*>(bytes.data()), bytes.size());
    ASSERT_TRUE(pb_decode(&stream, milk_lan_v2_Frame_fields, &message)) << PB_GET_ERROR(&stream);
    EXPECT_EQ(stream.bytes_left, 0U);
    const Fields actual{message.version,
                        message.kind,
                        message.session,
                        message.sequence,
                        message.revision,
                        message.window,
                        message.checksum,
                        message.seat,
                        message.choice,
                        message.object,
                        message.target,
                        message.control_epoch,
                        message.resource_revision,
                        message.character_slot,
                        message.flags};
    EXPECT_EQ(actual, fields);
    EXPECT_EQ(data, expected);
}

TEST(RoomInterop, GeneratedReaderAcceptsManualWriterWithDefaultsAndBinaryPayload)
{
    constexpr Fields minimal{2, 1};
    verifyGeneratedReader(encode(minimal), minimal, {});
    const std::string binary("lan\0\xff", 5);
    verifyGeneratedReader(encode(kAll, binary), kAll, binary);
}

TEST(RoomInterop, GeneratedWriterMatchesManualBytesAtLengthBoundaries)
{
    for (std::size_t length : {0, 1, 127, 128, 16383, 16384, 512 * 1024})
    {
        SCOPED_TRACE(length);
        std::string binary(length, static_cast<char>(255));
        if (length)
        {
            binary.front() = '\0';
        }
        const auto bytes = generatedFrame(binary);
        EXPECT_EQ(bytes, encode(kAll, binary));
        std::string payload = "old";
        const auto fields = decode(bytes, payload);
        ASSERT_TRUE(fields);
        EXPECT_EQ(*fields, kAll);
        EXPECT_EQ(payload, binary);
    }
}

TEST(RoomInterop, ClosedProtocolRejectsUnknownRepeatedOverflowingAndOversizedFields)
{
    const auto bytes = generatedFrame({});
    // 通用 Protobuf 解码器跳过未知字段、接受重复的单值字段，房间协议有意拒绝两者。
    const std::string unknown = bytes + "\x88\x01\x01";
    const std::string repeated = bytes + "\x08\x02";
    verifyGeneratedReader(unknown, kAll, {});
    verifyGeneratedReader(repeated, kAll, {});
    std::string payload;
    EXPECT_FALSE(decode(unknown, payload));
    EXPECT_FALSE(decode(repeated, payload));
    EXPECT_FALSE(decode(generatedFrame(std::string(512 * 1024 + 1, 'x')), payload));
    auto truncated = generatedFrame("packet");
    truncated.pop_back();
    EXPECT_FALSE(decode(truncated, payload));
    for (std::size_t index : {0, 1, 7, 8, 9, 10, 13, 14})
    {
        auto overflow = kAll;
        overflow[index] = 1ULL << 32;
        EXPECT_FALSE(decode(encode(overflow), payload));
    }
}
} // namespace
} // namespace milk::protocol
