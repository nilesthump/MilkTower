#include "milk/presentation/UpdatePanel.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <chrono>
#include <exception>
#include <optional>
#include <thread>
#include <utility>

namespace milk::presentation
{
namespace
{
using viewmodel::Kind;
using viewmodel::Rect;
using Version = std::array<std::uint32_t, 3>;
constexpr Rect kEntry{385, 95, 192, 56};
constexpr Rect kClose{346, 441, 260, 63};
constexpr Rect kConfirm{674, 441, 260, 63};
constexpr auto kMint = 0x89f1c7u;
constexpr auto kGold = 0xffd079u;
constexpr auto kWhite = 0xfff2d0u;
constexpr auto kInk = 0x16152eu;

std::optional<Version> parseVersion(std::string_view value)
{
    if (!value.starts_with('v') || value.size() < 10 || value[5] != '.' || value[8] != '.' ||
        (value.size() > 10 && value[9] == '0'))
    {
        return {};
    }
    Version result{};
    const std::array parts{value.substr(1, 4), value.substr(6, 2), value.substr(9)};
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto part = parts[i];
        const auto* end = part.data() + part.size();
        const auto parsed = std::from_chars(part.data(), end, result[i]);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
        {
            return {};
        }
    }
    if (result[0] < 1000 || result[1] < 1 || result[1] > 12)
    {
        return {};
    }
    return result;
}

bool valid(const ClientBuild& build)
{
    return build.buildNumber > 0 && build.buildNumber <= 2100000000u;
}

std::uint32_t positive(const nlohmann::json& json, const char* key)
{
    if (!json.contains(key) || !json.at(key).is_number_unsigned())
    {
        return 0;
    }
    auto n = json.at(key).get<std::uint64_t>();
    return n <= UINT32_MAX ? static_cast<std::uint32_t>(n) : 0;
}

std::string describe(const ClientBuild& build)
{
    return build.version + "   /   " + std::to_string(build.buildNumber);
}
} // namespace

UpdateResult compareUpdate(const ClientBuild& local, std::string_view manifest)
{
    if (manifest.empty() || manifest.size() > 8192 || !valid(local))
    {
        return {};
    }
    const auto data = nlohmann::json::parse(manifest, nullptr, false);
    if (positive(data, "schemaVersion") != 1 || !data.contains("version") ||
        !data.at("version").is_string())
    {
        return {};
    }
    ClientBuild remote{data.at("version").get<std::string>(), positive(data, "buildNumber")};
    const auto here = parseVersion(local.version);
    const auto there = parseVersion(remote.version);
    if (!valid(remote) || !here || !there)
    {
        return {};
    }
    const auto localKey = std::pair{*here, local.buildNumber};
    const auto remoteKey = std::pair{*there, remote.buildNumber};
    return {remoteKey > localKey ? UpdateState::Available : UpdateState::Current,
            std::move(remote)};
}

UpdatePanel::UpdatePanel(UpdateSource source)
    : mSource(std::move(source))
{
    if (mSource.fetch)
    {
        check();
    }
}

void UpdatePanel::check()
{
    if (mRequest.valid())
    {
        return;
    }
    mLinkFailed = false;
    // 请求独立持有输入和结果。离开场景时无需在渲染线程等待网络超时。
    try
    {
        std::packaged_task<UpdateResult()> task(
            [source = mSource]
            {
                return compareUpdate(source.local, source.fetch());
            });
        mRequest = task.get_future();
        std::thread(std::move(task)).detach();
        mResult = {UpdateState::Checking, {}};
    }
    catch (const std::exception&)
    {
        mRequest = {};
        mResult = {};
    }
}

bool UpdatePanel::poll()
{
    if (!mRequest.valid() ||
        mRequest.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return false;
    }
    try
    {
        mResult = mRequest.get();
    }
    catch (const std::exception&)
    {
        mResult = {};
    }
    return true;
}

bool UpdatePanel::close()
{
    return std::exchange(mOpen, false);
}

UpdateAction UpdatePanel::tap(int x, int y)
{
    if (!mSource.fetch || (!mOpen && !kEntry.contains(x, y)))
    {
        return UpdateAction::Pass;
    }
    if (!mOpen)
    {
        mOpen = true;
        mLinkFailed = false;
        if (mResult.state != UpdateState::Available)
        {
            check();
        }
    }
    else if (kClose.contains(x, y))
    {
        mOpen = false;
    }
    else if (kConfirm.contains(x, y))
    {
        if (mResult.state == UpdateState::Available)
        {
            return UpdateAction::Download;
        }
        check();
    }
    return UpdateAction::Consumed;
}

void UpdatePanel::downloadFailed()
{
    mLinkFailed = true;
}

void UpdatePanel::draw(std::vector<viewmodel::Item>& items) const
{
    if (!mSource.fetch)
    {
        return;
    }
    const auto state = mResult.state;
    const bool available = state == UpdateState::Available;
    const bool waiting = state == UpdateState::Checking;
    const auto button = [&](Rect rect, std::string title, std::uint32_t tint)
    {
        items.push_back({Kind::Box, rect, tint});
        items.push_back({Kind::Box, {rect.x + 2, rect.y + 2, rect.w - 4, rect.h - 4}, 0x242346});
        items.push_back({Kind::Text, rect, tint, 24, std::move(title)});
    };
    button(kEntry, available ? "发现新版本" : "检查更新", available ? kGold : kMint);
    if (!mOpen)
    {
        return;
    }
    items.push_back({Kind::Box, {0, 0, 1280, 720}, 0x08071c, 0, {}, 190});
    items.push_back({Kind::Box, {239, 153, 802, 414}, 0x7977a9});
    items.push_back({Kind::Box, {242, 156, 796, 408}, kInk});
    const char* title = waiting                         ? "正在检查更新"
                        : available                     ? "发现新版本"
                        : state == UpdateState::Current ? "已是最新版本"
                                                        : "暂时无法检查更新";
    items.push_back({Kind::Text, {260, 185, 760, 60}, kGold, 38, title});
    items.push_back(
        {Kind::Text, {260, 266, 760, 41}, kWhite, 24, "当前  " + describe(mSource.local)});
    if (available)
    {
        items.push_back(
            {Kind::Text, {260, 313, 760, 41}, kMint, 24, "最新  " + describe(mResult.remote)});
    }
    const char* hint = mLinkFailed                    ? "请访问 nilesthump.github.io/MilkTower/"
                       : available                    ? "打开网页下载，安装前请保留存档。"
                       : state == UpdateState::Failed ? "请检查网络连接。离线仍可继续游戏。"
                                                      : "可以关闭此窗口，继续游戏。";
    items.push_back({Kind::Text, {250, 367, 780, 42}, 0xc7bfef, 21, hint});
    button(kClose, "继续游戏", kWhite);
    if (!waiting)
    {
        button(kConfirm, available ? "打开下载页" : "重新检查", kMint);
    }
}
} // namespace milk::presentation
