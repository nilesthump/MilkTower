#include "milk/protocol/Frame.hpp"

#include <limits>

namespace milk::protocol
{
// 仅接受约定的 Protobuf varint 字段。拒绝截断、重复、溢出和不支持的 wire type。
std::string encode(const Fields& fields)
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
    return bytes;
}

std::optional<Fields> decode(std::string_view frame)
{
    Fields fields{};
    std::array<bool, 11> seen{};
    std::size_t pos = 0;
    while (pos < frame.size())
    {
        const auto key = static_cast<unsigned char>(frame[pos++]);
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
        if ((index < 2 || index >= 7) && fields[index] > std::numeric_limits<std::uint32_t>::max())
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
