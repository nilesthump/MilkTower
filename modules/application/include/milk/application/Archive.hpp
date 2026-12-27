#pragma once
#include "milk/application/Run.hpp"
#include <map>
#include <string>
#include <string_view>

namespace milk::application
{
using Records = std::map<std::uint32_t, std::string>;
/// 每项是一个领域对象的最终值。外层消息分别处理网络版本与存档版本。
struct RunArchive
{
    static Records capture(const Run& run);
    static std::string encode(const Records& current, const Records& baseline = {});
    static bool merge(Records& baseline, std::string_view change);
    static bool legacy(const Records& records);
    static std::optional<Run> restore(RunSetup rules, const Records& records);
};
} // namespace milk::application
