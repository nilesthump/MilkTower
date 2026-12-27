#include "Database.hpp"

#include <Checkpoint.pb.h>
#include <pb_decode.h>
#include <pb_encode.h>

#include <cstring>
#include <string>
#include <string_view>

namespace milk::storage
{
namespace
{
// 不拼接含歧义的文本清单。每段都携带长度，依赖按包 ID 排序。
std::string contentDigest(const Checkpoint& checkpoint)
{
    std::string manifest;
    auto add = [&manifest](std::string_view field)
    {
        manifest += std::to_string(field.size()) + "#";
        manifest += field;
    };
    add(digest(checkpoint.payload));
    add(checkpoint.mode);
    add(checkpoint.parentRunId);
    add(std::to_string(checkpoint.parentRevision));
    for (const auto& package : checkpoint.packages)
    {
        add(package.id);
        add(package.version);
        add(package.digest);
    }
    return digest(manifest);
}

template <std::size_t Size>
void copyText(char (&target)[Size], const std::string& text)
{
    if (text.size() >= Size || text.find('\0') != std::string::npos)
    {
        throw Failure{Status::Invalid, "存档标识无效"};
    }
    std::memcpy(target, text.c_str(), text.size() + 1);
}

bool writePayload(pb_ostream_t* stream, const pb_field_t* field, void* const* argument)
{
    const auto& bytes = *static_cast<const std::string_view*>(*argument);
    return pb_encode_tag_for_field(stream, field) &&
           pb_encode_string(stream, reinterpret_cast<const pb_byte_t*>(bytes.data()), bytes.size());
}

bool readPayload(pb_istream_t* stream, const pb_field_t*, void** argument)
{
    auto& bytes = *static_cast<std::string*>(*argument);
    if (!bytes.empty() || !stream->bytes_left || stream->bytes_left > kMaxSnapshotSize)
    {
        return false;
    }
    bytes.resize(stream->bytes_left);
    return pb_read(stream, reinterpret_cast<pb_byte_t*>(bytes.data()), bytes.size());
}
} // namespace

std::string encode(const Checkpoint& checkpoint)
{
    milk_saveschema_Envelope envelope{};
    envelope.schema_version = checkpoint.schemaVersion;
    envelope.core_version = checkpoint.coreVersion;
    envelope.revision = checkpoint.revision;
    envelope.level = static_cast<std::uint32_t>(checkpoint.level);
    copyText(envelope.run_id, checkpoint.runId);
    copyText(envelope.checkpoint_id, checkpoint.checkpointId);
    if (checkpoint.schemaVersion == 2)
    {
        copyText(envelope.content_digest, contentDigest(checkpoint));
    }

    std::string_view payload(checkpoint.payload);
    envelope.payload.funcs.encode = writePayload;
    envelope.payload.arg = &payload;
    std::size_t size = 0;
    if (!pb_get_encoded_size(&size, milk_saveschema_Envelope_fields, &envelope))
    {
        throw Failure{Status::Invalid, "无法计算存档尺寸"};
    }
    std::string bytes(size, '\0');
    auto stream = pb_ostream_from_buffer(reinterpret_cast<pb_byte_t*>(bytes.data()), size);
    if (!pb_encode(&stream, milk_saveschema_Envelope_fields, &envelope))
    {
        throw Failure{Status::Invalid, "无法编码存档"};
    }
    return bytes;
}

void decode(Checkpoint& checkpoint, std::string_view bytes)
{
    milk_saveschema_Envelope envelope{};
    envelope.payload.funcs.decode = readPayload;
    envelope.payload.arg = &checkpoint.payload;
    auto stream =
        pb_istream_from_buffer(reinterpret_cast<const pb_byte_t*>(bytes.data()), bytes.size());
    if (!pb_decode(&stream, milk_saveschema_Envelope_fields, &envelope) ||
        checkpoint.payload.empty() || checkpoint.runId != envelope.run_id ||
        checkpoint.checkpointId != envelope.checkpoint_id ||
        checkpoint.revision != envelope.revision ||
        static_cast<std::uint32_t>(checkpoint.level) != envelope.level ||
        checkpoint.coreVersion != envelope.core_version ||
        checkpoint.schemaVersion != envelope.schema_version)
    {
        throw Failure{Status::Corrupt, "存档信封损坏或与检查点索引不一致"};
    }

    if (checkpoint.schemaVersion == 1)
    {
        // 第一版没有依赖清单摘要，仅在返回的副本上迁移，下一次保存才编码第二版。
        checkpoint.schemaVersion = 2;
        return;
    }
    if (contentDigest(checkpoint) != envelope.content_digest)
    {
        throw Failure{Status::Corrupt, "存档载荷或依赖清单损坏"};
    }
}
} // namespace milk::storage
