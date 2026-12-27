#include "milk/protocol/Frame.hpp"

#include <limits>

namespace milk::protocol
{
// 仅接受约定的 Protobuf varint 字段。拒绝截断、重复、溢出和不支持的 wire type。
std::string encode(const Fields& fields, std::string_view payload)
{
    std::string bytes;
    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        auto value = fields[i];
        if (!value)
        {
            continue;
        }
        bytes.push_back(static_cast<char>((i + 1) << 3));
        while (value >= 128)
        {
            bytes.push_back(static_cast<char>(128 | (value & 127)));
            value >>= 7;
        }
        bytes.push_back(static_cast<char>(value));
    }
    if (!payload.empty())
    {
        bytes.append("\x82\x01", 2);
        auto size = payload.size();
        while (size >= 128)
        {
            bytes.push_back(static_cast<char>(128 | (size & 127)));
            size >>= 7;
        }
        bytes.push_back(static_cast<char>(size));
        bytes.append(payload);
    }
    return bytes;
}

std::optional<Fields> decode(std::string_view frame, std::string& payload)
{
    Fields fields{};
    std::array<bool, 15> seen{};
    payload.clear();
    std::size_t pos = 0;
    while (pos < frame.size())
    {
        const auto key = static_cast<unsigned char>(frame[pos++]);
        if (key == 130)
        {
            if (pos >= frame.size() || frame[pos++] != 1)
            {
                return {};
            }
            std::uint32_t size = 0;
            for (unsigned shift = 0;; shift += 7)
            {
                if (shift > 14 || pos >= frame.size())
                {
                    return {};
                }
                const auto octet = static_cast<unsigned char>(frame[pos++]);
                size |= static_cast<std::uint32_t>(octet & 127) << shift;
                if (octet < 128)
                {
                    break;
                }
            }
            if (size != frame.size() - pos || size > 512 * 1024)
            {
                return {};
            }
            payload = frame.substr(pos);
            break;
        }
        if (!key || key % 8 != 0 || key / 8 > fields.size())
        {
            return {};
        }
        const std::size_t index = key / 8 - 1;
        if (seen[index])
        {
            return {};
        }
        seen[index] = true;
        for (unsigned shift = 0;; shift += 7)
        {
            if (pos >= frame.size())
            {
                return {};
            }
            const auto octet = static_cast<unsigned char>(frame[pos++]);
            if (shift == 63 && octet > 1)
            {
                return {};
            }
            fields[index] |= static_cast<std::uint64_t>(octet & 127) << shift;
            if (octet < 128)
            {
                break;
            }
        }
        if ((index < 2 || (index >= 7 && index <= 10) || index >= 13) &&
            fields[index] > std::numeric_limits<std::uint32_t>::max())
        {
            return {};
        }
    }
    if (!fields[0] || !fields[1])
    {
        return {};
    }
    return fields;
}
} // namespace milk::protocol
