#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace milk::protocol
{
// room.proto 的 15 个整数槽，数组下标为字段号减一。跨模块的消息语义在适配层映射。
using Fields = std::array<std::uint64_t, 15>;
[[nodiscard]] std::string encode(const Fields& fields, std::string_view payload = {});
[[nodiscard]] std::optional<Fields> decode(std::string_view frame, std::string& payload);
} // namespace milk::protocol
